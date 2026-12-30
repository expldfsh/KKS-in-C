#include "texture.h"

Object *material_map(Unity *u,Object *renderer,const char *slot) {
    Array mats=array(field(fields(u,renderer),"m_Materials"));
    Object *mat=object(u,pointer(element(mats,0)));
    Field props=field(fields(u,mat),"m_SavedProperties");
    Array maps=array(field(props,"m_TexEnvs"));
    while(maps.n) {
        Field pair=next_field(&maps);
        if(eq(string(field(pair,"first")),slot))
            return object(u,pointer(field(field(pair,"second"),"m_Texture")));
    }
    return NULL;
}
bool texture_read(Image *img,Unity *u,Object *obj) {
    if(!obj || obj->type->id!=28 || img->pixels)return false;
    Field tex=fields(u,obj);
    int w=number(field(tex,"m_Width")),h=number(field(tex,"m_Height")),fmt=number(field(tex,"m_TextureFormat"));
    if(w<1 || h<1 || w>8192 || h>8192)return false;
    size_t size=(size_t)w*h;
    if(fmt==10 || fmt==12 || fmt==25)size=(w+3)/4*((h+3)/4)*(fmt==10?8:16);
    else if(fmt==4)size*=4;
    else if(fmt==3)size*=3;
    else if(fmt!=1)return false;
    if(size>64u*1024*1024)return false;
    Field stream=field(tex,"m_StreamData");
    Bytes b={0};
    int stored=number(field(stream,"size"));
    if(stored>0){
        Field off=field(stream,"offset");
        size_t offset=off.bytes.n==8?u64(&off.bytes):u32(&off.bytes);
        Bytes path=string(field(stream,"path"));
        if(size>(size_t)stored || !path.p)return false;
        for(int i=0;i<u->pack.files;i++){
            Bytes name=u->pack.entries[i].name;
            if(name.n<=path.n && !memcmp(path.p+path.n-name.n,name.p,name.n)){
                b=bundle_get(&u->pack,i,offset,size);
                break;
            }
        }
    }else {
        Array data=array(field(tex,"image data"));
        if(data.n>=size)b=slice(data.element.bytes,0,size);
    }
    if(!b.p)return false;
    bool convert=fmt==3 || fmt==1;
    if(convert && (size_t)w*h>16777216)return false;
    uint8_t *pixels=malloc(convert?(size_t)w*h*4:size);
    if(!pixels)return false;
    if(convert) {
        for(int i=0;i<w*h;i++){
            if(fmt==3)memcpy(pixels+i*4,b.p+i*3,3);else memset(pixels+i*4,255,3);
            pixels[i*4+3]=fmt==1?b.p[i]:255;
        }
        size=(size_t)w*h*4;fmt=4;
    }else memcpy(pixels,b.p,size);
    *img=(Image){w,h,fmt,size,pixels};
    return true;
}
