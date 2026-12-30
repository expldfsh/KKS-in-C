#pragma once
#include "actor.h"

typedef struct {uint32_t frame;V4 rotation;V3 position;uint8_t timing[4][4];} VmdKey;
typedef struct {int joint,count,capacity;VmdKey *keys;} VmdChannel;
enum { VMD_LEGS=10,VMD_FINGERS=21,VMD_CENTER=51,VMD_CHANNELS=54 };
typedef struct {
    VmdChannel tracks[VMD_CHANNELS],eyelids[5];
    int eye_keys;
    float duration;
    int keys;
    bool travel;
} Vmd;

void vmd_free(Vmd *vmd);
bool vmd_load(Vmd *out,const Actor *a,Bytes file);
float vmd_eye(const Vmd *vmd,float time,bool right);
V3 vmd_offset(const Vmd *vmd,float time);
void vmd_apply(const Vmd *vmd,Actor *a,float time);
