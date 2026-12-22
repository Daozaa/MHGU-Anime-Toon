// GU 1.4.0. Mount only via Forge. Read/write private files on savedata:
// with the same nn::fs imports used by the game. RomFS stays read-only.
extern bool forge_fs_mountSaveData(void);
extern void forge_fs_unmountSaveData(void);
#define NFS(off, result, ...) ((result (*)(__VA_ARGS__))(*(const uintptr_t *)(fsbase+(off))))
static bool storage_mount(void) {
    uintptr_t fsbase = forge_mem_getMainTextAddr();
    if (!fsbase || *(const unsigned *)(fsbase+0x27b354) != 0xe1a06000 ||
        *(const unsigned *)(fsbase+0x288d20) != 0xe301037c)
        return false;
    return forge_fs_mountSaveData();
}
static bool disk_read(const char *path, void *to, unsigned size) {
    uintptr_t fsbase = forge_mem_getMainTextAddr();
    unsigned h, got=0;
    uint64_t n=0;
    if (NFS(0x1838280,unsigned,unsigned*,const char*,int)(&h,path,1)) return false;
    bool ok = !NFS(0x1838258,unsigned,uint64_t*,unsigned)(&n,h) && n==size &&
              !NFS(0x183825c,unsigned,unsigned*,unsigned,uint64_t,void*,unsigned)(&got,h,0,to,size) && got==size;
    NFS(0x1838268,void,unsigned)(h);
    return ok;
}
static bool disk_write(const char *path, const void *from, unsigned size) {
    uintptr_t fsbase = forge_mem_getMainTextAddr();
    unsigned h, flush=1;
    if (NFS(0x1838280,unsigned,unsigned*,const char*,int)(&h,path,2)) {
        if (NFS(0x183827c,unsigned,const char*,uint64_t)(path,size) ||
            NFS(0x1838280,unsigned,unsigned*,const char*,int)(&h,path,2))
            return false;
    }
    uint64_t n=0;
    bool ok = !NFS(0x1838258,unsigned,uint64_t*,unsigned)(&n,h) &&
              (n==size || !NFS(0x1838284,unsigned,unsigned,uint64_t)(h,size)) &&
              !NFS(0x1838260,unsigned,unsigned,uint64_t,const void*,unsigned,const unsigned*)(h,0,from,size,&flush);
    NFS(0x1838268,void,unsigned)(h);
    return ok;
}
#undef NFS
// Two generations: an interrupted write never invalidates the most recent
// good record. Check the length, format, generation and payload on read.
typedef struct { unsigned magic, serial, check; } ConfigHeader;
static unsigned disk_check(const ConfigHeader *h,unsigned size) {
    const uint8_t *p=(const uint8_t *)(h+1);
    unsigned v=h->magic ^ h->serial ^ size;
    for (unsigned j=0;j<size-sizeof(*h);++j) v=(v^p[j])*16777619u;
    return v;
}
static bool record_read(const char *path,ConfigHeader *h,unsigned size,unsigned magic) {
    return disk_read(path,h,size) && h->magic==magic && h->check==disk_check(h,size);
}
static bool record_load(const char *const paths[2],ConfigHeader *out,ConfigHeader *tmp,unsigned size,unsigned magic) {
    bool a=record_read(paths[0],out,size,magic);
    bool b=record_read(paths[1],tmp,size,magic);
    if (b && (!a || (int32_t)(tmp->serial-out->serial)>0))
        for(unsigned j=0;j<size;j++) ((uint8_t*)out)[j]=((uint8_t*)tmp)[j];
    if(!a && !b)out->serial=0;
    return a || b;
}
static bool record_commit(const char *const paths[2],ConfigHeader *h,ConfigHeader *verify,unsigned size,unsigned magic) {
    h->magic=magic;
    h->serial++;
    h->check=disk_check(h,size);
    const char *path=paths[h->serial&1];
    if(disk_write(path,h,size) && record_read(path,verify,size,magic) &&
       h->check==verify->check && h->serial==verify->serial) return true;
    h->serial--;
    return false;
}
