#pragma once
#include "actor.h"

typedef struct {uint32_t frame;V4 rotation;uint8_t timing[4];} VmdKey;
typedef struct {int joint,count,capacity;VmdKey *keys;} VmdChannel;
enum { VMD_CHANNELS=10 };
typedef struct {
    VmdChannel tracks[VMD_CHANNELS];
    float duration;
    int keys;
} Vmd;

void vmd_free(Vmd *vmd);
bool vmd_load(Vmd *out,const Actor *a,Bytes file);
void vmd_apply(const Vmd *vmd,Actor *a,float time);
