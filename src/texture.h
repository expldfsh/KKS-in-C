#pragma once
#include "unity.h"
typedef struct {
    uintptr_t key;
    size_t bytes;
    int w,h,users;
    bool mask;
} ImageRef;
typedef struct {int w,h,format;size_t size;uint8_t *pixels;ImageRef *ref;} Image;
bool fit_rgba(Image *img,size_t bytes,bool mask);
bool image_png(Image *img,Bytes png,bool flip);
void premultiply_rgba(uint8_t *dst,const uint8_t *src,size_t count);
void normal_moments(uint8_t *dst,const uint8_t *src,size_t count);
void unpack_rgba(uint8_t *dst,const uint8_t *src,int format,size_t count);
bool texture_read(Image *img,Unity *u,Object *obj);
Field material_map(Unity *u,Object *mat,const char *slot);
