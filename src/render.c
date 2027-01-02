#include "render.h"
#include "skin.dxil.h"
#include "skin.spv.h"
#include "toon.dxil.h"
#include "toon.spv.h"
#include "quad.spv.h"
#include "quad.dxil.h"
#include "composite.spv.h"
#include "composite.dxil.h"
#include "bloom.spv.h"
#include "bloom.dxil.h"
#include "finish.spv.h"
#include "edge.spv.h"
#include "edge.dxil.h"

typedef struct {
#define MATERIAL_VECTOR V4
#include "../shaders/material_fields.inc"
#undef MATERIAL_VECTOR
} MaterialSettings;
_Static_assert(sizeof(V4)==16 && offsetof(MaterialSettings,color)==0,"Material cbuffer layout");
#include "finish.dxil.h"

Camera camera_default(void) {
    return (Camera){.target={0,.88f,0},.distance=4.9f,.fov=23,.pitch=6*PI/180,.light=1,.background=DEFAULT_BACKGROUND};
}
static float camera_aspect(Camera cam,int width,int height){
    return cam.stretch_aspect>0?cam.stretch_aspect:(float)width/SDL_max(1,height);
}
void camera_fit(Camera *c,const Actor *a,int width,int height) {
    float aspect=fmaxf(.2f,camera_aspect(*c,width,height));
    Camera lens=camera_default();
    c->fov=lens.fov;c->yaw=0;c->pitch=lens.pitch;
    float sy=sinf(c->pitch),cy=cosf(c->pitch);
    float slope=tanf(c->fov*PI/360);
    float top=0,bottom=0,reach=0;
    for(int i=0;i<a->ns;i++){
        if(a->surfaces[i].hidden)continue;
        const Mesh *m=&a->surfaces[i].mesh;
        Mat *palette=malloc(m->nb*sizeof(Mat));
        if(!palette)continue;
        for(int b=0;b<m->nb;b++)palette[b]=mm(a->bones[m->bones[b].joint].world,m->bones[b].bind);
        // Fit referenced geometry in perspective, including forward shoes
        // below the origin and accessories extending past the body.
        for(int j=0;j<m->ni;j++){
            V3 p=deform(m->vertices+m->indices[j],palette);
            if(!(len(p)<4))continue;
            float y=p.y*cy-p.z*sy;
            float margin=(p.z*cy+p.y*sy)*slope;
            top=fmaxf(top,y+margin);
            bottom=fminf(bottom,y-margin);
            reach=fmaxf(reach,fabsf(p.x)/aspect+margin);
        }
        free(palette);
    }
    float extent=clampf(top-bottom,.75f,3.f);
    c->target=v(0,(bottom+extent*.5f)/cy,0);
    c->distance=clampf(fmaxf(extent*.55f,reach*1.08f)/slope-c->target.y*sy,.32f,12);
}
Mat view(Camera cam,int w,int h,V3 *eye){
    float y=cam.yaw,p=cam.pitch;
    *eye=add(cam.target,mul(v(sinf(y)*cosf(p),sinf(p),cosf(y)*cosf(p)),cam.distance));
    // Unity's camera faces local +Z. From +Z looking at the character,
    // screen right points along world -X. Keep the rig in its source axes.
    Mat proj=reversed_perspective(cam.fov*PI/180,camera_aspect(cam,w,h),.01f,50);
    proj.m[0]=-proj.m[0];
    return mm(proj,look(*eye,cam.target));
}
V3 camera_plane(Camera cam,float dx,float dy,float depth,int width,int height){
    if(width<=0 || height<=0)return (V3){0};
    // Undo horizontal stretch for both right-drag panning and pointer rays.
    if(cam.stretch_aspect>0)dx*=cam.stretch_aspect*height/width;
    float scale=2*depth*tanf(cam.fov*PI/360)/height;
    V3 eye;
    view(cam,1,1,&eye);
    Mat basis=look(eye,cam.target);
    return mul(v(dx*basis.m[0]+dy*basis.m[1],dx*basis.m[4]+dy*basis.m[5],
                 dx*basis.m[8]+dy*basis.m[9]),-scale);
}
static SDL_GPUShader *shader(Render *r,bool vertex){
    bool spv=SDL_GetGPUShaderFormats(r->gpu)&SDL_GPU_SHADERFORMAT_SPIRV;
    SDL_GPUShaderCreateInfo info={
        .code=vertex?(spv?skin_spv:skin_dxil):(spv?toon_spv:toon_dxil),
        .code_size=vertex?(spv?sizeof(skin_spv):sizeof(skin_dxil)):(spv?sizeof(toon_spv):sizeof(toon_dxil)),
        .format=spv?SDL_GPU_SHADERFORMAT_SPIRV:SDL_GPU_SHADERFORMAT_DXIL,
        .entrypoint="main",.stage=vertex?SDL_GPU_SHADERSTAGE_VERTEX:SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_storage_buffers=vertex?2:0,.num_samplers=vertex?0:MAP_COUNT+1,.num_uniform_buffers=1
    };
    return SDL_CreateGPUShader(r->gpu,&info);
}
enum QuadPass { PANEL_PASS, GLOW_PASS, FINISH_PASS, EDGE_PASS };
static SDL_GPUGraphicsPipeline *quad_pipeline(Render *r,SDL_GPUColorTargetDescription *target,enum QuadPass stage){
    bool spv=SDL_GetGPUShaderFormats(r->gpu)&SDL_GPU_SHADERFORMAT_SPIRV;
    SDL_GPUShaderCreateInfo shader_info={
        .code=spv?quad_spv:quad_dxil,.code_size=spv?sizeof(quad_spv):sizeof(quad_dxil),
        .format=spv?SDL_GPU_SHADERFORMAT_SPIRV:SDL_GPU_SHADERFORMAT_DXIL,
        .stage=SDL_GPU_SHADERSTAGE_VERTEX,.entrypoint="main",.num_uniform_buffers=1
    };
    SDL_GPUShader *vs=SDL_CreateGPUShader(r->gpu,&shader_info);
    shader_info.code=spv?composite_spv:composite_dxil;
    shader_info.code_size=spv?sizeof(composite_spv):sizeof(composite_dxil);
    if(stage==GLOW_PASS){
        shader_info.code=spv?bloom_spv:bloom_dxil;
        shader_info.code_size=spv?sizeof(bloom_spv):sizeof(bloom_dxil);
    }else if(stage==EDGE_PASS){
        shader_info.code=spv?edge_spv:edge_dxil;
        shader_info.code_size=spv?sizeof(edge_spv):sizeof(edge_dxil);
    }else if(stage==FINISH_PASS){
        shader_info.code=spv?finish_spv:finish_dxil;
        shader_info.code_size=spv?sizeof(finish_spv):sizeof(finish_dxil);
    }
    shader_info.num_uniform_buffers=stage!=PANEL_PASS;
    shader_info.num_samplers=stage==FINISH_PASS?4:1;
    shader_info.stage=SDL_GPU_SHADERSTAGE_FRAGMENT;
    SDL_GPUShader *ps=SDL_CreateGPUShader(r->gpu,&shader_info);
    SDL_GPUGraphicsPipelineCreateInfo info={
        .vertex_shader=vs,.fragment_shader=ps,
        .primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP,
        .rasterizer_state={.enable_depth_clip=true},
        .depth_stencil_state={.compare_op=SDL_GPU_COMPAREOP_ALWAYS},
        .target_info={.color_target_descriptions=target,.num_color_targets=1}
    };
    SDL_GPUGraphicsPipeline *p=vs && ps?SDL_CreateGPUGraphicsPipeline(r->gpu,&info):NULL;
    if(vs)SDL_ReleaseGPUShader(r->gpu,vs);
    if(ps)SDL_ReleaseGPUShader(r->gpu,ps);
    return p;
}
// The character camera composites into a half-float surface before the
// display transform. Only the final pass and UI target the swapchain.
#define SCENE_FORMAT SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT
// A domain point refers to the original skinned controls. Keep UV in
// position/normal.w and the brow normal in the three morph padding lanes
// so all storage buffer fields have the same layout in DXIL and SPIR-V.
typedef struct {
    V4 pos,normal,tangent,weights;
    uint32_t joints[4];
    V4 blink,blink_normal,brow,plane;
} Control;
_Static_assert(sizeof(Control)==144 && sizeof(Domain)==36,"GPU control layout");
static Control control(const Vertex *p,int base){
    Control out={
        .pos=v4(p->pos,p->uv[0]),.normal=v4(p->normal,p->uv[1]),.tangent=p->tangent,
        .blink=v4(p->blink,p->brow_normal.x),.blink_normal=v4(p->blink_normal,p->brow_normal.y),
        .brow=v4(p->brow,p->brow_normal.z)
    };
    memcpy(&out.weights,p->weights,sizeof(out.weights));
    for(int i=0;i<4;i++)out.joints[i]=p->joints[i]+base;
    return out;
}
static bool pipeline(Render *r){
    SDL_GPUShader *vs=shader(r,true),*ps=shader(r,false);
    SDL_GPUVertexBufferDescription layout={.pitch=sizeof(Domain)};
    SDL_GPUVertexAttribute attrs[]={
        {0,0,SDL_GPU_VERTEXELEMENTFORMAT_UINT4,offsetof(Domain,ids)},
        {1,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,offsetof(Domain,bary)},
        {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT,offsetof(Domain,coarse)}
    };
    SDL_GPUColorTargetDescription color[]={{.format=SCENE_FORMAT},{.format=SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT}};
    SDL_GPUGraphicsPipelineCreateInfo info={
        .vertex_shader=vs,.fragment_shader=ps,
        .vertex_input_state={&layout,1,attrs,SDL_arraysize(attrs)},
        .primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .multisample_state={.sample_count=r->samples},
        .rasterizer_state={.enable_depth_clip=true,.front_face=SDL_GPU_FRONTFACE_CLOCKWISE},
        .depth_stencil_state={.compare_op=SDL_GPU_COMPAREOP_GREATER_OR_EQUAL,.enable_depth_test=true,.enable_depth_write=true},
        .target_info={.color_target_descriptions=color,.num_color_targets=2,
            .has_depth_stencil_target=true,.depth_stencil_format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT}
    };
    if(vs && ps)r->pipeline=SDL_CreateGPUGraphicsPipeline(r->gpu,&info);
    if(r->pipeline){
        // Some cloth shaders have a front-facing depth pass before
        // the blended draw. Neither radiance nor the guide may be touched.
        color[0].blend_state.enable_color_write_mask=color[1].blend_state.enable_color_write_mask=true;
        r->cloth_depth=SDL_CreateGPUGraphicsPipeline(r->gpu,&info);
        info.depth_stencil_state.enable_depth_write=false;
        color[0].blend_state=color[1].blend_state=(SDL_GPUColorTargetBlendState){
            .enable_blend=true,
            .src_color_blendfactor=SDL_GPU_BLENDFACTOR_SRC_ALPHA,
            .dst_color_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .color_blend_op=SDL_GPU_BLENDOP_ADD,
            .src_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE,
            .dst_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .alpha_blend_op=SDL_GPU_BLENDOP_ADD};
        r->translucent=SDL_CreateGPUGraphicsPipeline(r->gpu,&info);
        // main_item_studio_alpha blends the front surface and writes
        // depth in that same draw, including partially covered texels.
        info.rasterizer_state.cull_mode=SDL_GPU_CULLMODE_BACK;
        info.depth_stencil_state.enable_depth_write=true;
        r->studio_alpha=SDL_CreateGPUGraphicsPipeline(r->gpu,&info);
    }
    if(vs)SDL_ReleaseGPUShader(r->gpu,vs);
    if(ps)SDL_ReleaseGPUShader(r->gpu,ps);
    color[0].format=r->format;
    r->composite=quad_pipeline(r,color,PANEL_PASS);
    color[0].blend_state=(SDL_GPUColorTargetBlendState){0};
    SDL_GPUColorTargetDescription bright={.format=SCENE_FORMAT};
    r->bloom=quad_pipeline(r,&bright,GLOW_PASS);
    r->finish=quad_pipeline(r,color,FINISH_PASS);
    r->edge=quad_pipeline(r,color,EDGE_PASS);
    return r->pipeline && r->cloth_depth && r->translucent && r->studio_alpha && r->composite && r->finish && r->bloom;
}
static SDL_GPUTexture *texture(Render *r,int w,int h,SDL_GPUTextureFormat fmt,SDL_GPUTextureUsageFlags usage){
    SDL_GPUTextureCreateInfo info={.type=SDL_GPU_TEXTURETYPE_2D,.format=fmt,.usage=usage,
        .width=w,.height=h,.layer_count_or_depth=1,.num_levels=1};
    return SDL_CreateGPUTexture(r->gpu,&info);
}
static SDL_GPUTransferBuffer *transfer(Render *r,int size,bool download){
    SDL_GPUTransferBufferCreateInfo info={.size=size,.usage=download?SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD:SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD};
    return SDL_CreateGPUTransferBuffer(r->gpu,&info);
}
typedef enum { TEX_PLAIN,TEX_MOMENTS,TEX_COVERAGE_RGB } UploadLayout;
static SDL_GPUTexture *upload_levels(Render *r,SDL_GPUCopyPass *pass,Image img,int levels,UploadLayout layout){
    SDL_GPUTextureFormat fmt=img.format==10?SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM:
        img.format==12?SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM:img.format==25?SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM:
        SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    // BC images store one row per four texel rows. Align their pitch
    // ourselves so D3D12 need not repack h rows from a ceil(h/4)-row buffer.
    int block=img.format==10?8:img.format==12 || img.format==25?16:0;
    if(!img.pixels || img.w<1 || img.h<1 || img.w>16384 || img.h>16384)return NULL;
    int rows=block?(img.h+3)/4:img.h;
    int tight=block?((img.w+3)/4)*block:img.w*4;
    bool pad=block && !strcmp(SDL_GetGPUDeviceDriver(r->gpu),"direct3d12");
    int pitch=pad?(tight+255)&~255:tight;
    if(img.size!=(size_t)rows*tight)return NULL;
    SDL_GPUTextureCreateInfo info={.type=SDL_GPU_TEXTURETYPE_2D,.format=fmt,
        .usage=SDL_GPU_TEXTUREUSAGE_SAMPLER|(levels>1?SDL_GPU_TEXTUREUSAGE_COLOR_TARGET:0),
        .width=img.w,.height=img.h,.layer_count_or_depth=1,.num_levels=levels};
    SDL_GPUTexture *t=SDL_CreateGPUTexture(r->gpu,&info);
    if(!t)return NULL;
    SDL_GPUTransferBuffer *buf=transfer(r,pitch*rows,false);
    void *dst=buf?SDL_MapGPUTransferBuffer(r->gpu,buf,false):NULL;
    if(dst){
        if(layout==TEX_MOMENTS)normal_moments(dst,img.pixels,img.size/4);
        else if(layout==TEX_COVERAGE_RGB)premultiply_rgba(dst,img.pixels,img.size/4);
        else if(pitch==tight)memcpy(dst,img.pixels,img.size);
        else for(int y=0;y<rows;y++)memcpy((uint8_t*)dst+y*pitch,img.pixels+y*tight,tight);
        SDL_UnmapGPUTransferBuffer(r->gpu,buf);
        SDL_GPUTextureTransferInfo src={.transfer_buffer=buf,.pixels_per_row=pad?pitch/block*4:0};
        SDL_GPUTextureRegion target={.texture=t,.w=img.w,.h=img.h,.d=1};
        SDL_UploadToGPUTexture(pass,&src,&target,false);
    }else{SDL_ReleaseGPUTexture(r->gpu,t);t=NULL;}
    if(buf)SDL_ReleaseGPUTransferBuffer(r->gpu,buf);
    return t;
}
static SDL_GPUTexture *upload_image(Render *r,SDL_GPUCopyPass *pass,Image img){
    return upload_levels(r,pass,img,1,TEX_PLAIN);
}
bool render_open(Render *r,SDL_Window *window){
    *r=(Render){0};
    r->gpu=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_DXIL|SDL_GPU_SHADERFORMAT_SPIRV,false,NULL);
    if(!r->gpu)return false;
    if(window && !SDL_ClaimWindowForGPUDevice(r->gpu,window))return false;
    r->window=window;
    r->format=window?SDL_GetGPUSwapchainTextureFormat(r->gpu,window):SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    if(SDL_GPUTextureSupportsSampleCount(r->gpu,r->format,SDL_GPU_SAMPLECOUNT_4) &&
       SDL_GPUTextureSupportsSampleCount(r->gpu,SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT,SDL_GPU_SAMPLECOUNT_4) &&
       SDL_GPUTextureSupportsSampleCount(r->gpu,SDL_GPU_TEXTUREFORMAT_D32_FLOAT,SDL_GPU_SAMPLECOUNT_4))
        r->samples=SDL_GPU_SAMPLECOUNT_4;
    if(!pipeline(r))return false;
    // Keep the actual screen footprint for alpha cutouts and textile
    // detail. Sharpening the LOD selects underfiltered levels on motion.
    SDL_GPUSamplerCreateInfo si={.min_filter=SDL_GPU_FILTER_LINEAR,.mag_filter=SDL_GPU_FILTER_LINEAR,
        .mipmap_mode=SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,.max_lod=12,
        .enable_anisotropy=true,.max_anisotropy=4};
    r->sampler=SDL_CreateGPUSampler(r->gpu,&si);
    si=(SDL_GPUSamplerCreateInfo){.min_filter=SDL_GPU_FILTER_LINEAR,.mag_filter=SDL_GPU_FILTER_LINEAR,
        .address_mode_u=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,.address_mode_v=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
    r->bilinear=SDL_CreateGPUSampler(r->gpu,&si);
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->gpu);
    if(!cmd)return false;
    SDL_GPUCopyPass *pass=SDL_BeginGPUCopyPass(cmd);
    uint32_t white=0xffffffff;
    r->white=upload_image(r,pass,(Image){1,1,4,4,(uint8_t*)&white});
    SDL_EndGPUCopyPass(pass);
    return SDL_SubmitGPUCommandBuffer(cmd) && r->white && r->sampler && r->bilinear;
}
static void release(Render *r,Model *m) {
    if(m->ramp)SDL_ReleaseGPUTexture(r->gpu,m->ramp);
    if(m->grade)SDL_ReleaseGPUTexture(r->gpu,m->grade);
    if(m->vertices)SDL_ReleaseGPUBuffer(r->gpu,m->vertices);
    if(m->controls)SDL_ReleaseGPUBuffer(r->gpu,m->controls);
    if(m->indices)SDL_ReleaseGPUBuffer(r->gpu,m->indices);
    if(m->palette)SDL_ReleaseGPUBuffer(r->gpu,m->palette);
    if(m->upload)SDL_ReleaseGPUTransferBuffer(r->gpu,m->upload);
    for(int i=0;i<m->unique;i++)SDL_ReleaseGPUTexture(r->gpu,m->owned[i]);
    free(m->images);
}
static void release_targets(Render *r){
    SDL_GPUTexture **slots[]={&r->depth,&r->msaa,&r->scene,&r->guide,&r->guide_ms,&r->half,&r->glow[0],&r->glow[1],&r->graded};
    for(int i=0;i<SDL_arraysize(slots);i++){
        if(*slots[i])SDL_ReleaseGPUTexture(r->gpu,*slots[i]);
        *slots[i]=NULL;
    }
}
void render_close(Render *r){
    if(!r->gpu)return;
    SDL_WaitForGPUIdle(r->gpu);
    release(r,&r->model);
    release_targets(r);
    if(r->bloom)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->bloom);
    if(r->bilinear)SDL_ReleaseGPUSampler(r->gpu,r->bilinear);
    if(r->finish)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->finish);
    if(r->edge)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->edge);
    if(r->overlay)SDL_ReleaseGPUTexture(r->gpu,r->overlay);
    if(r->composite)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->composite);
    if(r->panel)SDL_ReleaseGPUTexture(r->gpu,r->panel);
    if(r->white)SDL_ReleaseGPUTexture(r->gpu,r->white);
    if(r->sampler)SDL_ReleaseGPUSampler(r->gpu,r->sampler);
    if(r->cloth_depth)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->cloth_depth);
    if(r->translucent)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->translucent);
    if(r->studio_alpha)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->studio_alpha);
    if(r->pipeline)SDL_ReleaseGPUGraphicsPipeline(r->gpu,r->pipeline);
    if(r->window)SDL_ReleaseWindowFromGPUDevice(r->gpu,r->window);
    SDL_DestroyGPUDevice(r->gpu);
    *r=(Render){0};
}
static SDL_GPUBuffer *buffer(Render *r,int size,SDL_GPUBufferUsageFlags usage){
    SDL_GPUBufferCreateInfo info={.size=size,.usage=usage};
    return SDL_CreateGPUBuffer(r->gpu,&info);
}
static void copy_buffer(SDL_GPUCopyPass *pass,SDL_GPUTransferBuffer *from,int offset,SDL_GPUBuffer *to,int size,bool cycle){
    SDL_GPUTransferBufferLocation src={.transfer_buffer=from,.offset=offset};
    SDL_GPUBufferRegion dst={.buffer=to,.size=size};
    SDL_UploadToGPUBuffer(pass,&src,&dst,cycle);
}
// Hold on to the previous model until the entire replacement is valid.
// Large outfits can otherwise keep hundreds of MiB of pending transfer
// buffers alive alongside the decoded maps and both models.
static bool flush_model(Render *r,Model *m,SDL_GPUCommandBuffer *cmd,SDL_GPUCopyPass *pass,
                        int first,int end,size_t bytes,bool wait){
    SDL_EndGPUCopyPass(pass);
    for(int i=first;i<end;i++)SDL_GenerateMipmapsForGPUTexture(cmd,m->owned[i]);
    m->peak_staging=SDL_max(m->peak_staging,bytes);
    m->upload_batches++;
    if(!wait)return SDL_SubmitGPUCommandBuffer(cmd);
    SDL_GPUFence *fence=SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if(!fence)return false;
    bool ok=SDL_WaitForGPUFences(r->gpu,true,&fence,1);
    SDL_ReleaseGPUFence(r->gpu,fence);
    return ok;
}
static UploadLayout upload_layout(const Surface *s,int slot){
    if(slot==MAP_NORMAL2 && s->shader==SHADER_IBL_ALPHA && s->fx[FX_NORMAL2].format==4)return TEX_MOMENTS;
    // The hidden RGB of a PNG can be black, white or arbitrary. Weight the
    // pigment before filtering, without touching the shared source image.
    if(s->kind==IRIS && ((slot==MAP_OVER && s->over.format==4) ||
                        (slot==MAP_UNDER && s->under.format==4)))return TEX_COVERAGE_RGB;
    return TEX_PLAIN;
}
static float overlay_mode(const Surface *s,int slot,const SDL_GPUTexture *image){
    if(!image)return 0;
    return upload_layout(s,slot)==TEX_COVERAGE_RGB?2.f:1.f;
}
// Build a separate model while the current one stays drawable. Batch
// uploads may already have been submitted when a later allocation fails.
// Only the success path below releases the active model.
bool render_model(Render *r,Actor *a){
    int nv=0,ni=0,bones=0;
    for(int i=0;i<a->ns;i++){
        const Surface *s=a->surfaces+i;
        bones+=s->mesh.nb;
        nv+=s->patch.nv?s->patch.nv:s->mesh.nv;
        ni+=s->patch.ni?s->patch.ni:s->mesh.ni;
    }
    int vs=nv*sizeof(Domain),cs=a->nv*sizeof(Control),is=ni*4;
    Model m={0};
    m.images=calloc(2*a->ns*MAP_COUNT,sizeof(*m.images));
    if(!m.images)return false;
    m.count=a->ns*MAP_COUNT;
    m.owned=m.images+m.count;
    m.vertices=buffer(r,vs,SDL_GPU_BUFFERUSAGE_VERTEX);
    m.controls=buffer(r,cs,SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
    m.indices=buffer(r,is,SDL_GPU_BUFFERUSAGE_INDEX);
    m.palette=buffer(r,bones*sizeof(Mat),SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
    m.upload=transfer(r,bones*sizeof(Mat),false);
    SDL_GPUTransferBuffer *temp=transfer(r,cs+vs+is,false);
    if(!m.vertices || !m.controls || !m.indices || !m.palette || !m.upload || !temp)goto fail;
    Control *data=SDL_MapGPUTransferBuffer(r->gpu,temp,false);
    if(!data)goto fail;
    // One transfer holds source controls, then domain vertices, then indices.
    // A domain vertex selects a control or a triangle of controls. Keep the
    // source offset (first) separate from the per-mesh bone offset (base).
    Domain *vtx=(Domain*)(data+a->nv);
    uint32_t *idx=(uint32_t*)(vtx+nv);
    int base=0,first=0;
    for(int i=0;i<a->ns;i++){
        const Mesh *s=&a->surfaces[i].mesh;
        const Patch *patch=&a->surfaces[i].patch;
        for(int j=0;j<s->nv;j++){
            data[first+j]=control(s->vertices+j,base);
            if(patch->planes)data[first+j].plane=v4(patch->planes[j],1);
            else if(a->surfaces[i].kind==CLOTH)data[first+j].plane.w=-panel_clearance(a,s,j);
            else if(a->surfaces[i].kind==BODY){
                // Unrefined skin has no smoothing plane. Pack the second
                // UV set and vertex mask here without growing every control.
                const Vertex *p=s->vertices+j;
                data[first+j].plane=(V4){p->uv2[0],p->uv2[1],p->color_red,0};
            }
        }
        if(patch->nv){
            for(int j=0;j<patch->nv;j++){
                vtx[j]=patch->points[j];
                for(int k=0;k<3;k++)vtx[j].ids[k]+=first;
            }
            memcpy(idx,patch->indices,patch->ni*sizeof(*idx));
            vtx+=patch->nv;idx+=patch->ni;
        }else{
            for(int j=0;j<s->nv;j++)vtx[j]=(Domain){.ids={first+j},.bary={1,0,0,0}};
            memcpy(idx,s->indices,s->ni*sizeof(*idx));
            vtx+=s->nv;idx+=s->ni;
        }
        first+=s->nv;base+=s->nb;
    }
    SDL_UnmapGPUTransferBuffer(r->gpu,temp);
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->gpu);
    if(!cmd)goto fail;
    SDL_GPUCopyPass *pass=SDL_BeginGPUCopyPass(cmd);
    copy_buffer(pass,temp,0,m.controls,cs,false);
    copy_buffer(pass,temp,cs,m.vertices,vs,false);
    copy_buffer(pass,temp,cs+vs,m.indices,is,false);
    m.line_width=a->light.line_width;
    m.line_depth=a->light.line_depth;
    m.shadow_depth=a->light.shadow_depth;
    if(a->ramp.pixels)m.ramp=upload_image(r,pass,a->ramp);
    if(a->grade.pixels){
        m.grade=upload_image(r,pass,a->grade);
        if(m.grade)m.grade_size=a->grade.h;
    }
    int mip_count=0,generated=0;
    size_t pending=0;
    bool valid=true;
    for(int i=0;i<m.count && valid;i++){
        Image *img=surface_map(a->surfaces+i/MAP_COUNT,i%MAP_COUNT);
        if(!img->pixels)continue;
        UploadLayout layout=upload_layout(a->surfaces+i/MAP_COUNT,i%MAP_COUNT);
        // Only share an upload when the other binding uses the same layout.
        if(img->ref && img->ref->users>1)for(int j=0;j<i;j++){
            if(surface_map(a->surfaces+j/MAP_COUNT,j%MAP_COUNT)->ref==img->ref &&
               upload_layout(a->surfaces+j/MAP_COUNT,j%MAP_COUNT)==layout){
                m.images[i]=m.images[j];break;
            }
        }
        if(!m.images[i]){
            // Keep UI and block-compressed images single-level. Only build
            // the chain once per RGBA allocation, outside the copy pass.
            int levels=1;
            if(img->format==4)
                for(int side=SDL_min(img->w,img->h);side>=16;side>>=1)levels++;
            // Keep a single image intact even if it exceeds the target.
            if(pending && pending+img->size>(128u<<20)){
                if(!flush_model(r,&m,cmd,pass,generated,mip_count,pending,true))goto fail;
                generated=mip_count;
                pending=0;
                cmd=SDL_AcquireGPUCommandBuffer(r->gpu);
                if(!cmd)goto fail;
                pass=SDL_BeginGPUCopyPass(cmd);
            }
            pending+=img->size;
            m.images[i]=upload_levels(r,pass,*img,levels,layout);
            if(m.images[i]){
                m.owned[m.unique++]=m.images[i];
                if(levels>1){
                    m.owned[m.unique-1]=m.owned[mip_count];
                    m.owned[mip_count++]=m.images[i];
                }
            }
            else valid=false;
        }
    }
    if(!flush_model(r,&m,cmd,pass,generated,mip_count,pending,false) || !valid)goto fail;
    SDL_ReleaseGPUTransferBuffer(r->gpu,temp);
    release(r,&r->model);
    r->model=m;
    return true;
fail:
    if(temp)SDL_ReleaseGPUTransferBuffer(r->gpu,temp);
    release(r,&m);
    return false;
}

static void replace_texture(Render *r,SDL_GPUTexture **slot,Image panel){
    if(*slot)SDL_ReleaseGPUTexture(r->gpu,*slot);
    *slot=NULL;
    if(!panel.pixels)return;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->gpu);
    if(!cmd)return;
    SDL_GPUCopyPass *pass=SDL_BeginGPUCopyPass(cmd);
    *slot=upload_image(r,pass,panel);
    SDL_EndGPUCopyPass(pass);
    SDL_SubmitGPUCommandBuffer(cmd);
}
void render_panel(Render *r,Image panel){
    replace_texture(r,&r->panel,panel);
}
void render_overlay(Render *r,Image image,SDL_FRect rect){
    r->overlay_rect=rect;
    replace_texture(r,&r->overlay,image);
}
static void composite(Render *r,SDL_GPUCommandBuffer *cmd,SDL_GPUTexture *target){
    SDL_GPUColorTargetInfo color={.texture=target,.load_op=SDL_GPU_LOADOP_LOAD,.store_op=SDL_GPU_STOREOP_STORE};
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&color,1,NULL);
    SDL_BindGPUGraphicsPipeline(pass,r->composite);
    SDL_GPUTextureSamplerBinding map={r->overlay,r->sampler};
    SDL_BindGPUFragmentSamplers(pass,0,&map,1);
    SDL_FRect b=r->overlay_rect;
    float rect[]={b.x*2-1,1-b.y*2,b.w*2,-b.h*2};
    SDL_PushGPUVertexUniformData(cmd,0,rect,sizeof(rect));
    SDL_DrawGPUPrimitives(pass,4,1,0,0);
    SDL_EndGPURenderPass(pass);
}
// Each mesh indexes its own bind matrices. Concatenate in upload order,
// including hidden surfaces, so a visibility toggle never shifts a joint.
// With column vectors, the inverse bind acts before the animated world pose.
static bool palette(Render *r,SDL_GPUCommandBuffer *cmd,const Actor *a){
    Model *m=&r->model;
    Mat *dest=SDL_MapGPUTransferBuffer(r->gpu,m->upload,true);
    if(!dest)return false;
    int n=0;
    for(int i=0;i<a->ns;i++){
        Mesh mesh=a->surfaces[i].mesh;
        for(int j=0;j<mesh.nb;j++){
            Binding b=mesh.bones[j];
            dest[n++]=mm(a->bones[b.joint].world,b.bind);
        }
    }
    SDL_UnmapGPUTransferBuffer(r->gpu,m->upload);
    SDL_GPUCopyPass *copy=SDL_BeginGPUCopyPass(cmd);
    copy_buffer(copy,m->upload,0,m->palette,n*sizeof(Mat),true);
    SDL_EndGPUCopyPass(copy);
    return true;
}
// Sample the animated geometry rather than sorting by a renderer root,
// which is often identical for every article of clothing.
static float draw_depth(const Actor *a,const Mesh *mesh,V3 forward){
    float depth=0;
    int samples=SDL_min(24,mesh->ni);
    for(int i=0;i<samples;i++){
        const Vertex *v=mesh->vertices+mesh->indices[(size_t)i*mesh->ni/samples];
        for(int j=0;j<4;j++)if(v->weights[j]>0){
            Binding b=mesh->bones[v->joints[j]];
            V3 p=point(a->bones[b.joint].world,point(b.bind,v->pos));
            depth+=dot(forward,p)*v->weights[j];
        }
    }
    return depth/SDL_max(1,samples);
}
static bool split_alpha(const Surface *s){
    return !s->studio_alpha && !s->cap.uts && !s->copy && !s->fabric_decal && !s->lens && !face_line(s->kind) && s->opacity==1 &&
        s->shader==SHADER_ALPHA;
}
static void draw(Render *r,SDL_GPUCommandBuffer *cmd,SDL_GPURenderPass *pass,const Actor *a,Camera cam,bool translucent){
    Model *m=&r->model;
    V3 eye;
    struct {Mat vp;V4 options,face,patch_eye,tess,legs[2*PANEL_CAPS];} scene={view(cam,r->w,r->h,&eye)};
    panel_capsules(a,scene.legs);
    scene.patch_eye=v4(eye,0);
    for(int i=0;i<a->ns;i++)if(!a->surfaces[i].hidden)
        scene.options.y=fmaxf(scene.options.y,a->surfaces[i].crown);
    SDL_GPUGraphicsPipeline *active=translucent?r->translucent:r->pipeline;
    SDL_BindGPUGraphicsPipeline(pass,active);
    SDL_GPUBufferBinding vertices={m->vertices},indices={m->indices};
    SDL_BindGPUVertexBuffers(pass,0,&vertices,1);
    SDL_BindGPUIndexBuffer(pass,&indices,SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_GPUBuffer *storage[]={m->palette,m->controls};
    SDL_BindGPUVertexStorageBuffers(pass,0,storage,SDL_arraysize(storage));
    typedef struct {int surface,vi,ii,queue;float depth;} Draw;
    Draw order[512];
    int count=0,vi=0,ii=0;
    const float *lids=a->eyelids;
    V3 forward=unit(sub(cam.target,eye));
    for(int i=0;i<a->ns && i<SDL_arraysize(order);i++){
        const Surface *s=a->surfaces+i;
        if(!s->hidden && (blended(s)==translucent || split_alpha(s))){
            float z=translucent?draw_depth(a,&s->mesh,forward):0;
            // A material copy can be deliberately queued before its parent.
            // Sort within the depth-writing and blended passes separately.
            int queue=surface_queue(s,translucent);
            int j=count++;
            while(j && (queue<order[j-1].queue ||
                        (queue==order[j-1].queue && z>order[j-1].depth))){
                order[j]=order[j-1];j--;
            }
            order[j]=(Draw){i,vi,ii,queue,z};
        }
        vi+=s->patch.nv?s->patch.nv:s->mesh.nv;
        ii+=s->patch.ni?s->patch.ni:s->mesh.ni;
    }
    for(int j=0;j<count;j++){
        int i=order[j].surface;
        const Surface *s=a->surfaces+i;
        SDL_GPUTexture **images=m->images+MAP_COUNT*i;
        SDL_GPUGraphicsPipeline *next=!translucent?r->pipeline:
            s->studio_alpha && s->shader==SHADER_ALPHA?r->studio_alpha:r->translucent;
        // KKUTSalpha's first pass writes the front surface with ColorMask
        // zero, independently of the alpha limit of the following pass.
        bool prepass=translucent && (s->shader==SHADER_IBL_ALPHA || s->cap.uts);
        SDL_GPUGraphicsPipeline *first=prepass?r->cloth_depth:next;
        if(active!=first)SDL_BindGPUGraphicsPipeline(pass,first);
        active=next;
        SDL_GPUTextureSamplerBinding maps[MAP_COUNT+1];
        for(int j=0;j<MAP_COUNT;j++)maps[j]=(SDL_GPUTextureSamplerBinding){images[j]?images[j]:r->white,r->sampler};
        maps[MAP_COUNT]=(SDL_GPUTextureSamplerBinding){m->ramp?m->ramp:r->white,r->bilinear};
        SDL_BindGPUFragmentSamplers(pass,0,maps,SDL_arraysize(maps));
        scene.patch_eye.w=0;
        scene.options.x=(float)s->kind;
        unsigned outer=a->garments & ~a->partial;
        scene.options.z=s->kind==BODY?(float)((outer&1)!=0):a->blink_meshes?lids[0]:0;
        scene.options.w=s->kind==BODY?(float)((outer&2)!=0):a->blink_meshes?lids[1]:0;
        scene.face.x=a->brow;
        scene.face.y=s->patch.nv!=0;
        scene.face.z=s->patch.smooth;
        scene.face.w=s->patch.fitted;
        scene.tess=v4(s->patch.levels,s->patch.levels.z>0?s->patch.divisions:0);
        int indices_count=s->patch.ni?s->patch.ni:s->mesh.ni;
        SDL_PushGPUVertexUniformData(cmd,0,&scene,sizeof(scene));
        V3 gaze=a->eye_look;
        if(s->kind==IRIS && strstr(s->name,"_R"))gaze.x=gaze.z;
        const MatCap *cap=&s->cap;
        // The alternative light direction belongs to the renderer's
        // transform. Bending the leg must not pivot it with a skin joint.
        V4 local_light={0};
        if(cap->uts && cap->light_mix>0 && (unsigned)s->renderer<(unsigned)a->nb){
            V3 axis=dir(a->bones[s->renderer].world,cap->light_axis);
            if(len(axis)>1e-7f)local_light=v4(unit(axis),cap->light_mix);
        }
        const Stocking *k=&s->knit;
        bool dyed=s->native_cloth && !s->edited && !s->replace;
        MaterialSettings settings={
            // Use body shading on exposed panels without inheriting the
            // full body's coverage mask, depth bias or UV1 detail channels.
            .color=v4(s->colors[0],(float)(s->skin_panel?BODY:s->kind)),
            .secondary=v4(s->colors[1],images[0]!=NULL),
            .trim=v4(s->colors[2],images[1] && !s->skin_panel?(s->kind==BODY && (a->partial&1)?2.f:1.f):0),
            .camera=v4(eye,cam.light),
            .layers={overlay_mode(s,MAP_UNDER,images[MAP_UNDER]),
                     s->replace?-1.f:overlay_mode(s,MAP_OVER,images[MAP_OVER]),(float)s->lens,0},
            .texST=s->uv,
            .maskST=s->mask_uv,
            .properties={s->cutoff,s->opacity,s->gloss,s->rim},
            .style={(float)s->shader,s->metallic,s->normal_scale,(float)s->edited},
            .channels={images[MAP_NORMAL]?(float)s->encoding[0]:0,
                images[MAP_NORMAL2]?(upload_layout(s,MAP_NORMAL2)==TEX_MOMENTS?4.f:(float)s->encoding[1]):0,
                images[MAP_DETAIL]?(s->shader==SHADER_IBL_ALPHA?1:s->detail_strength):0,images[MAP_RAMP]?1.f+s->shadow_edge:0},
            .normalST=s->fx_uv[0],
            .normal2ST=s->fx_uv[1],
            .detailST=s->fx_uv[2],
            .rampST=s->fx_uv[3],
            .shadowTint=s->fabric_shadow?(V4){0}:s->shadow,
            .clothShadow=s->fabric_shadow?s->shadow:(V4){0},
            .irisControl=s->kind==IRIS?eye_offset(s->iris,s->uv,gaze):s->iris,
            .skinAndView=v4(a->skin,(float)cam.channel),
            .specular=v4(s->specular,s->specular_power),
            .steps=s->shade,
            .shade1=s->shade_color[0],
            .shade2=s->shade_color[1],
            .finish={s->rim_power,s->normal_scale2,split_alpha(s)?(translucent?-1.f:1.f):0,s->emission},
            .gradient=s->gradient,
            .glintOffset=s->glint_offset,
            .upperTint=v4(xyz(s->glint_color[0]),images[MAP_GLINT_UP]?s->glint_color[0].w:0),
            .lowerTint=v4(xyz(s->glint_color[1]),images[MAP_GLINT_DOWN]?s->glint_color[1].w:0),
            .depthOrigin={cam.distance,(float)s->hair_layer,s->parallax,s->occlusion},
            .cap={images[MAP_CAP]?cap->amount:0,cap->add,cap->zoom,cap->blur},
            .capMasking={k->enabled?(images[MAP_CAP_MASK]?1.f:.5f):cap->mask_bias,cap->inverse,cap->normal,cap->uts?cap->base_normal:1},
            .capTint=v4(cap->tint,cap->alpha_bias),
            .viewAxis=v4(forward,(float)cap->encoding),
            .capST=s->fx_uv[FX_CAP],
            .capMaskST=s->fx_uv[FX_CAP_MASK],
            .capNormalST=s->fx_uv[FX_CAP_NORMAL],
            .knitSkin=v4(k->skin,k->enabled?1-k->denier:0),
            .knitTint=v4(k->tint,k->mask),
            .knitLight=v4(k->light,k->highlight),
            .knitRim=v4(k->edge,k->rim),
            .knitScale={k->scale,k->repeat_x,k->repeat_y,k->exponent},
            // Missing yarn patterns default to gray and white. The mask
            // also defaults to gray. All GPU fallback maps are white.
            // z distinguishes single-layer shading (-1), ordinary
            // surfaces (0) and the separate woven overlay (+1).
            .knitPattern={images[MAP_DETAIL]?k->pattern:k->pattern*.5f,k->pattern2,
                k->enabled?1.f:s->cap.single_hosiery?-1.f:0,k->rotation},
            .layerFlags={(float)(s->coverage && images[MAP_UNDER]),(float)s->bra_atlas,(float)(a->partial&1),s->item_emission?(images[MAP_DETAIL]?2.f:1.f):0},
            .rampControl={s->dual_ramp?(images[MAP_DETAIL]?2.f:1.f):0,s->shadow_extend,a->light.shadow_depth,
                (float)(s->dual_ramp && images[MAP_CAP_MASK]!=NULL)},
            .clothControl={s->native_cloth?1.f-.8f*clampf(m->line_width,0,1):0,
                s->detail_line,s->spec_alpha,s->spec_height},
            .clothLight={s->spec_clear,(float)dyed,(float)(dyed && s->hosiery && s->shader==SHADER_ALPHA),
                (float)(s->native_cloth && s->fx[FX_NORMAL].format!=4)},
            .capProjection={cap->rotation,cap->normal_rotation,cap->bump,cap->ortho},
            .capShadow={cap->shadow_mix,cap->shadow_level,(float)cap->uts,(float)cap->cull},
            .utsLight=local_light,
            .utsRim=v4(cap->rim_color,cap->rim),
            .utsEdge={cap->rim_power,cap->rim_inside,cap->rim_normal,cap->rim_hard},
            .utsDirection={cap->rim_direction,cap->rim_bias,cap->base_as_first,cap->first_as_second},
            .firstST=s->fx_uv[FX_SHADE1],
            .secondST=s->fx_uv[FX_SHADE2],
            .printAngle={s->prints[0].angle,s->prints[1].angle,s->prints[2].angle,0},
        };
        for(int k=0;k<3;k++){
            settings.printInk[k]=s->prints[k].ink;
            settings.printST[k]=s->prints[k].uv;
        }
        if(prepass){
            // Depth only. Skip every texture lookup and lighting operation.
            SDL_PushGPUFragmentUniformData(cmd,0,&(V4){0,0,0,-1},sizeof(V4));
            SDL_DrawGPUIndexedPrimitives(pass,indices_count,1,order[j].ii,order[j].vi,0);
            SDL_BindGPUGraphicsPipeline(pass,next);
            SDL_BindGPUFragmentSamplers(pass,0,maps,SDL_arraysize(maps));
        }
        SDL_PushGPUFragmentUniformData(cmd,0,&settings,sizeof(settings));
        SDL_DrawGPUIndexedPrimitives(pass,indices_count,1,order[j].ii,order[j].vi,0);
        // Skin, hair and solid clothes use a back-face outline. Eyes,
        // decals and blended fabric do not have that extra forward pass.
        if(cam.channel==BEAUTY && !translucent && !blended(s) && m->line_width>0 && s->line_width>0 &&
           (s->kind==BODY || s->kind==FACE || s->kind==FACE_SKIN || s->kind==HAIR ||
            s->kind==CLOTH || s->kind==ACCESSORY)){
            scene.patch_eye.w=m->line_width*s->line_width;
            settings.layers.w=2-m->line_depth;
            SDL_PushGPUVertexUniformData(cmd,0,&scene,sizeof(scene));
            SDL_PushGPUFragmentUniformData(cmd,0,&settings,sizeof(settings));
            SDL_DrawGPUIndexedPrimitives(pass,indices_count,1,order[j].ii,order[j].vi,0);
        }
    }
}
static bool scene_targets(Render *r){
    if(r->depth)return true;
    SDL_GPUTextureCreateInfo info={.type=SDL_GPU_TEXTURETYPE_2D,
        .format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT,.usage=SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,
        .width=r->w,.height=r->h,.layer_count_or_depth=1,.num_levels=1,.sample_count=r->samples};
    r->depth=SDL_CreateGPUTexture(r->gpu,&info);
    SDL_GPUTextureUsageFlags usage=SDL_GPU_TEXTUREUSAGE_SAMPLER|SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    r->scene=texture(r,r->w,r->h,SCENE_FORMAT,usage);
    if(r->edge)r->graded=texture(r,r->w,r->h,r->format,usage);
    SDL_GPUTextureCreateInfo guide=info;
    guide.format=SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;guide.usage=usage;
    guide.sample_count=SDL_GPU_SAMPLECOUNT_1;
    r->guide=SDL_CreateGPUTexture(r->gpu,&guide);
    if(r->samples){
        info.usage=SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;info.format=SCENE_FORMAT;
        r->msaa=SDL_CreateGPUTexture(r->gpu,&info);
        info.format=SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        r->guide_ms=SDL_CreateGPUTexture(r->gpu,&info);
    }
    if(r->depth && r->scene && r->guide && (!r->samples || (r->msaa && r->guide_ms)))return true;
    release_targets(r);
    return false;
}
// Resolve shader cutouts and the post-lighting contours as well as mesh
// edges. Keep the same 5 MP limit across all supersampling levels.
// Cache a native-resolution fallback until the next resize.
static bool prepare_scene(Render *r,int width,int height,bool beauty){
    int w=width,h=height;
    if(beauty && r->edge && width<=8192 && height<=8192){
        // 2x for compact windows, 3/2 at 1080p and 6/5 at 1440p.
        static const int scale[]={20,15,12};
        for(int i=0;i<SDL_arraysize(scale);i++){
            int x=width*scale[i]/10,y=height*scale[i]/10;
            if(x<=8192 && y<=8192 && x*y<=2304*2304){w=x;h=y;break;}
        }
    }
    bool larger=w!=width || h!=height;
    if(r->depth && r->requested_w==w && r->requested_h==h &&
       ((r->w==w && r->h==h) || (larger && r->w==width && r->h==height)))return true;
    release_targets(r);
    r->requested_w=r->w=w;
    r->requested_h=r->h=h;
    if(!larger)return scene_targets(r);
    if(scene_targets(r) && r->graded)return true;
    release_targets(r);
    r->w=width;r->h=height;
    return scene_targets(r);
}
static SDL_GPUColorTargetInfo scene_target(SDL_GPUTexture *out,SDL_GPUTexture *msaa){
    return (SDL_GPUColorTargetInfo){.texture=msaa?msaa:out,.load_op=SDL_GPU_LOADOP_CLEAR,
        .store_op=msaa?SDL_GPU_STOREOP_RESOLVE:SDL_GPU_STOREOP_STORE,.resolve_texture=msaa?out:NULL,
        .cycle=true,.cycle_resolve_texture=msaa!=NULL};
}
static void glow_pass(Render *r,SDL_GPUCommandBuffer *cmd,SDL_GPUTexture *in,SDL_GPUTexture *out,V4 params){
    SDL_GPUColorTargetInfo color={.texture=out,.load_op=SDL_GPU_LOADOP_DONT_CARE,.store_op=SDL_GPU_STOREOP_STORE};
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&color,1,NULL);
    SDL_BindGPUGraphicsPipeline(pass,r->bloom);
    SDL_GPUTextureSamplerBinding map={in,r->bilinear};
    SDL_BindGPUFragmentSamplers(pass,0,&map,1);
    float rect[]={-1,1,2,-2};
    SDL_PushGPUVertexUniformData(cmd,0,rect,sizeof(rect));
    SDL_PushGPUFragmentUniformData(cmd,0,&params,sizeof(params));
    SDL_DrawGPUPrimitives(pass,4,1,0,0);
    SDL_EndGPURenderPass(pass);
}
static bool bloom_scene(Render *r,SDL_GPUCommandBuffer *cmd){
    if(r->w<4 || r->h<4)return false;
    SDL_GPUTextureUsageFlags usage=SDL_GPU_TEXTUREUSAGE_SAMPLER|SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    if(!r->half)r->half=texture(r,r->w/2,r->h/2,SCENE_FORMAT,usage);
    for(int i=0;i<2;i++)if(!r->glow[i])r->glow[i]=texture(r,r->w/4,r->h/4,SCENE_FORMAT,usage);
    if(!r->half || !r->glow[0] || !r->glow[1])return false;
    glow_pass(r,cmd,r->scene,r->half,(V4){.5f/r->w,.5f/r->h,1,0});
    glow_pass(r,cmd,r->half,r->glow[0],(V4){.5f/(r->w/2),.5f/(r->h/2),1,.6f});
    // Camera offsets are in 1/512 of the image height, including X.
    for(int i=0;i<2;i++){
        float d=.8f*(1+i*.5f)/512;
        glow_pass(r,cmd,r->glow[0],r->glow[1],(V4){0,d});
        glow_pass(r,cmd,r->glow[1],r->glow[0],(V4){d*r->h/r->w,0});
    }
    return true;
}
// Grade the foreground before edge filtering. When filtering is enabled,
// pass transparent black to finish.hlsl and apply the chosen background
// once in edge.hlsl. The menu is composited after both passes.
static void finish_scene(Render *r,SDL_GPUCommandBuffer *cmd,SDL_GPUTexture *target,Camera cam,SDL_FColor bg,int width,int height){
    bool glow=cam.channel==BEAUTY && bloom_scene(r,cmd);
    bool smooth=cam.channel==BEAUTY && r->edge && r->graded;
    SDL_FColor backdrop=bg;
    if(smooth)bg=(SDL_FColor){0};
    SDL_GPUColorTargetInfo color={.texture=smooth?r->graded:target,
        .load_op=SDL_GPU_LOADOP_DONT_CARE,.store_op=SDL_GPU_STOREOP_STORE};
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&color,1,NULL);
    SDL_BindGPUGraphicsPipeline(pass,r->finish);
    SDL_GPUTextureSamplerBinding maps[]={{r->scene,r->sampler},{r->guide,r->sampler},
        {r->model.grade?r->model.grade:r->white,r->bilinear},{glow?r->glow[0]:r->white,r->bilinear}};
    SDL_BindGPUFragmentSamplers(pass,0,maps,SDL_arraysize(maps));
    float rect[]={-1,1,2,-2};
    float params[]={1.f/r->w,1.f/r->h,r->h/(2*tanf(cam.fov*PI/360)),
        cam.channel!=BEAUTY?-1.f:r->model.shadow_depth,bg.r,bg.g,bg.b,bg.a,
        cam.distance,(float)r->model.grade_size,glow?.4f:0,0};
    SDL_PushGPUVertexUniformData(cmd,0,rect,sizeof(rect));
    SDL_PushGPUFragmentUniformData(cmd,0,params,sizeof(params));
    SDL_DrawGPUPrimitives(pass,4,1,0,0);
    SDL_EndGPURenderPass(pass);
    if(!smooth)return;
    color.texture=target;
    pass=SDL_BeginGPURenderPass(cmd,&color,1,NULL);
    SDL_BindGPUGraphicsPipeline(pass,r->edge);
    SDL_GPUTextureSamplerBinding source={r->graded,r->bilinear};
    SDL_BindGPUFragmentSamplers(pass,0,&source,1);
    bool fractional=(r->w!=width || r->h!=height) && (r->w!=2*width || r->h!=2*height);
    float edge[]={1.f/width,1.f/height,fractional?r->w:0,fractional?r->h:0,backdrop.r,backdrop.g,backdrop.b,backdrop.a};
    SDL_PushGPUVertexUniformData(cmd,0,rect,sizeof(rect));
    SDL_PushGPUFragmentUniformData(cmd,0,edge,sizeof(edge));
    SDL_DrawGPUPrimitives(pass,4,1,0,0);
    SDL_EndGPURenderPass(pass);
}
bool render_frame(Render *r,const Actor *a,Camera cam,void *capture,int width,int height){
    SDL_GPUTexture *target=NULL;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->gpu);
    if(!cmd)return false;
    Uint32 w=width,h=height;
    if(capture){
        target=texture(r,w,h,r->format,SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        if(!target){SDL_CancelGPUCommandBuffer(cmd);return false;}
    }else{
        if(!SDL_WaitAndAcquireGPUSwapchainTexture(cmd,r->window,&target,&w,&h)){
            SDL_CancelGPUCommandBuffer(cmd);return false;
        }
        if(!target)return SDL_SubmitGPUCommandBuffer(cmd);
    }
    uint32_t rgb=cam.background;
    SDL_FColor bg=cam.transparent?(SDL_FColor){0}:(SDL_FColor){
        ((rgb>>16)&255)/255.f,((rgb>>8)&255)/255.f,(rgb&255)/255.f,1};
    if(a){
        if(!prepare_scene(r,w,h,cam.channel==BEAUTY) || !palette(r,cmd,a)){
            SDL_SubmitGPUCommandBuffer(cmd);
            if(capture)SDL_ReleaseGPUTexture(r->gpu,target);
            return false;
        }
        SDL_GPUColorTargetInfo colors[]={
            scene_target(r->scene,r->msaa),scene_target(r->guide,r->guide_ms)
        };
        // reversed_perspective maps the far plane to zero. Pair this clear
        // value with the pipeline's GREATER_OR_EQUAL test.
        SDL_GPUDepthStencilTargetInfo z={.texture=r->depth,.load_op=SDL_GPU_LOADOP_CLEAR,
            .store_op=SDL_GPU_STOREOP_DONT_CARE,.clear_depth=0,.cycle=true};
        SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,colors,2,&z);
        draw(r,cmd,pass,a,cam,false);
        for(int i=0;i<a->ns;i++)if(blended(a->surfaces+i)){draw(r,cmd,pass,a,cam,true);break;}
        SDL_EndGPURenderPass(pass);
        finish_scene(r,cmd,target,cam,bg,w,h);
    }else{
        SDL_GPUColorTargetInfo color={.texture=target,.load_op=SDL_GPU_LOADOP_CLEAR,
            .store_op=SDL_GPU_STOREOP_STORE,.clear_color=bg};
        SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cmd,&color,1,NULL));
    }
    if(r->panel && (!a || r->gallery)){
        float scale=panel_scale(r->gallery,w,h);
        int pw=(int)(1120*scale),ph=(int)(820*scale);
        SDL_GPUBlitInfo blit={.source={.texture=r->panel,.w=1120,.h=820},
            .destination={.texture=target,.x=(w-pw)/2,.y=(h-ph)/2,.w=pw,.h=ph},
            .load_op=SDL_GPU_LOADOP_LOAD,.filter=SDL_GPU_FILTER_LINEAR};
        SDL_BlitGPUTexture(cmd,&blit);
    }
    if(r->overlay && !r->gallery && (!capture || !r->window))composite(r,cmd,target);
    if(!capture)return SDL_SubmitGPUCommandBuffer(cmd);
    SDL_GPUTransferBuffer *buf=transfer(r,w*h*4,true);
    if(!buf){SDL_CancelGPUCommandBuffer(cmd);SDL_ReleaseGPUTexture(r->gpu,target);return false;}
    SDL_GPUCopyPass *copy=SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src={.texture=target,.w=w,.h=h,.d=1};
    SDL_GPUTextureTransferInfo dst={.transfer_buffer=buf};
    SDL_DownloadFromGPUTexture(copy,&src,&dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *f=SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    bool ok=f && SDL_WaitForGPUFences(r->gpu,true,&f,1);
    void *bytes=ok?SDL_MapGPUTransferBuffer(r->gpu,buf,false):NULL;
    if(bytes){
        memcpy(capture,bytes,w*h*4);
        SDL_UnmapGPUTransferBuffer(r->gpu,buf);
    }
    if(f)SDL_ReleaseGPUFence(r->gpu,f);
    SDL_ReleaseGPUTransferBuffer(r->gpu,buf);
    SDL_ReleaseGPUTexture(r->gpu,target);
    return bytes!=NULL;
}
