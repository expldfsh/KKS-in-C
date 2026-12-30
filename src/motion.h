#pragma once
#include "clip.h"
#include "vmd.h"

typedef struct {
    int top,mid,end;
    bool held,locked,proximal;
    V3 target,pole;
    float mix;
} Grip;
typedef struct {
    uint32_t seed;
    float remaining,duration;
    int stage,hold;
} Blink;
enum { EYES_MOTION,EYES_HALF,EYES_CLOSED,EYES_LEFT,EYES_RIGHT,EYES_COUNT };
typedef struct {
    Grip grip[5];
    const Vmd *external;
    V3 gaze,look,pull;
    int strand;
    int head,neck,hips,chest;
    bool blink,tracking,physics,paused,pose;
    Blink lids;
    float time,clock,step,speed;
    float transition,previous_time,idle_interval,loop_start,loop_end;
    int current,prior,eyes;
    bool automatic;
    int style;
    uint32_t seed;
    float cadence,gaze_scale;
} Motion;

Motion motion_start(Actor *a);
enum { IDLE_STYLES=6 };
void idle_style(Motion *m,int style,uint32_t seed);
void reset_dynamics(Actor *a);
void seek_motion(Actor *a,Motion *m,float time);
void choose_clip(Motion *m,int next,bool automatic);
void play(Actor *a,Motion *m,const Clip clips[NATIVE_CLIPS],float elapsed,bool switching);
void motion_update(Actor *a,Motion *m,const Clip *clip,float elapsed);
void motion_release(Motion *m,bool clear_locks);
V3 position(const Actor *a,int index);
int pick_limb(const Actor *a,Motion *m,V3 eye,V3 ray);
V3 limit_swing(V3 rest,V3 trial,V3 start,V3 end,float radius);
int pick_strand(const Actor *a,V3 eye,V3 ray);
void brush(Actor *a,V3 eye,V3 ray,V3 delta);
