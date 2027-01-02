#pragma once
#include "catalog.h"
#include "mesh.h"
#include "texture.h"
#include <SDL3/SDL_atomic.h>

typedef enum { SHADER_BASE, SHADER_HAIR, SHADER_ALPHA, SHADER_IBL_ALPHA, SHADER_OPAQUE, SHADER_OTHER } ShaderKind;
enum { BODY, FACE, HAIR, CLOTH, EYELINE, WHITE, IRIS, BROW, ACCESSORY, NOSE, EYESHADE, MOUTH, FACE_DETAIL, FACE_SKIN };
// Visible accessory IDs are local to one source. Keep the second range
// for outfit props so a necklace and the wearer's hair can both use slot 0.
enum { ACCESSORY_SLOTS=512 };
typedef struct {
    float damping,elasticity,stiffness,inertia,weight,radius;
    int axis,owner,chain;
    int support; // Fitted leg collider index plus one, zero if unbound.
    V3 side;
    float panel_radius,pin_overlap;
    float rate,end_length;
    bool authored,root,contacts;
    V3 force,gravity,end_offset;
} Spring;
typedef struct {V3 at,previous,display,impulse;} PointState;
typedef struct {
    PointState joint,tip;
    V3 tip_local,owner,movement,local_gravity,force;
    V4 rotation;
    float elapsed,scale;
    int steps;
    bool ready,initial;
} Particle;
enum { TARGET_X=1, TARGET_Y=2, TARGET_Z=4, TARGET_ROTATION=8, TARGET_SCALE=16 };
typedef struct {
    char name[128];
    int parent;
    TRS rest,pose,adjust,shape;
    float length;
    int children;
    Particle particle;
    bool modified,shaped;
    unsigned absolute;
    Mat world;
    uint32_t path;
    bool dynamic,weighted;
    Spring spring;
    V3 swing,velocity,anchor;
    bool anchored;
} Bone;
enum {FX_NORMAL,FX_NORMAL2,FX_DETAIL,FX_RAMP,FX_CAP,FX_CAP_MASK,FX_CAP_NORMAL,FX_SHADE1,FX_SHADE2,FX_COUNT};
typedef struct {
    bool uts,single_hosiery;
    uint8_t cull;
    float amount,add,zoom,blur,mask_bias,inverse,normal,base_normal,alpha_bias;
    float rotation,normal_rotation,bump,ortho,shadow_mix,shadow_level;
    V3 rim_color;
    float base_as_first,first_as_second,light_mix;
    V3 light_axis;
    float rim,rim_power,rim_inside,rim_normal,rim_hard,rim_direction,rim_bias;
    int encoding;
    V3 tint;
} MatCap;
typedef struct {
    bool enabled;
    float denier,mask,pattern,pattern2,scale,repeat_x,repeat_y,highlight,exponent,rim,rotation,outline;
    V3 skin,tint,light,edge;
} Stocking;
typedef struct {
    int id;
    V4 ink,uv;
    float angle;
} DyePattern;
typedef struct {
    bool enabled,smooth_set;
    float multiplier,full,maximum,smooth,minimum,bias;
    V4 uv;
    Bytes texture,density;
} Displacement;
// ids.xyz index the controls. ids.w packs three 10-bit edge masks.
// bary.w and coarse hold the domain and corner-interpolated offsets.
typedef struct {uint32_t ids[4];V4 bary;float coarse;} Domain;
typedef struct {
    Domain *points;
    uint32_t *indices;
    int nv,ni;
    V3 *planes;
    int divisions;
    V3 levels;
    float smooth;
    bool fitted;
} Patch;
typedef struct {
    char name[128];
    int kind;
    Mesh mesh;
    V3 colors[3];
    DyePattern prints[3];
    V4 uv,mask_uv,iris;
    ShaderKind shader;
    float cutoff,opacity,gloss,rim,crown,metallic,normal_scale,line_width;
    Image tex,mask,under,over,fx[FX_COUNT],glint[2];
    V4 glint_color[2],glint_offset,gradient;
    MatCap cap;
    Stocking knit;
    Displacement displacement;
    Patch patch;
    V4 fx_uv[FX_COUNT],shadow,shade,shade_color[2];
    V3 specular;
    float specular_power,rim_power,normal_scale2;
    Bytes requested[FX_COUNT];
    int encoding[2];
    float detail_strength,shadow_edge,shadow_extend,emission,parallax,occlusion;
    // The generated clothing shaders have independent trim, reflection
    // and crease selectors. Other shaders reuse the same texture slots.
    bool native_cloth,fabric_shadow;
    float detail_line,spec_alpha,spec_height,spec_clear;
    bool skin_panel,coverage,bra_atlas,item_emission,dual_ramp,studio_alpha;
    bool hosiery,fabric_decal,edited,copy,lens,hidden,clothes_map,replace,hide_hair,hair_layer;
    int accessory,category,render_queue,renderer;
} Surface;

static inline bool face_line(int kind){
    return kind==EYELINE || kind==EYESHADE || kind==BROW || kind==NOSE;
}
static inline int surface_queue(const Surface *s,bool translucent){
    if(s->render_queue>=0)return s->render_queue;
    // Keep the face renderer's own submeshes together ahead of the
    // independent eye renderers. The native eye queues are 2900..2903.
    // A shader change can leave a secondary group without its skin queue.
    if(translucent)switch(s->kind){
        case FACE_DETAIL:return 2899;
        case BROW:return 2900;
        case WHITE:return 2901;
        case EYESHADE:case IRIS:return 2902;
        case EYELINE:return 2903;
    }
    // A fitted inner print shares the skin's depth. Its mesh centroid
    // (often below the waist) cannot order it against a sheer outer top.
    if(translucent && s->kind==CLOTH && s->hosiery && !s->fabric_decal)return 2999;
    return translucent?3000:2000;
}
static inline bool blended(const Surface *s){
    // Native eye passes use SrcAlpha and no depth writes, including
    // texels at full coverage. Their relative order comes from the prefab.
    return s->kind==WHITE || s->kind==IRIS ||
        ((s->kind==EYELINE || s->kind==BROW) && s->tex.pixels && s->shader==SHADER_BASE) ||
        s->lens || s->opacity<1 || s->shader==SHADER_ALPHA || s->shader==SHADER_IBL_ALPHA;
}
enum { MAP_MAIN,MAP_MASK,MAP_UNDER,MAP_OVER,MAP_NORMAL,MAP_NORMAL2,MAP_DETAIL,MAP_RAMP,MAP_CAP,MAP_CAP_MASK,MAP_CAP_NORMAL,
       MAP_SHADE1,MAP_SHADE2,MAP_GLINT_UP,MAP_GLINT_DOWN,MAP_COUNT };
static inline Image *surface_map(Surface *s,int k){
    Image *maps[]={&s->tex,&s->mask,&s->under,&s->over};
    if(k>=MAP_GLINT_UP)return &s->glint[k-MAP_GLINT_UP];
    return k<MAP_NORMAL?maps[k]:&s->fx[k-MAP_NORMAL];
}
enum { LAYER_COUNT=9, ALL_LAYERS=0x17f }; // Skip indoor shoes (7).
typedef struct {unsigned half,off;} Wear;
typedef enum {
    ASSEMBLED, BAD_SLOT, BAD_RESOLVER, BAD_INDEX, BAD_BODY, BAD_HEAD,
    CANCELLED_JOB
} AssemblyFailure;
enum { MAX_COLLIDERS=64 };
typedef struct {V3 center;float radius,height;int joint,axis;bool inside;} Collider;
typedef struct {
    int root,center,pivot[2];
    V3 front,offset[2];
    float distance,separation,threshold,bend,lag,low,high,up,down;
} EyeRig;
typedef struct {
    EyeRig eyes;
    Image grade,ramp;
    StudioLight light;
    Collider collider[MAX_COLLIDERS];
    int colliders;
    Bone *bones;
    Surface *surfaces;
    size_t texture_bytes,texture_limit;
    int nb,base,ns,slots,slot,missing,custom,conflicts,modifiers,ignored,shape_rows,edited,overlays,body_masks,cloth_maps,loose,cross_maps,nv,ni;
    int spring_roots,spring_edits,uv_edits,float_edits,reduced,reused,retries;
    V3 skin;
    bool legacy;
    int blink_meshes,hair_pivots;
    float eyelids[2],rest_lids,brow,rest_brow;
    bool hide_eye_glint,no_blink,independent_brow;
    int blink_frequency;
    float blink_speed;
    V3 eye_look,lid_correction;
    Wear wear;
    unsigned garments,partial,has_half,configured;
    char report[512];
    AssemblyFailure failure;
} Actor;

void read_eye_rig(Actor *a,Unity *u,Prefab *p,Value status);
V3 forward_gaze(const Actor *a);
void update_gaze(Actor *a,float blink);
V4 eye_offset(V4 control,V4 uv,V3 gaze);
float face_open(float maximum,float rate);
enum { PANEL_CAPS=4 }; // Upper and lower thigh, left and right.
void panel_capsules(const Actor *a,V4 out[2*PANEL_CAPS]);
float panel_clearance(const Actor *a,const Mesh *m,int vertex);
void bind_panels(Actor *a);
void read_colliders(Actor *a,Prefab *p,const int *map);
void read_dynamics(Actor *a,Prefab *p,int *map,Value edits,int outfit,int accessory);
void toggle_accessory(Actor *a,int slot);
bool clothing_variant(const char *name);
bool covers_torso(Actor *a,int first);
void fit_crown(Actor *a);
bool covers_hips(Actor *a,int first);
int bone(const Actor *a,const char *name);
bool correct_head(Actor *a,Bytes data);
typedef struct {float value[10];bool active;} BodyFit;
void shape_read(Actor *a,Bytes data,const char *root,Value sliders,bool head,BodyFit fit);
void abmx(Actor *a,Value plugins);
void customize_pose(Actor *a);
void world_pose(Actor *a);
void actor_free(Actor *a);
bool assemble_job(Actor *a,const char *root,const Catalog *db,Card *card,int slot,const Card *trial,
                  Wear wear,SDL_AtomicInt *serial,int expected);
bool assemble(Actor *a,const char *root,const Catalog *db,Card *card,int slot);
