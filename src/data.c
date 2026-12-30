#include "data.h"
#include <windows.h>
#include <math.h>

Source source_open(const char *path) {
    Source s={0};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);
    WCHAR *w=calloc(n,sizeof(WCHAR));
    if (!n || !w) {free(w);return s;}
    MultiByteToWideChar(CP_UTF8,0,path,-1,w,n);
    HANDLE h=CreateFileW(w,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    free(w);
    if (h==INVALID_HANDLE_VALUE) return s;
    s.file=h;
    LARGE_INTEGER size;
    if (GetFileSizeEx(h,&size) && size.QuadPart>0) {
        s.mapping=CreateFileMappingW(h,NULL,PAGE_READONLY,0,0,NULL);
        if (s.mapping) s.bytes.p=MapViewOfFile(s.mapping,FILE_MAP_READ,0,0,0);
        if (s.bytes.p) s.bytes.n=size.QuadPart;
    }
    if (!s.bytes.p) source_close(&s);
    return s;
}
void source_close(Source *s) {
    if(s->bytes.p) UnmapViewOfFile(s->bytes.p);
    if(s->mapping) CloseHandle(s->mapping);
    if(s->file) CloseHandle(s->file);
    *s=(Source){0};
}
bool safe_path(const char *name) {
    if(!name || !*name || strpbrk(name,"\\:") || name[0]=='/') return false;
    while (*name) {
        size_t n=strcspn(name,"/");
        if(!n || name[n-1]=='.' || name[n-1]==' ') return false;
        name+=n;
        if(*name) name++;
    }
    return true;
}

static Value decode(Bytes *b,int depth,int *budget) {
    Value v={0};
    if (!b->n || depth>48 || --*budget<0) goto bad;
    int h=*take(b,1).p;
    v.kind=NUMBER;
    if (h<128 || h>=224) v.number=(int8_t)h;
    else if (h==192) v.kind=EMPTY;
    else if (h==194 || h==195) v.number=h==195;
    else if (h==202) {
        uint32_t bits=be32(b);
        float f;
        memcpy(&f,&bits,4);
        v.number=f;
    } else if (h==203) {
        uint64_t bits=read_num(b,8,true);
        memcpy(&v.number,&bits,8);
    } else if (h>=204 && h<=211) {
        int n=1<<(h&3);
        uint64_t x=read_num(b,n,true);
        if(h>=208) v.number=(double)((int64_t)(x<<(64-8*n))>>(64-8*n));
        else v.number=(double)x;
    } else if(h<160 || h>=220) {
        v.kind=((h<144 || h>=222)?MAP:LIST);
        v.count=h<160 ? (h&15) : read_num(b,(h&1)?4:2,true);
        size_t n=v.count*(v.kind==MAP?2:1);
        if(n>b->n || n>(size_t)*budget) goto bad;
        v.raw=*b;
        for(size_t i=0;i<n;i++){
            decode(b,depth+1,budget);
            if(!b->p) goto bad;
        }
        v.raw.n-=b->n;
    } else {
        size_t n;
        if(h<192){v.kind=TEXT;n=h&31;}
        else if(h>=217){v.kind=TEXT;n=read_num(b,1<<(h-217),true);}
        else if(h>=212){v.kind=EXT;n=1+(1<<(h-212));}
        else if(h>=199){v.kind=EXT;n=1+read_num(b,1<<(h-199),true);}
        else if(h>=196){v.kind=BIN;n=read_num(b,1<<(h-196),true);}
        else goto bad;
        v.raw=take(b,n);
    }
    if (b->p && isfinite(v.number)) return v;
bad:
    *b=(Bytes){0};
    return (Value){0};
}
Value unpack(Bytes *src) {
    int budget=2000000;
    return decode(src,0,&budget);
}
Value member(Value v,const char *name) {
    if(v.kind==MAP) for(size_t i=0;i<v.count;i++){
        Value k=unpack(&v.raw),val=unpack(&v.raw);
        if(k.kind==TEXT && eq(k.raw,name))return val;
    }
    return (Value){0};
}
Value item(Value v,size_t i) {
    if(v.kind==LIST && i<v.count){
        while(i--)unpack(&v.raw);
        return unpack(&v.raw);
    }
    return (Value){0};
}
int integer(Value v,int fallback) {
    return v.kind==NUMBER && v.number>=INT32_MIN && v.number<=INT32_MAX &&
        v.number==(int)v.number ? (int)v.number:fallback;
}

bool save_new(const char *path,const char *suffix,Bytes data){
    if(!path || !data.p || !data.n || data.n>UINT32_MAX)return false;
    size_t n=strlen(path),ext=strlen(suffix);
    if(!ext || n<=ext || _stricmp(path+n-ext,suffix))return false;
    if(strchr(path+(n>2 && path[1]==':'?2:0),':'))return false;
    int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);
    wchar_t *dest=length?calloc(length,sizeof(wchar_t)):NULL;
    if(!dest)return false;
    MultiByteToWideChar(CP_UTF8,0,path,-1,dest,length);
    HANDLE h=CreateFileW(dest,GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    free(dest);
    if(h==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    bool ok=WriteFile(h,data.p,(DWORD)data.n,&written,NULL) && written==data.n && FlushFileBuffers(h);
    if(!ok){
        FILE_DISPOSITION_INFO cleanup={TRUE};
        SetFileInformationByHandle(h,FileDispositionInfo,&cleanup,sizeof(cleanup));
    }
    return CloseHandle(h) && ok;
}
