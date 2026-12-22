// Hunter Wardrobe 1.8 serves a fresh HWM1 table via the game filesystem.
// Legacy wardrobes provide the same structure on disk.
// Keep the suffix in the GPU cache key. Remove it only for sidecar file I/O.
static const char *outfit_dir(unsigned id)
{
    static struct { uint32_t magic, count; char dir[200][256]; } table;
    if(!table.magic){
        unsigned f=0,got=0;
        unsigned (*open)(unsigned*,const char*,int)=(void*)*(uintptr_t*)(main_text+0x1838280);
        unsigned (*read)(unsigned*,unsigned,uint64_t,void*,unsigned)=(void*)*(uintptr_t*)(main_text+0x183825c);
        void (*close)(unsigned)=(void*)*(uintptr_t*)(main_text+0x1838268);
        if(open(&f,"app:/nativeNX/wardrobe/paths.bin",1))return 0;
        bool ok=!read(&got,f,0,&table,sizeof(table)) && got==sizeof(table);
        close(f);
        if(!ok || table.magic!=0x314d5748 || table.count>200){table.magic=0;return 0;}
    }
    if(!id || id>table.count)return 0;
    const char *p=table.dir[id-1];
    if(!path_prefix(p,"app:/nativeNX/skin/mods/"))return 0;
    unsigned n=0;
    for(;n<256 && p[n];n++){
        if((unsigned char)p[n]<32 || (n>3 && p[n]==':') ||
           (p[n]=='.' && n<255 && p[n+1]=='.'))return 0;
    }
    return n>=9 && n<256 && name_equal(p+n-9,"nativeNX/")?p:0;
}
static bool sidecar(char *path,const char *name,bool material)
{
    unsigned n=0,pos=0;
    while(n<64 && name[n])n++;
    if(n<5||n>=64||!name_equal(name+n-4,"_ATN"))return false;
    n-=4;
    const char *root="app:/nativeNX/";
    if(n>=6 && path_prefix(name+n-6,"_HW")){
        unsigned id=0;
        for(unsigned j=n-3;j<n;j++){
            unsigned v=name[j]-'0'; if(v>9)return false;
            id=id*10+v;
        }
        root=outfit_dir(id);
        if(!root)return false;
        n-=6;
    }
    while(*root)path[pos++]=*root++;
    const char *sub=material?"anime_toon/masks/":"anime_toon/normals/";
    while(*sub)path[pos++]=*sub++;
    for(unsigned i=0;i<n;i++){
        char ch=name[i];
        if(ch!='\\' && ch!='_' && !(ch>='0' && ch<='9') &&
           !(ch>='a' && ch<='z') && !(ch>='A' && ch<='Z'))return false;
        path[pos++]=ch=='\\'?'/':ch;
    }
    if(material)copy_bytes(path+pos,".atm",5);
    else copy_bytes(path+pos,"_ATN.atn",9);
    return true;
}
