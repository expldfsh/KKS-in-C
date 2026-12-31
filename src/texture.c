#include "texture.h"

Field material_map(Unity *u,Object *mat,const char *slot) {
    Field props=field(fields(u,mat),"m_SavedProperties");
    Array maps=array(field(props,"m_TexEnvs"));
    while(maps.n) {
        Field pair=next_field(&maps);
        if(eq(string(field(pair,"first")),slot))
            return field(field(pair,"second"),"m_Texture");
    }
    return (Field){0};
}
void premultiply_rgba(uint8_t *dst,const uint8_t *src,size_t count){
    for(size_t i=0;i<count;i++,src+=4,dst+=4){
        for(int k=0;k<3;k++)dst[k]=(uint8_t)((src[k]*src[3]+127)/255);
        dst[3]=src[3];
    }
}
// Keep the two packed normal channels intact. After hardware mip
// generation and interpolation R and B give the mean squared components.
void normal_moments(uint8_t *dst,const uint8_t *src,size_t count){
    for(size_t i=0;i<count;i++,src+=4,dst+=4){
        int x=2*src[3]-255,y=2*src[1]-255;
        dst[0]=(uint8_t)((x*x+127)/255);
        dst[1]=src[1];
        dst[2]=(uint8_t)((y*y+127)/255);
        dst[3]=src[3];
    }
}
void unpack_rgba(uint8_t *dst,const uint8_t *src,int format,size_t count){
    for(size_t i=0;i<count;i++,dst+=4,src+=4){
        if(format==5){ // ARGB32
            dst[0]=src[1];dst[1]=src[2];dst[2]=src[3];dst[3]=src[0];
        }else{ // BGRA32
            dst[0]=src[2];dst[1]=src[1];dst[2]=src[0];dst[3]=src[3];
        }
    }
}
bool texture_read(Image *img,Unity *u,Object *obj) {
    if(!obj || obj->type->id!=28 || img->pixels)return false;
    Field tex=fields(u,obj);
    int w=number(field(tex,"m_Width")),h=number(field(tex,"m_Height")),fmt=number(field(tex,"m_TextureFormat"));
    if(w<1 || h<1 || w>8192 || h>8192)return false;
    size_t size=(size_t)w*h;
    if(fmt==10 || fmt==12 || fmt==25)size=(w+3)/4*((h+3)/4)*(fmt==10?8:16);
    else if(fmt==4 || fmt==5 || fmt==14)size*=4;
    else if(fmt==3)size*=3;
    else if(fmt!=1)return false;
    if(size>64u*1024*1024)return false;
    Field stream=field(tex,"m_StreamData");
    Bytes b={0};
    int stored=number(field(stream,"size"));
    if(stored>0){
        b=unity_stream(u,stream,size);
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
    }else if(fmt==5 || fmt==14){
        unpack_rgba(pixels,b.p,fmt,(size_t)w*h);
        fmt=4;
    }else memcpy(pixels,b.p,size);
    *img=(Image){w,h,fmt,size,pixels};
    return true;
}

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

// Downsample in place, including odd edges. Straight-alpha colours need
// coverage weighting. For mask maps all four channels are independent.
bool fit_rgba(Image *img,size_t bytes,bool mask){
    if(!img->pixels || img->format!=4 || img->w<=0 || img->h<=0 || img->w>8192 || img->h>8192 ||
       img->size!=(size_t)img->w*img->h*4 || bytes<4)return false;
    if(img->size<=bytes)return true;
    while(img->size>bytes){
        int w=(img->w+1)/2,h=(img->h+1)/2;
        for(int y=0;y<h;y++)for(int x=0;x<w;x++){
            unsigned sum[3]={0},alpha=0,n=0,weight=0;
            for(int j=2*y;j<2*y+2 && j<img->h;j++)for(int i=2*x;i<2*x+2 && i<img->w;i++){
                const uint8_t *p=img->pixels+(j*img->w+i)*4;
                unsigned k=mask?1:p[3];
                for(int c=0;c<3;c++)sum[c]+=p[c]*k;
                weight+=k;alpha+=p[3];n++;
            }
            uint8_t *d=img->pixels+(y*w+x)*4;
            for(int c=0;c<3;c++)d[c]=(uint8_t)(weight?(sum[c]+weight/2)/weight:0);
            d[3]=(uint8_t)((alpha+n/2)/n);
        }
        img->w=w;img->h=h;img->size=(size_t)w*h*4;
    }
    uint8_t *small=realloc(img->pixels,img->size);
    if(!small)return false;
    img->pixels=small;return true;
}

bool image_png(Image *img,Bytes png,bool flip){
    int w,h,n;
    if(!png.p || png.n>32u<<20 || png.n<24 || memcmp(png.p,"\211PNG\r\n\032\n",8))return false;
    if(!stbi_info_from_memory(png.p,(int)png.n,&w,&h,&n) || w<=0 || h<=0 || w>4096 || h>4096)return false;
    uint8_t *data=stbi_load_from_memory(png.p,(int)png.n,&w,&h,&n,4);
    if(!data)return false;
    if(flip)for(int y=0;y<h/2;y++){
        uint8_t line[4096*4];
        uint8_t *src=data+y*w*4,*dst=data+(h-y-1)*w*4;
        memcpy(line,src,4*w);memcpy(src,dst,4*w);memcpy(dst,line,4*w);
    }
    *img=(Image){w,h,4,(size_t)w*h*4,data};
    return true;
}
