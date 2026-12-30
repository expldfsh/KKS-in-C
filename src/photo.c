#include "render.h"
#include <miniz.h>

bool photograph(Render *r,const Actor *a,Camera cam,int w,int h,bool transparent,const char *path){
    if(!a || r->gallery || w<=0 || h<=0 || w>8192 || h>8192 || (size_t)w*h>16777216)return false;
    bool blue=r->format==SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    if(!blue && r->format!=SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM)return false;
    if(transparent)cam.background=3;
    Uint8 *rgba=malloc((size_t)w*h*4);
    if(!rgba || !render_frame(r,a,cam,rgba,w,h)){free(rgba);return false;}
    for(int i=0;i<w*h;i++){
        Uint8 *p=rgba+i*4;
        if(blue){Uint8 tmp=p[0];p[0]=p[2];p[2]=tmp;}
        // MSAA resolved against transparent black yields associated color.
        if(p[3] && p[3]<255)for(int k=0;k<3;k++)p[k]=(Uint8)SDL_min(255,(p[k]*255+p[3]/2)/p[3]);
    }
    size_t n=0;
    void *png=tdefl_write_image_to_png_file_in_memory_ex(rgba,w,h,4,&n,4,0);
    free(rgba);
    bool ok=png && save_new(path,".png",(Bytes){png,n});
    mz_free(png);
    return ok;
}
