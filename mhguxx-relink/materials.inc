static int path_prefix(const char *path, const char *prefix)
{
    while (*prefix)
        if (*path++ != *prefix++)
            return 0;
    return 1;
}

static int armor_slot_path(const char *slot, char owner)
{
    for (unsigned i = 0; i < 3; ++i)
        if (slot[i] < '0' || slot[i] > '9')
            return 0;
    return slot[3] == '\\' && slot[4] == owner && slot[5] == '_';
}

// Equipment-local Base Color, e.g. weapon\w00\two003\two003_atlas_BM.
// The weapon category's common maps and effects are shared with other draws.
static int weapon_texture_path(const char *path)
{
    if (!path_prefix(path, "weapon\\w") || path[8] < '0' || path[8] > '9' ||
        path[9] < '0' || path[9] > '9' || path[10] != '\\')
        return 0;
    unsigned i = 11;
    while (i < 60 && path[i] >= 'a' && path[i] <= 'z') ++i;
    if (i == 11 || i > 58) return 0;
    for (unsigned j = 0; j < 3; ++j, ++i)
        if (path[i] < '0' || path[i] > '9') return 0;
    return path[i] == '\\' && path[i + 1] && path[i + 1] != '\\';
}

static const char *owner_name(unsigned owner)
{
    if (owner & WEAPON_ALBEDO) return "weapon";
    return owner & PALICO_ALBEDO ? "Palico" : "hunter";
}

static unsigned owner_texture_path(const char *path)
{
    if (weapon_texture_path(path)) return WEAPON_ALBEDO;
    if (path_prefix(path, "otomo\\mod\\ot"))
        return armor_slot_path(path + 12, 'o') ? PALICO_ALBEDO : 0;
    if (!path_prefix(path, "player\\mod\\") || (path[11] != 'f' && path[11] != 'm') ||
        !path_prefix(path + 12, "\\pl"))
        return 0;
    return armor_slot_path(path + 15, path[11]) ? PLAYER_ALBEDO : 0;
}

static bool hunter_face_or_hair(const char *path)
{
    return path_prefix(path,"player\\mod\\f\\face") || path_prefix(path,"player\\mod\\m\\face") ||
           path_prefix(path,"player\\mod\\f\\hair") || path_prefix(path,"player\\mod\\m\\hair");
}

static bool scenery_enemy(unsigned species)
{
    return species>=100 && species<=106; // ems100–106 are map rocks.
}

static unsigned monster_texture_owner(const char *path)
{
    if(!path_prefix(path,"enemy\\em")) return 0;
    if(path[8]!='s') return MASK_MONSTER_OWNER;
    unsigned species=0;
    for(unsigned i=9;i<12;i++){
        if(path[i]<'0' || path[i]>'9') return 0;
        species=species*10u+(unsigned)(path[i]-'0');
    }
    return scenery_enemy(species)?0:MASK_SMALL_MONSTER_OWNER;
}

static unsigned wardrobe_group(const char *path)
{
    unsigned n=0;
    while(n<64 && path[n])n++;
    if(n>=4 && path_prefix(path+n-4,"_ATN"))n-=4;
    if(n<6 || !path_prefix(path+n-6,"_HW"))return 0;
    unsigned id=0;
    for(unsigned i=n-3;i<n;i++){
        unsigned c=path[i]-'0';
        if(c>9)return 0;
        id=10*id+c;
    }
    return id;
}

static void register_player_materials(const uint32_t *mrl)
{
    if (!mrl || mrl[0] != 0x004C524D || mrl[1] != 0x22 || mrl[4] != 0xB2D34C60 ||
        !mrl[2] || mrl[2] > 128 || !mrl[3] || mrl[3] > 128)
        return;
    const uint8_t *raw = (const uint8_t *)mrl;
    const uint8_t *textures = guest_ptr(mrl[5]);
    const uint32_t *materials = guest_ptr(mrl[6]);
    if (textures != raw + 0x1C || (const uint8_t *)materials != textures + mrl[3] * 76)
        return;
    for (unsigned i = 0; i < mrl[2]; i++) {
        const uint32_t *material = materials + i * 15;
        unsigned n = material[6] & 0xFFF;
        if (n > 96 || n * 12 > material[2] ||
            material[13] < 0x1C + mrl[3] * 76 + mrl[2] * 60 || material[13] > 0x100000)
            continue;
        const uint32_t *param = (const uint32_t *)(raw + material[13]);
        unsigned flags = material[3] == MRL_FLAT_ALPHA_BLEND || material[3] == MRL_STRAIGHT_ALPHA_BLEND
            ? PLAYER_FLAT_BLEND : 0;
        for (unsigned p = 0; p < n && !flags; p++) {
            if (param[p * 3 + 2] == MRL_TRANSPARENCY && param[p * 3 + 1] == ALPHA_FROM_ALBEDO)
                flags |= PLAYER_CUTOUT;
        }
        for (unsigned p = 0; p < n; p++, param += 3) {
            unsigned reference = param[1];
            if (param[2] != MRL_ALBEDO || (param[0] & 0xF) != 3 || !reference || reference > mrl[3])
                continue;
            const uint32_t *slot = (const uint32_t *)(textures + (reference - 1) * 76);
            const char *path = (const char *)(slot + 3);
            unsigned owner = owner_texture_path(path);
            unsigned monster=monster_texture_owner(path);
            bool hunter=owner==PLAYER_ALBEDO || (!owner && hunter_face_or_hair(path));
            if (slot[0] != MRL_TEXTURE || (!owner && !monster && !hunter) || !slot[1])
                continue;
            const uint32_t *texture = guest_ptr(slot[1]);
            const uint32_t *native = guest_ptr(texture[52]);
            if (native && native[13] > 0 && native[13] < REGISTER_SLOTS) {
                if(monster) mask_owner[native[13]]=monster;
                else if(owner || hunter) mask_owner[native[13]]=owner?owner:PLAYER_ALBEDO;
                mod_hunter[native[13]]=owner==PLAYER_ALBEDO &&
                    (material[0]==MATERIAL_CONSTANT || (player_texture[native[13]]&PLAYER_ALBEDO) || wardrobe_group(path));
                if(atx_active)atx_queue(native[13],path,mask_owner[native[13]],flags,material[0],owner!=0);
                if(!owner || material[0]!=MATERIAL_CONSTANT) continue;
                if(!(flags&PLAYER_FLAT_BLEND))
                    register_normal_model(native[13],path,textures,mrl[3]);
                unsigned tags = owner | (owner & TWO_SIDED_OWNERS ? flags : flags&PLAYER_FLAT_BLEND);
                player_texture[native[13]] |= tags;
                unsigned new_tags = tags & ~logged_material;
                if (new_tags) {
                    logged_material |= new_tags;
                    trace("[Anime Toon] Eligible %s albedo %s (flags %u)",
                        owner_name(owner), path, tags);
                }
            }
        }
    }
}

