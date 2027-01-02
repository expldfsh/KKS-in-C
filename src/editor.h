#pragma once
#include "actor.h"

typedef struct {Value images,textures,shaders,copies,colors,floats,renderers,hair,dynamics;bool standalone;} Editor;
ShaderKind shader_kind(Bytes name);
void release_map(Actor *a,Image *map);
bool install_map(Actor *a,Image *dst,Bytes data,bool mask);
BodyFit outfit_fit(Value sliders,Value plugins,const Value *coordinate,int slot,unsigned worn);
void clothes_overlays(Actor *a,Value plugins,int outfit);
void load_details(Actor *a);
void apply_overlays(Actor *a,Value plugins);
Editor editor_read(Value plugins,int outfit);
// Caller retains the returned storage until the last editor lookup.
void *editor_select(Editor *e,int outfit);
void edit_dynamics(Actor *a,const Prefab *p,const int *map,Value edits,int outfit,int accessory);
int material_copies(const Editor *e,Bytes material,int type,int slot,int outfit,Bytes *copies,int capacity);
bool renderer_visible(const Editor *e,Actor *a,const char *name,int type,int slot,bool shadow_only);
bool cloth_shader(Bytes name);
bool editor_material(const Editor *e,Actor *a,Surface *s,Bytes material,int type,int slot,Field cloth);
Value map_index(Value m,int index);
Value embedded(Value value);
