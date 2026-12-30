#pragma once
#include "unity.h"
typedef struct {int w,h,format;size_t size;uint8_t *pixels;} Image;
bool image_png(Image *img,Bytes png,bool flip);
bool texture_read(Image *img,Unity *u,Object *obj);
Object *material_map(Unity *u,Object *renderer,const char *slot);
