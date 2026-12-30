#include "render.h"
#include "menu.h"
#include "clip.h"
#include <SDL3/SDL_main.h>

int main(int argc,char **argv){
    if(argc<5)return 2;
    Render r={0};
    Catalog db={0};
    Card card={0};
    Actor a={0};
    Clip c={0};
    Source src=source_open(argv[2]);
    int result=1;
    if(!SDL_Init(SDL_INIT_VIDEO) || !render_open(&r,NULL))goto done;
    printf("driver: %s samples=%d\n",SDL_GetGPUDeviceDriver(r.gpu),1<<r.samples);
    if(!strcmp(argv[2],"menu")){
        Menu m={.anchor_x=380,.anchor_y=144};
        menu_page(&m,1,0,L"菜单");
        menu_add(&m,1,L"角色库",false,false);
        menu_add(&m,2,L"角色装扮",false,true);
        menu_add(&m,3,L"自动眨眼",true,false);
        menu_add(&m,4,L"English",false,false);
        m.hover=1;
        menu_draw(&m,&r,640,400);
        SDL_Surface *frame=SDL_CreateSurface(640,400,SDL_PIXELFORMAT_RGBA32);
        if(r.overlay && frame && render_frame(&r,NULL,camera_default(),frame->pixels,640,400) &&
           SDL_SaveBMP(frame,argv[4]))result=0;
        SDL_DestroySurface(frame);menu_close(&m,&r);goto done;
    }
    if(!strcmp(argv[2],"overlay")){
        uint8_t tex[]={255,0,0,128},pixels[64*64*4];
        render_overlay(&r,(Image){1,1,4,sizeof(tex),tex},(SDL_FRect){.25f,.25f,.5f,.5f});
        if(render_frame(&r,NULL,camera_default(),pixels,64,64)){
            const uint8_t *mid=pixels+(32*64+32)*4;
            if(mid[0]>pixels[0] && abs(mid[1]*2-pixels[1])<4 && pixels[0]>200 && mid[3]==255)result=0;
        }
        render_overlay(&r,(Image){0},(SDL_FRect){0});
        goto done;
    }
    if(!strcmp(argv[2],"empty") || !strcmp(argv[2],"ready")){
        r.english=atoi(argv[3])!=0;
        welcome(&r,!strcmp(argv[2],"ready"),"",(Bytes){0});
        SDL_Surface *blank=SDL_CreateSurface(740,560,SDL_PIXELFORMAT_RGBA32);
        if(blank && render_frame(&r,NULL,camera_default(),blank->pixels,740,560) && SDL_SaveBMP(blank,argv[4]))result=0;
        SDL_DestroySurface(blank);goto done;
    }
    if(!catalog_load(&db,argv[1]) || card_read(&card,src.bytes)!=CHARACTER ||
       !assemble(&a,argv[1],&db,&card,atoi(argv[3]),NULL) ||
       !render_model(&r,&a))goto done;
    const char *name=argc>5?argv[5]:"ks_f_tachi_00";
    if(!clip_load(&c,&a,argv[1],!strncmp(name,"Stand",5)?"custom/custompose.unity3d":"action/animator/00.unity3d",name))goto done;
    sample(&a,&c,argc>6?(float)atof(argv[6]):0);
    Camera cam=camera_default();
    camera_fit(&cam,&a,640,880);
    if(argc>7)cam.yaw=(float)atof(argv[7]);
    if(argc>8){cam.target=add(column(a.bones[bone(&a,"cf_j_head")].world,3),v(0,.087f,0));cam.distance=.85f;}
    SDL_Surface *s=SDL_CreateSurface(640,880,SDL_PIXELFORMAT_RGBA32);
    if(s && render_frame(&r,&a,cam,s->pixels,640,880)){
        if(!strcmp(argv[4],"maps")){
            // Compare identical poses with and without each class of KCOX
            // data. Keep both renders in memory and report pixel counts only.
            SDL_Surface *plain=SDL_CreateSurface(640,880,SDL_PIXELFORMAT_RGBA32);
            int changed[2]={0};
            SDL_GPUTexture *saved[512]={0};
            for(int pass=0;plain && pass<2;pass++){
                for(int i=0;i<a.ns;i++){
                    Surface *part=a.surfaces+i;
                    if(!part->clothes_map || (part->kind==BODY)!=(pass==0))continue;
                    int slot=4*i+(pass?3:1);
                    saved[i]=r.model.images[slot];r.model.images[slot]=NULL;
                    part->replace=false;
                }
                if(!render_frame(&r,&a,cam,plain->pixels,640,880))break;
                for(int i=0;i<640*880;i++)changed[pass]+=((Uint32*)s->pixels)[i]!=((Uint32*)plain->pixels)[i];
                SDL_Surface *swap=plain;plain=s;s=swap;
                if(pass==1 && (a.body_masks || a.cloth_maps))result=0;
            }
            for(int i=0;i<a.ns;i++)if(saved[i])r.model.images[4*i+(a.surfaces[i].kind==BODY?1:3)]=saved[i];
            printf("KCOX masks=%d cloth=%d bodyPixels=%d clothPixels=%d\n",a.body_masks,a.cloth_maps,changed[0],changed[1]);
            SDL_DestroySurface(plain);
        }else if(SDL_SaveBMP(s,argv[4]))result=0;
    }
    SDL_DestroySurface(s);
done:
    if(result)fprintf(stderr,"GPU check failed: %s %s\n",SDL_GetError(),a.report);
    render_close(&r);SDL_Quit();
    clip_free(&c);actor_free(&a);catalog_free(&db);card_free(&card);source_close(&src);
    return result;
}
