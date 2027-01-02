#pragma once
#include "card.h"
#include "unity.h"

typedef struct {
    int category,id,coordinate;
    bool hide_hair,not_bra,bra_flag,bra_atlas,show_shorts;
    char bra_mask[120],bra_mask_ab[160],inner_mask[120],inner_mask_ab[160];
    char shape_anime[120];
    char body_mask[120],body_mask_ab[160],eye_shadow[120];
    char ab[160],name[120],texture[120],mask[120],tex_ab[160],mask_ab[160],parent[80];
} Part;
typedef struct {int ramp;float shadow_depth,line_depth,line_width;} StudioLight;
StudioLight studio_light(Bytes settings);
typedef struct {
    StudioLight light;
    Part *parts;
    int count,capacity,files;
    int eye_pattern[256];
} Catalog;
bool catalog_load(Catalog *c,const char *root);
void catalog_free(Catalog *c);
const Part *lookup(const Catalog *c,int category,int id);
bool open_resource(Unity *u,const char *root,const char *ab);
int piece_id(Value list,int index);
int clothes_category(int index);
int clothing_layer(int category);
