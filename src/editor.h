#pragma once
#include "actor.h"

typedef struct {Value images,textures,colors,renderers,hair;} Editor;
Editor editor_read(Value plugins,int outfit);
bool editor_apply(const Editor *e,Actor *a,Surface *s,Bytes material,int type,int slot);
Value map_index(Value m,int index);
Value embedded(Value value);
