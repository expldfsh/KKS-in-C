#pragma once
#include "clip.h"

typedef struct {
    int top,mid,end;
    bool held,locked,proximal;
    V3 target,pole;
    float mix;
} Grip;
typedef struct {
    Grip grip[5];
    V3 gaze,look;
    int head,neck;
    bool blink,tracking,physics,paused,pose;
    float time,clock,step,speed;
} Motion;

Motion motion_start(Actor *a);
void motion_update(Actor *a,Motion *m,const Clip *clip,float elapsed);
void motion_release(Motion *m,bool clear_locks);
V3 position(const Actor *a,int index);
int pick_limb(const Actor *a,Motion *m,V3 eye,V3 ray);
void brush(Actor *a,V3 eye,V3 ray,V3 delta);
