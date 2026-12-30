#pragma once
#include "actor.h"
#include "gallery.h"
#include <SDL3/SDL.h>

typedef struct {
    V3 target;
    float yaw,pitch,distance,fov,light;
    int background;
    enum { BEAUTY, ALBEDO, NORMALS, COLOR_MASK } channel;
    bool outline;
} Camera;
typedef struct {
    SDL_GPUBuffer *vertices,*indices,*palette;
    SDL_GPUTransferBuffer *upload;
    SDL_GPUTexture **images,**owned;
    int count,unique,upload_batches;
    size_t peak_staging;
} Model;
typedef struct {
    SDL_GPUDevice *gpu;
    SDL_Window *window;
    SDL_GPUTextureFormat format;
    SDL_GPUGraphicsPipeline *pipeline,*translucent,*composite,*finish;
    SDL_GPUSampler *sampler;
    SDL_GPUTexture *depth,*white,*panel,*msaa,*scene,*guide,*guide_ms;
    SDL_GPUSampleCount samples;
    int w,h;
    Model model;
    bool gallery,timeline,english;
    float progress,mark_in,mark_out;
    SDL_GPUTexture *swatches,*overlay;
    SDL_FRect overlay_rect;
} Render;

void render_overlay(Render *r,Image image,SDL_FRect rect);
void render_panel(Render *r,Image panel);
void gallery_show(Render *r,const Gallery *g);
float panel_scale(bool gallery,int w,int h);
enum { START_NONE,START_CARD,START_LIBRARY,START_MENU,START_FOLDER,START_LANGUAGE };
int welcome_hit(bool ready,bool preview,int x,int y);
void welcome(Render *r,bool ready,const char *text,Bytes preview);
Camera camera_default(void);
void camera_fit(Camera *c,const Actor *a,int width,int height);
V3 camera_plane(Camera cam,float dx,float dy,float depth,float height);
Mat view(Camera cam,int w,int h,V3 *eye);
bool render_open(Render *r,SDL_Window *window);
void render_close(Render *r);
bool render_model(Render *r,Actor *a);
bool render_frame(Render *r,const Actor *a,Camera cam,void *capture,int width,int height);
bool photograph(Render *r,const Actor *a,Camera cam,int w,int h,bool transparent,const char *path);
