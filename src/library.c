#include "library.h"
#include <windows.h>
#include <SDL3/SDL.h>

static bool scan(wchar_t *buf,int pos,const char *suffix,Visit callback,void *context,int depth,Visit folders){
    if(depth>64 || pos+MAX_PATH+4>=32767)return true;
    wcscpy(buf+pos,L"\\*");
    WIN32_FIND_DATAW info;
    HANDLE h=FindFirstFileExW(buf,FindExInfoBasic,&info,FindExSearchNameMatch,NULL,FIND_FIRST_EX_LARGE_FETCH);
    if(h==INVALID_HANDLE_VALUE)return !folders || GetLastError()==ERROR_FILE_NOT_FOUND;
    bool ok=true;
    do{
        if(!wcscmp(info.cFileName,L".") || !wcscmp(info.cFileName,L"..") ||
           (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        wcscpy(buf+pos+1,info.cFileName);
        int end=pos+1+(int)wcslen(info.cFileName);
        bool folder=(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        if(folder && !folders){
            ok=scan(buf,end,suffix,callback,context,depth+1,NULL);
            continue;
        }
        int n=WideCharToMultiByte(CP_UTF8,0,buf,-1,NULL,0,NULL,NULL);
        char *path=n?malloc(n):NULL;
        if(!path){ok=false;break;}
        WideCharToMultiByte(CP_UTF8,0,buf,-1,path,n,NULL,NULL);
        size_t len=strlen(path),ext=strlen(suffix);
        if(folder)ok=folders(path,0,0,context);
        else if(len>=ext && !SDL_strcasecmp(path+len-ext,suffix)){
            uint64_t size=((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow;
            uint64_t stamp=((uint64_t)info.ftLastWriteTime.dwHighDateTime<<32)|info.ftLastWriteTime.dwLowDateTime;
            ok=callback(path,size,stamp,context);
        }
        free(path);
    }while(ok && FindNextFileW(h,&info));
    FindClose(h);
    return ok;
}
bool list_level(const char *dir,const char *suffix,Visit callback,Visit folders,void *context){
    wchar_t *buf=calloc(32768,sizeof(wchar_t));
    if(!buf)return false;
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,dir,-1,buf,32768);
    DWORD flags=n>1 && folders?GetFileAttributesW(buf):0;
    bool ok=n>1 && !(flags&FILE_ATTRIBUTE_REPARSE_POINT) && scan(buf,n-1,suffix,callback,context,0,folders);
    free(buf);
    return ok;
}
bool walk_files(const char *dir,const char *suffix,Visit callback,void *context){
    return list_level(dir,suffix,callback,NULL,context);
}
