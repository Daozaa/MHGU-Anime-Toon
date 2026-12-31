// Register ordinary Relink settings. The launcher owns input, live drafts and saving.
static const char *const quality_names[]={"完整","均衡","省电"};
static const char *const palette_names[]={"冷紫","暖色","自定义","关闭"};
static const char *const slot_names[]={"预设 1","预设 2","预设 3","预设 4","预设 5","预设 6"};
static const char *const object_names[]={"共用","猎人","武器","随从猫"};
static const char *const zones[]={"衣料","皮肤","头发","金属"};
static const char *const channels[]={"红","绿","蓝"};

typedef struct {
    char key[40];
    int *value;
    unsigned *bits, shift, mask;
    int low, high;
    const char *const *choices;
} ToonF1Field;

static ToonF1Field f1_fields[4*TOON_COUNT+80];
static unsigned f1_count;
static int confirm_slot=-1;
static void (*f1_set_float)(const char *,double);
static void (*f1_set_choice)(const char *,int);
static void (*f1_adjust)(const char *,int);
static RmNativeGuestArenaStatsFn arena_stats;

static int f1_value(const ToonF1Field *field){
    return field->value?*field->value:(int)((*field->bits>>field->shift)&field->mask);
}

static bool f1_field(const char *key,const char *label,ToonF1Field field){
    if(f1_count>=sizeof f1_fields/sizeof *f1_fields || strlen(key)>=sizeof field.key)return false;
    int value=f1_value(&field), handle;
    if(field.choices){
        handle=rm.setting_choice(api,key,"mods",key,label,"",field.choices,field.high+1,field.choices[value]);
    }else if(field.high==1 && field.low==0){
        handle=rm.setting_bool(api,key,"mods",key,label,"",value);
    }else{
        handle=rm.setting_float(api,key,"mods",key,label,"",value,field.low,field.high,1.);
    }
    if(handle<0)return false;
    strcpy(field.key,key);
    f1_fields[f1_count++]=field;
    return true;
}

static int f1_choice(const RmHostApi *a,const char *key,const char *const *choices,int count){
    char value[64];
    if(!rm.config_get_choice(a,key,value,sizeof value))
        for(int i=0;i<count;i++)if(!strcmp(value,choices[i]))return i;
    return -1;
}

static const struct {const char *key,*label,*help;float *value;double min,max;} shadow_controls[]={
    {"shadow_radius","自阴影柔化倍率","0 为单点采样，1 为预设柔化。省电模式沿用单点采样。",&shadow_radius,0.,2.},
    {"shadow_strength","自阴影强度倍率","1 保留预设强度，0 去掉阴影压暗。",&shadow_strength,0.,2.},
    {"shadow_depth_bias","自阴影深度偏移倍率","调高可减少掠射角噪点。1 为默认。",&shadow_depth_bias,.5,3.},
};

static void update_f1_settings(const RmHostApi *a){
    bool changed=false, shadow_changed=false;
    for(unsigned i=0;i<sizeof shadow_controls/sizeof *shadow_controls;i++){
        const typeof(*shadow_controls) *s=&shadow_controls[i];
        double value;
        if(!rm.config_get_float(a,s->key,&value) && value>=s->min && value<=s->max && *s->value!=(float)value){
            *s->value=(float)value;
            shadow_changed=true;
        }
    }
    for(unsigned i=0;i<f1_count;i++){
        const ToonF1Field *f=&f1_fields[i];
        int value;
        if(f->choices){
            value=f1_choice(a,f->key,f->choices,f->high+1);
            if(value<0)continue;
        }else if(f->high==1 && f->low==0){
            if(rm.config_get_bool(a,f->key,&value))continue;
        }else{
            double number;
            if(rm.config_get_float(a,f->key,&number) || !(number>=f->low && number<=f->high))continue;
            value=(int)(number+(number<0?-.5:.5));
        }
        if(value==f1_value(f))continue;
        if(f->value)*f->value=value;
        else *f->bits=(*f->bits&~(f->mask<<f->shift))|((unsigned)value<<f->shift);
        changed=true;
    }
    if(changed){
        profiles.initialized|=profiles.independent;
        set_shadow_group(fx.v[SELF_ON]);
        if(!profiles.masks)mask_preview=0;
    }
    if(changed || shadow_changed)publish_settings();
    if(shadow_changed)trace("[Anime Toon] F1 shadow radius=%.2f strength=%.2f depth bias=%.2f",
                           shadow_radius,shadow_strength,shadow_depth_bias);
}

static void sync_f1_draft(void){
    for(unsigned i=0;i<f1_count;i++){
        const ToonF1Field *f=&f1_fields[i];
        int value=f1_value(f);
        char row[64];
        snprintf(row,sizeof row,"rm.anime-toon.%s",f->key);
        if(f->choices)f1_set_choice(row,value);
        else if(f->high==1 && f->low==0)f1_adjust(row,value?1:-1);
        else f1_set_float(row,value);
    }
    publish_settings();
}

static void save_f1_settings(const RmHostApi *a,void *user,const char *event,double dt){
    (void)user;(void)event;(void)dt;
    update_f1_settings(a);
    ToonSnapshot current;
    capture_snapshot(&current);
    if(!memcmp(&current,&bank.active,sizeof current))return;
    ToonSnapshot previous=bank.active;
    bank.active=current;
    if(!commit_bank()){
        bank.active=previous;
        rm.notify(a,"Anime Toon","写入预设存档失败，请检查 anime-toon/data。");
    }
}

enum ToonF1Action { CARTOON_SHADOW, CARTOON, REAL, REAL2, RESET_ALL,
                   LOAD_SLOT, STORE_SLOT, CONFIRM_SLOT, PREVIEW_MASK, SHOW_STATUS,
                   COPY_HUNTER, COPY_WEAPON, COPY_PALICO };

static void apply_style(enum ToonF1Action style){
    copy_bytes(settings,toon_defaults,sizeof settings);
    if(style==REAL){
        for(unsigned i=0;i<TOON_COUNT;i++)
            if(profile_field(i) && i!=TOON_normal_strength)settings[i]=realistic_preset[i];
        settings[TOON_outline]=0;
    }else if(style==REAL2){
        copy_bytes(settings,realistic2_preset,sizeof settings);
    }
    init_profiles();
    light=(HunterLight)LIGHT_DEFAULT;
    reset_shadow_group(style==CARTOON_SHADOW);
    mask_preview=0;
}

static void f1_action(const RmHostApi *a,void *user){
    enum ToonF1Action action=(enum ToonF1Action)(uintptr_t)user;
    update_f1_settings(a);
    int armed=confirm_slot;
    confirm_slot=-1;
    const char *message=NULL;
    if(action<=REAL2){
        apply_style(action);
        sync_f1_draft();
        message="已应用内置预设。按 F1 菜单的「保存」保留当前效果。";
    }else if(action==RESET_ALL){
        fx=(FeatureSettings)FX_DEFAULTS;
        apply_style(CARTOON_SHADOW);
        for(unsigned i=0;i<sizeof shadow_controls/sizeof *shadow_controls;i++){
            char row[64];
            snprintf(row,sizeof row,"rm.anime-toon.%s",shadow_controls[i].key);
            f1_set_float(row,1.);
        }
        sync_f1_draft();
        update_f1_settings(a);
        message="已恢复默认效果，自定义预设槽已保留。";
    }else if(action==SHOW_STATUS){
        char status[360];
        RmGuestArenaStats arena_info={.size=sizeof arena_info,.version=1};
        bool have_arena=arena_stats && !arena_stats(&arena_info);
        int len=snprintf(status,sizeof status,"%s · 法线与遮罩 %u 张，%.2f MiB\n复用 %u 张 · 内存 %.2f MiB（峰值 %.2f）\n分配失败 %u · 扩展 %u",
                         ready?"渲染已就绪":"渲染尚未就绪",normal_used,normal_end/1048576.,alias_count,
                         gpu_live/1048576.,gpu_peak/1048576.,gpu_failures,atx_count);
        if(have_arena && len>0 && (size_t)len<sizeof status)
            snprintf(status+len,sizeof status-len,"\n全部模组使用 %.2f MiB",arena_info.live_bytes/1048576.);
        rm.notify(a,"Anime Toon",status);
        return;
    }else if(action==PREVIEW_MASK){
        if(profiles.masks){
            mask_preview=!mask_preview;
            publish_settings();
            message=mask_preview?"正在显示材质分区，再按一次结束预览。":"已结束材质分区预览。";
        }else message="请先开启模型遮罩。";
    }else if(action>=COPY_HUNTER){
        unsigned object=action-COPY_HUNTER;
        copy_bytes(profiles.values[object],settings,sizeof settings);
        profiles.polish[object+1]=profiles.polish[0];
        profiles.initialized|=1u<<object;
        profiles.independent|=1u<<object;
        sync_f1_draft();
        message="已复制共用参数并开启独立着色。";
    }else{
        int slot=f1_choice(a,"preset_slot",slot_names,PRESET_COUNT);
        if(slot<0)return;
        bool filled=(bank.used&(1u<<slot))!=0;
        if(action==LOAD_SLOT){
            if(filled){
                apply_snapshot(&bank.slots[slot]);
                sync_f1_draft();
                message="已应用自定义预设。按 F1 菜单的「保存」保留当前效果。";
            }else message="该预设槽为空。";
        }else if(action==STORE_SLOT && filled){
            confirm_slot=slot;
            message="该槽已有预设，请选择「确认覆盖预设」。";
        }else if(action==CONFIRM_SLOT && slot!=armed){
            message="请先对当前槽选择「保存到预设槽」。";
        }else message=store_preset((unsigned)slot)?"自定义预设已保存。":"保存失败，原预设仍可使用。";
    }
    if(message)rm.notify(a,"Anime Toon",message);
}

static bool register_f1_action(const char *key,const char *label,const char *help,enum ToonF1Action action){
    return rm.setting_action(api,key,"mods",label,help,f1_action,(void *)(uintptr_t)action)>0;
}

static bool f1_toon_field(unsigned object,unsigned field,const char *label){
    char key[40], title[96];
    if(object){
        snprintf(key,sizeof key,"object%u_%s",object,controls[field].key);
        snprintf(title,sizeof title,"%s · %.*s",object_names[object],(int)strcspn(label,"#"),label);
    }else{
        snprintf(key,sizeof key,"%s",controls[field].key);
        snprintf(title,sizeof title,"%.*s",(int)strcspn(label,"#"),label);
    }
    const char *const *choices=field==TOON_quality?quality_names:field==TOON_palette?palette_names:NULL;
    int *value=object?&profiles.values[object-1][field]:&settings[field];
    return f1_field(key,title,(ToonF1Field){.value=value,.low=controls[field].low,.high=controls[field].high,.choices=choices});
}

static bool register_object_fields(bool can_sync){
    for(unsigned object=0;object<4;object++){
        char key[40], label[96];
        if(object){
            snprintf(key,sizeof key,"object%u_independent",object);
            snprintf(label,sizeof label,"%s · 独立着色",object_names[object]);
            if(!f1_field(key,label,(ToonF1Field){.bits=&profiles.independent,.shift=object-1,.mask=1,.high=1}))return false;
            snprintf(key,sizeof key,"object%u_copy",object);
            snprintf(label,sizeof label,"%s · 复制共用参数",object_names[object]);
            if(can_sync && !register_f1_action(key,label,"复制共用参数并开启独立着色。",COPY_HUNTER+object-1))return false;
        }
        snprintf(key,sizeof key,"object%u_polish",object);
        snprintf(label,sizeof label,"%s · 光影细化 (%%)",object_names[object]);
        if(!f1_field(key,label,(ToonF1Field){.value=&profiles.polish[object],.high=100}))return false;
        for(unsigned field=0;field<TOON_COUNT;field++){
            if(!profile_field(field) || (object>=2 && field==TOON_normal_strength))continue;
            const char *title=controls[field].label;
            if(field>=TOON_ao_red && field<=TOON_ao_blue){
                snprintf(label,sizeof label,"遮蔽颜色 · %s",channels[field-TOON_ao_red]);
                title=label;
            }
            if(!f1_toon_field(object,field,title))return false;
        }
    }
    return true;
}

static bool register_effect_fields(void){
    static const struct {const char *key,*label;int *value;int low,high;} fields[]={
        {"self_enabled","自阴影与人物辉光",&fx.v[SELF_ON],0,1},
        {"sun_lit","自阴影 · 受光面亮度 (%)",&light.lit,0,200},
        {"self_amount","自阴影 · 基础强度 (%)",&fx.v[SELF_AMOUNT],0,100},
        {"self_soft","自阴影 · 基础柔和度 (%)",&fx.v[SELF_SOFT],0,100},
        {"self_gradient","自阴影 · 明暗过渡 (%)",&fx.v[SELF_GRAD],0,100},
        {"self_form","自阴影 · 背光面强度 (%)",&fx.v[SELF_FORM],0,100},
        {"bloom_threshold","人物辉光 · 阈值 (%)",&bloom_cfg.threshold,0,100},
        {"bloom_gain","人物辉光 · 强度 (%)",&bloom_cfg.gain,0,400},
        {"bloom_radius","人物辉光 · 范围 (px)",&bloom_cfg.radius,4,64},
        {"edge_enabled","边缘辉光",&light.enabled,0,1},
        {"edge_amount","边缘辉光 · 强度 (%)",&light.amount,0,150},
        {"edge_width","边缘辉光 · 半径 (px)",&light.width,2,24},
        {"air_enabled","场景空气透视",&fx.v[AIR_ON],0,1},
        {"air_amount","空气透视 · 远景浓度 (%)",&fx.v[AIR_AMOUNT],0,100},
        {"air_start","空气透视 · 起雾距离",&fx.v[AIR_START],20,500},
        {"air_auto","空气透视 · 跟随场景雾色 (%)",&fx.v[AIR_AUTO],0,100},
        {"use_masks","使用模型遮罩",&profiles.masks,0,1},
    };
    for(unsigned i=0;i<sizeof fields/sizeof *fields;i++){
        const typeof(*fields) *f=&fields[i];
        if(!f1_field(f->key,f->label,(ToonF1Field){.value=f->value,.low=f->low,.high=f->high}))return false;
    }
    for(unsigned c=0;c<3;c++){
        char key[40], label[96];
        const struct {const char *key,*label;int *value;unsigned *packed;} colors[]={
            {"shadow_color","阴影颜色",&fx.v[SELF_RGB+c],NULL},
            {"bloom_color","人物辉光颜色",NULL,&bloom_cfg.tint},
            {"edge_color","边缘辉光颜色",NULL,&light.rgb},
            {"air_color","空气透视雾色",&fx.v[AIR_RGB+c],NULL},
        };
        for(unsigned i=0;i<sizeof colors/sizeof *colors;i++){
            snprintf(key,sizeof key,"%s_%u",colors[i].key,c);
            snprintf(label,sizeof label,"%s · %s",colors[i].label,channels[c]);
            if(!f1_field(key,label,(ToonF1Field){.value=colors[i].value,.bits=colors[i].packed,
                                                .mask=255,.shift=8*c,.high=255}))return false;
        }
    }
    for(unsigned zone=0;zone<4;zone++){
        char key[40], label[96];
        for(unsigned i=0;i<2;i++){
            snprintf(key,sizeof key,"shadow_zone%u_%u",zone,i);
            snprintf(label,sizeof label,"%s · 阴影内%s (%%)",zones[zone],i?"边缘光":"高光");
            if(!f1_field(key,label,(ToonF1Field){.value=&lights.pair[zone][i],.high=200}))return false;
        }
        if(!zone)continue;
        static const char *const response[]={"高光倍率","边缘光倍率","暗面提亮"};
        for(unsigned i=0;i<3;i++){
            snprintf(key,sizeof key,"mask_zone%u_%u",zone,i);
            snprintf(label,sizeof label,"%s · 遮罩%s (%%)",zones[zone],response[i]);
            if(!f1_field(key,label,(ToonF1Field){.value=&profiles.response[zone-1][i],.high=i==2?100:250}))return false;
        }
    }
    return true;
}

static bool register_f1_settings(const RmHostApi *a){
    f1_set_float=(void*)host_symbol("rm_ui_set_float");
    f1_set_choice=(void*)host_symbol("rm_ui_set_choice");
    f1_adjust=(void*)host_symbol("rm_ui_adjust");
    arena_stats=(RmNativeGuestArenaStatsFn)host_symbol("rm_native_guest_arena_stats");
    bool can_sync=f1_set_float && f1_set_choice && f1_adjust;
    for(unsigned i=0;i<sizeof shadow_controls/sizeof *shadow_controls;i++){
        const typeof(*shadow_controls) *s=&shadow_controls[i];
        if(rm.setting_float(a,s->key,"mods",s->key,s->label,s->help,1.,s->min,s->max,.05)<0)return false;
    }
    if(can_sync){
        if(!register_f1_action("style_cartoon_shadow","应用预设 · 卡通自阴影","应用后可继续调整，按「保存」保留。",CARTOON_SHADOW) ||
           !register_f1_action("style_cartoon","应用预设 · 卡通","",CARTOON) ||
           !register_f1_action("style_real","应用预设 · 写实","",REAL) ||
           !register_f1_action("style_real2","应用预设 · 写实2","",REAL2) ||
           !register_f1_action("reset_all","恢复全部默认效果","作为本次 F1 草稿，可放弃。保留六个自定义预设槽。",RESET_ALL))return false;
    }
    if(rm.setting_choice(a,"preset_slot","mods","preset_slot","自定义预设槽","选择要读取或写入的槽。",slot_names,PRESET_COUNT,slot_names[0])<0 ||
       (can_sync && !register_f1_action("load_slot","应用预设槽","载入所选槽，按 F1 的「保存」保留当前效果。",LOAD_SLOT)) ||
       !register_f1_action("store_slot","保存到预设槽","保存当前效果，已有预设时需要再确认。",STORE_SLOT) ||
       !register_f1_action("confirm_slot","确认覆盖预设","只确认刚才选择的预设槽。",CONFIRM_SLOT) ||
       !register_f1_action("preview_mask","切换材质分区预览","再次确认可结束预览。",PREVIEW_MASK) ||
       !register_f1_action("show_status","查看渲染和资源状态","查看载入状态、内存用量和扩展数量。",SHOW_STATUS))return false;
    static const struct {unsigned field;const char *label;} general[]={
        {TOON_shading_enabled,"卡通着色"},{TOON_hunter_enabled,"猎人着色"},{TOON_weapon_enabled,"武器着色"},
        {TOON_palico_enabled,"随从猫着色"},{TOON_quality,"渲染质量"},{TOON_normal_debug,"预览变换后的法线"},
        {TOON_outline,"模型描边"},{TOON_line_width,"描边 · 线宽 (px)"},{TOON_line_opacity,"描边 · 不透明度 (%)"},
        {TOON_line_red,"描边 · 红"},{TOON_line_green,"描边 · 绿"},{TOON_line_blue,"描边 · 蓝"},
        {TOON_silhouette,"遮挡剪影"},{TOON_silhouette_weapon,"剪影 · 包含武器"},{TOON_silhouette_palico,"剪影 · 包含随从猫"},
        {TOON_silhouette_width,"剪影 · 线宽 (px)"},{TOON_silhouette_opacity,"剪影 · 不透明度 (%)"},
        {TOON_silhouette_red,"剪影 · 红"},{TOON_silhouette_green,"剪影 · 绿"},{TOON_silhouette_blue,"剪影 · 蓝"},
    };
    for(unsigned i=0;i<sizeof general/sizeof *general;i++)if(!f1_toon_field(0,general[i].field,general[i].label))return false;
    if(!register_effect_fields() || !register_object_fields(can_sync))return false;
    trace("[Anime Toon] F1 native settings ready: %u rendering rows, preset actions=%u",f1_count+3,can_sync);
    return true;
}
