#include "language.h"
#include <SDL3/SDL.h>

// The load worker can finish after a language change. Translate stored
// diagnostics when displayed and preserve numeric IDs and GUIDs verbatim.
static const struct {const char *zh,*en;} messages[]={
    {"图片不含附加数据，请使用原始角色卡 PNG","Choose an original character card PNG"},
    {"此旧版 KK 卡的块版本或结构暂不支持","Unsupported legacy card layout"},
    {"未知类型或版本","Unknown file type or version"},
    {"卡片结构损坏","Damaged card"},
    {"无法读取文件","Cannot read the file"},
    {"请先打开角色卡，再拖入服装卡","Open a character before trying an outfit"},
    {"暂不支持此骨架","Unsupported skeleton"},
    {"服装卡格式不支持","Unsupported outfit format"},
    {"无法读取原版资源列表，请重新选择 KKS 文件夹","Cannot read the asset list. Choose the KKS folder again"},
    {"装扮编号无效","Invalid outfit number"},
    {"卡片的资源引用无法解析","Invalid asset references in the card"},
    {"无法读取 Mod 索引","Cannot read the mod index"},
    {"基础骨架或身体加载失败","Cannot load the base skeleton or body"},
    {"头模加载失败，所有装扮共用此头模","Cannot load the head shared by all outfits"},
    {"这套缺少完整上装","No complete top in this outfit"},
    {"这套的上装资源加载失败","Cannot load the top for this outfit"},
    {"这套的下装资源加载失败","Cannot load the bottom for this outfit"},
    {"这套缺少下装，且未确认完整连体衣","No bottom or confirmed one-piece garment"},
    {"无法创建加载线程","Could not start loader"},
    {"图形资源上传失败，保留原角色","GPU upload failed. Selection unchanged"},
    {"缺少兼容包","Compatible package missing"},
    {"包损坏或不可读","Unreadable package"},
    {"未匹配列表行","Missing catalog row"},
    {"包内无此资源","Missing package asset"},
    {"原版依赖中无对应对象","Object missing from stock bundle"},
    {"压缩格式、大小或数据错误","Invalid size, data or compression"},
    {"资源格式未知或损坏","Unsupported or damaged asset"},
    {"对象或网格不支持","Unsupported object or mesh"},
    {"缺失外部网格","Missing external mesh"},
    {"缺失贴花纹理","Missing decal texture"},
    {"原版资源或网格不可读","Unreadable stock asset or mesh"},
    {"无原版列表行","Missing stock record"},
    {"无可用上装（主层为空，其他层覆盖不足）","Empty primary layer and insufficient coverage"},
    {"无可用上装","No usable top"},
    {"无可用下装","No usable bottom"},
    {"未找到配件挂点","Missing attachment point"},
    {"卡片此槽未设置外层上装","No top assigned to this slot"}
};

const char *localized(bool english,const char *message){
    if(english)for(int i=0;i<SDL_arraysize(messages);i++)
        if(!strcmp(message,messages[i].zh))return messages[i].en;
    return message;
}
void local_details(bool english,const char *text,char *dest,size_t capacity){
    if(!capacity)return;
    dest[0]=0;
    while(*text){
        const char *end=strchr(text,'\n');
        if(!end)end=text+strlen(text);
        char line[896];
        size_t n=SDL_min(sizeof(line)-1,(size_t)(end-text));
        SDL_utf8strlcpy(line,text,n+1);
        char *first=strstr(line,"  ");
        char *last=first?strstr(first+2,"  "):NULL;
        if(last){
            *last=0;first[1]=0;
            SDL_strlcat(dest,line,capacity);
            SDL_strlcat(dest,localized(english,first+2),capacity);
            SDL_strlcat(dest,"  ",capacity);
            SDL_strlcat(dest,last+2,capacity);
        }else SDL_strlcat(dest,localized(english,line),capacity);
        text=end;
        if(*text){SDL_strlcat(dest,"\n",capacity);text++;}
    }
}
