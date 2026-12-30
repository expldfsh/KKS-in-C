#pragma once
#include "actor.h"
typedef struct { float time,a,b,c,d; } Key;
typedef struct { Key *keys; int count,cap; } Curve;
typedef struct { int bone,property; } Track;
typedef struct {
    Track *tracks;
    Curve *curves;
    float *samples,*constant;
    int ntracks,streamed,dense,constants,frames,matched;
    float duration,rate,start,begin;
    bool loop;
} Clip;

enum { STAND_COUNT=40,STUDIO_DEFAULT=STAND_COUNT+2,STUDIO_POSE,NATIVE_CLIPS };
int stand_index(int number);
void load_stands(Clip *clips,const Actor *a,const char *root,SDL_AtomicInt *serial,int expected);
bool clip_load(Clip *c,const Actor *a,const char *root,const char *ab,const char *name);
void clip_free(Clip *c);
void sample(Actor *a,const Clip *c,float time);
