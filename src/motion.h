#pragma once
#include "clip.h"

typedef struct {
    int top,mid,end;
} Limb;
typedef struct {
    uint32_t seed;
    float remaining,duration;
    int stage,hold;
} Blink;
enum { EYES_MOTION,EYES_HALF,EYES_CLOSED,EYES_LEFT,EYES_RIGHT,EYES_COUNT };
typedef struct {
    Limb limbs[4];
    int hips,chest;
    bool blink,physics;
    Blink lids;
    float time,step,transition,previous_time;
    int current,prior,eyes;
} Motion;

Motion motion_start(Actor *a);
void motion_bind(Motion *m,Actor *a);
void reset_dynamics(Actor *a);
void sweep_dynamics(Actor *a,V3 eye,V3 forward,V3 from,V3 to);
void choose_clip(Motion *m,int next);
void play(Actor *a,Motion *m,const Clip clips[NATIVE_CLIPS],float elapsed);
void motion_update(Actor *a,Motion *m,const Clip *clip,float elapsed);
V3 position(const Actor *a,int index);
V3 limit_swing(V3 rest,V3 trial,V3 start,V3 end,float radius);
