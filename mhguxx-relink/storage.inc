// Relink bda3906c uses CRT rename even for replacement, which fails on
// existing files under Windows. Commit in the DLL's own data directory.
#include <wchar.h>
__declspec(dllimport) unsigned long __stdcall GetModuleFileNameW(void *,wchar_t *,unsigned long);
__declspec(dllimport) int __stdcall GetModuleHandleExW(unsigned long,const wchar_t *,void **);
__declspec(dllimport) int __stdcall MoveFileExW(const wchar_t *,const wchar_t *,unsigned long);
__declspec(dllimport) int __stdcall CreateDirectoryW(const wchar_t *,void *);
__declspec(dllimport) unsigned long __stdcall GetCurrentProcessId(void);
static bool data_path(wchar_t *out,const char *path){
    void *module=NULL;
    if(!GetModuleHandleExW(6,(const wchar_t*)&data_path,&module))return false;
    unsigned n=GetModuleFileNameW(module,out,1024);
    if(!n || n>=930 || strlen(path)>62 || strpbrk(path,"/\\:") || strstr(path,".."))return false;
    wchar_t *name=wcsrchr(out,L'\\');
    if(!name)return false;
    wcscpy(name+1,L"data");
    CreateDirectoryW(out,NULL);
    name+=5;*name++=L'\\';
    while(*path)*name++=(unsigned char)*path++;
    *name=0;return true;
}
static bool storage_mount(void){return api!=NULL;}
static bool disk_read(const char *path,void *to,unsigned size){
    wchar_t name[1024];
    if(!data_path(name,path))return false;
    FILE *f=_wfopen(name,L"rb");if(!f)return false;
    bool ok=fread(to,1,size,f)==size && fgetc(f)==EOF && !ferror(f);
    fclose(f);return ok;
}
static bool disk_write(const char *path,const void *from,unsigned size){
    wchar_t name[1024],tmp[1080];
    if(!data_path(name,path))return false;
    swprintf(tmp,1080,L"%ls.%lu.tmp",name,GetCurrentProcessId());
    FILE *f=_wfopen(tmp,L"wb");if(!f)return false;
    bool ok=fwrite(from,1,size,f)==size;
    if(fclose(f)!=0)ok=false;
    // MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
    if(ok && MoveFileExW(tmp,name,9))return true;
    _wremove(tmp);return false;
}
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
