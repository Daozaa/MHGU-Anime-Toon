static bool slider(unsigned field,const char *format)
{
    int32_t *values=editing && profile_field(field)?profiles.values[editing-1]:settings;
    return igSliderInt(controls[field].label,&values[field],controls[field].low,controls[field].high,format,0);
}

static bool edit_color(const char *label,unsigned first)
{
    float color[3];
    for(unsigned i=0;i<3;i++) color[i]=settings[first+i]/255.f;
    if(!igColorEdit3(label,color,0)) return false;
    for(unsigned i=0;i<3;i++) settings[first+i]=(int)(scene_clamp(color[i],0.f,1.f)*255.f+0.5f);
    return true;
}

static int object_page,material_channel;
static bool reset_armed;

static bool toggle_setting(unsigned index,const char *label)
{
    bool enabled=settings[index]!=0;
    if(!igCheckbox(label,&enabled))return false;
    settings[index]=enabled;
    return true;
}
static bool button(const char *name)
{
    return igButton(name,(struct ImVec2){0,0});
}
static void default_fields(int32_t *dest,unsigned first,unsigned last)
{
    for(unsigned i=first;i<=last;i++)dest[i]=toon_defaults[i];
}

// Each built-in style is deterministic. Start clean, then overlay its values.
// This never touches the six user slots or reads stale files from romfs.
enum Style { CARTOON_SHADOW, CARTOON, REAL, REAL2 };
static void apply_style(enum Style style)
{
    copy_bytes(settings,toon_defaults,sizeof(settings));
    if(style==REAL){
        for(unsigned i=0;i<TOON_COUNT;i++)
            if(profile_field(i) && i!=TOON_normal_strength)settings[i]=realistic_preset[i];
        settings[TOON_outline]=0;
    }else if(style==REAL2){
        copy_bytes(settings,realistic2_preset,sizeof(settings));
    }
    init_profiles();
    // Scene atmosphere is independent of every character preset.
    light=(HunterLight)LIGHT_DEFAULT;
    reset_shadow_group(style==CARTOON_SHADOW);
    mask_preview=editing=object_page=material_channel=zone=shadow_page=0;
    reset_armed=false;
    confirm_slot=-1;
}

static bool quick_controls(void)
{
    bool changed=false;
    if(igCollapsingHeader_TreeNodeFlags("内置预设",0)){
        static const char *const labels[]={"卡通自阴影","卡通","写实","写实2"};
        for(int i=0;i<4;i++)if(button(labels[i])){apply_style((enum Style)i);changed=true;}
    }
    end_group();
    igSameLine(0,10);
    if(button(reset_armed?"确认重置###ToonReset":"全部重置###ToonReset")){
        if(reset_armed){fx=(FeatureSettings)FX_DEFAULTS;apply_style(CARTOON_SHADOW);changed=true;}
        else {reset_armed=true;confirm_slot=-1;}
    }
    if(reset_armed){
        igSameLine(0,6);
        if(button("取消##Reset"))reset_armed=false;
        igTextUnformatted("恢复卡通自阴影默认值，保留六个自定义预设。",0);
    }
    changed|=toggle_setting(TOON_hunter_enabled,"猎人");
    igSameLine(0,12);
    changed|=toggle_setting(TOON_weapon_enabled,"武器");
    igSameLine(0,12);
    changed|=toggle_setting(TOON_palico_enabled,"随从猫");
    igSameLine(0,12);
    changed|=toggle_setting(TOON_shading_enabled,"卡通着色");
    bool use_shadow=fx.v[SELF_ON];
    if(igCheckbox("自阴影与辉光",&use_shadow)){
        set_shadow_group(use_shadow);
        changed=true;
    }
    igSameLine(0,12);
    changed|=toggle_setting(TOON_outline,"模型描边");
    igSameLine(0,12);
    changed|=toggle_setting(TOON_silhouette,"遮挡剪影");
    changed|=igCombo_Str("渲染质量",&settings[TOON_quality],"完整\0均衡\0省电\0",3);
    if(settings[TOON_quality]==QUALITY_LIGHT)
        igTextUnformatted("省电模式暂停描边、剪影和两种辉光。",0);
    return changed;
}

static bool contour_panel(void)
{
    if(!igCollapsingHeader_TreeNodeFlags("描边与遮挡剪影##outlineControls",0))return false;
    bool changed=false;
    changed|=slider(TOON_line_width,"%d px");
    changed|=slider(TOON_line_opacity,"%d%%");
    changed|=edit_color("描边颜色",TOON_line_red);
    if(button("重置模型描边")){
        default_fields(settings,TOON_outline,TOON_line_blue);changed=true;
    }
    igTextUnformatted("遮挡剪影",0);
    changed|=toggle_setting(TOON_silhouette_weapon,"包含武器");
    igSameLine(0,10);
    changed|=toggle_setting(TOON_silhouette_palico,"包含随从猫");
    changed|=slider(TOON_silhouette_width,"%d px");
    changed|=slider(TOON_silhouette_opacity,"%d%%");
    changed|=edit_color("剪影颜色",TOON_silhouette_red);
    if(button("重置遮挡剪影")){
        settings[TOON_silhouette]=toon_defaults[TOON_silhouette];
        default_fields(settings,TOON_silhouette_weapon,TOON_silhouette_blue);changed=true;
    }
    unsigned status=__atomic_load_n(&contour_status,__ATOMIC_ACQUIRE);
    igTextUnformatted(!settings[TOON_silhouette]?"剪影已关闭":
        settings[TOON_quality]==QUALITY_LIGHT?"省电模式已暂停剪影":
        !settings[TOON_silhouette_opacity]?"不透明度为零，剪影不可见":
        !(status&OBS_FIELD)?"等待进入任务":
        !(status&OBS_MONSTERS)?"等待怪物入镜":
        !(status&OBS_HUNTER)?"等待猎人模型":
        !(status&OBS_COMPOSITE)?"等待画面合成":
        (status&MASK_MONSTER_OWNER)?"大型怪物遮挡时显示剪影":"小型怪物遮挡时显示剪影",0);
    return changed;
}

static bool material_panel(void)
{
    if(!igCollapsingHeader_TreeNodeFlags("材质遮罩##materialControls",0)){
        if(!mask_preview)return false;
        mask_preview=0;
        return true;
    }
    bool enabled=profiles.masks!=0;
    bool changed=igCheckbox("使用模型遮罩",&enabled);
    profiles.masks=enabled;
    if(enabled){
        bool debug=mask_preview!=0;
        igSameLine(0,8);
        changed|=igCheckbox("预览分区",&debug);
        mask_preview=debug;
        igCombo_Str("材质分区",&material_channel,"皮肤 · 红通道\0头发 · 绿通道\0金属 · 蓝通道\0",3);
        int32_t *r=profiles.response[material_channel];
        changed|=igSliderInt("高光倍率",r,0,250,"%d%%",0);
        changed|=igSliderInt("边缘光倍率",r+1,0,250,"%d%%",0);
        changed|=igSliderInt("暗面提亮",r+2,0,100,"%d%%",0);
        if(button("重置当前分区")){
            copy_bytes(r,defaults_mask[material_channel],sizeof(defaults_mask[0]));
            changed=true;
        }
        unsigned seen=__atomic_load_n(&active_masks,__ATOMIC_ACQUIRE);
        if(!seen)igTextUnformatted("当前未绘制带 .atm 的模型",0);
        else{
            igTextUnformatted("正在使用遮罩",0);
            if(seen&PLAYER_ALBEDO){igSameLine(0,8);igTextUnformatted("猎人",0);}
            if(seen&WEAPON_ALBEDO){igSameLine(0,8);igTextUnformatted("武器",0);}
            if(seen&PALICO_ALBEDO){igSameLine(0,8);igTextUnformatted("随从猫",0);}
        }
    }else mask_preview=0;
    if(button("重置全部材质遮罩")){
        profiles.masks=1;
        mask_preview=0;
        copy_bytes(profiles.response,defaults_mask,sizeof(defaults_mask));
        changed=true;
    }
    return changed;
}

static bool object_panel(void)
{
    if(!igCollapsingHeader_TreeNodeFlags("对象着色与法线##objectControls",0))return false;
    bool changed=false;
    if(igCombo_Str("调节对象",&editing,"共用参数\0猎人\0武器\0随从猫\0",4))object_page=0;
    int32_t *values=editing?profiles.values[editing-1]:settings;
    if(editing){
        unsigned bit=1u<<(editing-1);
        bool independent=(profiles.independent&bit)!=0;
        if(igCheckbox("独立着色",&independent)){
            if(independent && !(profiles.initialized&bit)){
                copy_bytes(values,settings,sizeof(settings));
                profiles.polish[editing]=profiles.polish[0];
                profiles.initialized|=bit;
            }
            if(independent)profiles.independent|=bit;
            else profiles.independent&=~bit;
            changed=true;
        }
        igSameLine(0,10);
        if(button("复制共用参数")){
            copy_bytes(values,settings,sizeof(settings));
            profiles.polish[editing]=profiles.polish[0];
            profiles.initialized|=bit;profiles.independent|=bit;
            independent=true;changed=true;
        }
        if(!independent){igTextUnformatted("当前跟随共用参数。",0);return changed;}
    }
    igCombo_Str("参数组",&object_page,editing<2?
        "整体调色\0镜头光照\0边缘光与高光\0环境光遮蔽\0法线贴图\0":
        "整体调色\0镜头光照\0边缘光与高光\0环境光遮蔽\0",5);
    changed|=igSliderInt("光影细化",&profiles.polish[editing],0,100,"%d%%",0);
    if(object_page==0){
        changed|=slider(TOON_hue,"%+d°");
        changed|=slider(TOON_saturation,"%d%%");
        changed|=slider(TOON_brightness,"%+d%%");
        changed|=slider(TOON_contrast,"%d%%");
        changed|=slider(TOON_gamma,"%d%%");
    }else if(object_page==1){
        for(unsigned i=TOON_cutoff;i<=TOON_dark;i++)changed|=slider(i,"%d%%");
        changed|=slider(TOON_yaw,"%d°");changed|=slider(TOON_pitch,"%d°");
        changed|=slider(TOON_bounce,"%d%%");changed|=slider(TOON_scatter,"%d%%");
        changed|=slider(TOON_warm,"%d%%");
        changed|=igCombo_Str("渐变配色",&values[TOON_palette],"冷紫\0暖色\0自定义\0关闭\0",4);
        if(values[TOON_palette]==2 && !has_custom_ramp)igTextUnformatted("请检查 defaults/ramp.txt 的颜色格式",0);
        if(values[TOON_palette]!=3)changed|=slider(TOON_ramp,"%d%%");
    }else if(object_page==2){
        changed|=slider(TOON_rim,"%d%%");
        changed|=slider(TOON_rim_width,"%d%%");
        changed|=slider(TOON_rim_hardness,"%d%%");
        changed|=slider(TOON_rim_warm,"%d%%");
        changed|=slider(TOON_satin,"%d%%");
        changed|=slider(TOON_satin_width,"%d%%");
    }else if(object_page==3){
        changed|=slider(TOON_ao,"%d%%");
        changed|=slider(TOON_ao_radius,"%d");
        float color[3];
        for(unsigned c=0;c<3;c++)color[c]=values[TOON_ao_red+c]/255.f;
        if(igColorEdit3("遮蔽颜色",color,0)){
            for(unsigned c=0;c<3;c++)values[TOON_ao_red+c]=(int)(scene_clamp(color[c],0.f,1.f)*255.f+0.5f);
            changed=true;
        }
    }else{
        changed|=slider(TOON_normal_strength,"%d%%");
        changed|=toggle_setting(TOON_normal_debug,controls[TOON_normal_debug].label);
    }
    if(button("重置当前参数组")){
        switch(object_page){
        case 0:
            values[TOON_saturation]=toon_defaults[TOON_saturation];
            default_fields(values,TOON_hue,TOON_brightness);break;
        case 1:
            default_fields(values,TOON_cutoff,TOON_warm);
            values[TOON_bounce]=toon_defaults[TOON_bounce];
            default_fields(values,TOON_palette,TOON_scatter);break;
        case 2:
            default_fields(values,TOON_rim,TOON_satin_width);
            values[TOON_rim_hardness]=toon_defaults[TOON_rim_hardness];break;
        case 3:default_fields(values,TOON_ao,TOON_ao_blue);break;
        case 4:values[TOON_normal_strength]=toon_defaults[TOON_normal_strength];settings[TOON_normal_debug]=0;break;
        }
        profiles.polish[editing]=100;
        changed=true;
    }
    igSameLine(0,8);
    if(button("重置当前对象")){
        for(unsigned i=0;i<TOON_COUNT;i++)if(profile_field(i))values[i]=toon_defaults[i];
        profiles.polish[editing]=100;
        if(editing<2)settings[TOON_normal_debug]=0;
        changed=true;
    }
    return changed;
}

static void draw_panel(void)
{
    if(!ready){igTextUnformatted("卡通着色器未载入，请检查版本与日志。",0);return;}
    bool changed=quick_controls();
    if(changed)confirm_slot=-1;
    preset_panel();
    changed|=shadow_panel();
    changed|=object_panel();
    changed|=contour_panel();
    changed|=edge_glow_panel();
    changed|=material_panel();
    changed|=air_panel();
    if(igCollapsingHeader_TreeNodeFlags("运行状态与资源###ATStats",0)){
        char line[160];
        snprintf(line,sizeof line,"Relink v%u · 描边 %u × %u",api->version,mask_width,mask_height);
        igTextUnformatted(line,0);
        snprintf(line,sizeof line,"本模组申请 %.2f MiB · 峰值 %.2f",gpu_live/1048576.,gpu_peak/1048576.);
        igTextUnformatted(line,0);
        RmGuestArenaStats stats={.size=sizeof stats,.version=1};
        if(arena_stats && arena_stats(&stats)==0){
            snprintf(line,sizeof line,"全部模组已用 %.2f MiB",stats.live_bytes/1048576.);
            igTextUnformatted(line,0);
            snprintf(line,sizeof line,"可复用 %.2f · 最大块 %.2f MiB",stats.reusable_bytes/1048576.,stats.largest_free/1048576.);
            igTextUnformatted(line,0);
        }
        snprintf(line,sizeof line,"法线与遮罩 %u 张 · %.2f / %u MiB",normal_used,normal_end/1048576.,NORMAL_STORE_BYTES>>20);
        igTextUnformatted(line,0);
        snprintf(line,sizeof line,"复用 %u 张 · 节省 %.2f MiB",alias_count,map_saved/1048576.);
        igTextUnformatted(line,0);
        snprintf(line,sizeof line,"直接读取 %u · 回退 %u · 分配失败 %u",direct_views,map_failures,gpu_failures);
        igTextUnformatted(line,0);
    }
    if(atx_count && igCollapsingHeader_TreeNodeFlags("已加载的扩展 · API v1###ATX",0)){
        for(unsigned i=0;i<atx_count;i++){
            igTextUnformatted(atx_clients[i].id,0);
            if(atx_clients[i].required&ATX_OUTLINE){igSameLine(0,8);igTextUnformatted("描边策略",0);}
            if(atx_clients[i].required&ATX_SURFACE){igSameLine(0,8);igTextUnformatted("材质策略",0);}
        }
    }
    end_group();
    if(changed){
        publish_settings();
        dirty_frames=10;
        preset_result=0;save_status=0;
        reset_armed=false;confirm_slot=-1;
    }
    if(save_status<0)igTextUnformatted("设置未保存，请检查模组的 data 目录。",0);
    else igTextUnformatted(dirty_frames?"正在保存设置…":"当前设置自动保存",0);
}
