#pragma once
#include "unity.h"
#include "math3.h"

typedef struct {
    Object *transform,*go,*renderer,*mesh;
    Field mesh_ref;
    Unity *mesh_source;
    char name[128];
    TRS rest;
    Mat world;
    int parent,depth;
    uint32_t path_hash;
    bool enabled,active;
} Joint;
typedef struct {
    Unity *u;
    Joint *j;
    int count,capacity;
} Prefab;

int body_armature(const Prefab *p);
bool prefab_read(Prefab *p,Unity *u,const char *name);
void prefab_free(Prefab *p);
int joint_id(Prefab *p,int64_t id);
bool load_raw(Field f,void *data,size_t n);
