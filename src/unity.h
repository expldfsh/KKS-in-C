#pragma once
#include "bundle.h"

typedef struct Node {
    const char *name;
    int size,depth,flags,common,bias;
    bool array;
    struct Node *end;
} Node;
typedef struct { int id; Node *nodes; } Type;
typedef struct {
    int64_t id;
    size_t offset,size;
    Type *type;
} Object;
typedef struct {
    Source source;
    Bundle pack;
    Type *types;
    Object *objects;
    Bytes *external;
    int version,ntypes,count,refs,entry;
} Unity;
typedef struct {Node *node; Bytes bytes;} Field;
typedef struct {Field element; int n,stride;} Array;

bool unity_read(Unity *u,Bytes bytes);
bool unity_open(Unity *u,const char *path);
void unity_close(Unity *u);
Object *object(Unity *u,int64_t id);
Field fields(Unity *u,Object *o);
Field field(Field f,const char *name);
Array array(Field f);
Field next_field(Array *a);
Field element(Array a,int i);
Bytes string(Field f);
int number(Field f);
int64_t pointer(Field f);
float real(Field f);
Bytes unity_stream(Unity *u,Field stream,size_t size);
Bytes object_name(Unity *u,Object *o);
Object *find_asset(Unity *u,int type,const char *name);
Object *find_variant(Unity *u,int type,const char *name,const char *base);
Object *find_object(Unity *u,int type,const char *name);
