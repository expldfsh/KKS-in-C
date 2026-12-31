#pragma once
#include "prefab.h"

typedef struct {
    V3 pos,normal,blink,blink_normal,brow,brow_normal;
    V4 tangent;
    float uv[2],uv2[2],weights[4],color_red;
    uint32_t joints[4];
} Vertex;
typedef struct {int joint;Mat bind;} Binding;
typedef struct {
    Vertex *vertices;
    uint32_t *indices;
    Binding *bones;
    int nv,ni,nb,submeshes;
    int *ends;
} Mesh;

bool restore_rigid_weight(Vertex *vtx,int bones);
bool repair_residuals(Vertex *vtx);
bool fill_unbound(Mesh *m,int count);
bool normalize_weights(Vertex *vtx,int bones);
void repair_normals(Mesh *m);
typedef enum { MORPH_LIDS,MORPH_BROWS,MORPH_MOUTH } FacialTrack;
bool face_frames(Mesh *m,Field mesh,Field ctrl,int64_t go,int id,float opening,FacialTrack track);
bool mesh_read(Mesh *m,Prefab *p,int node);
void mesh_free(Mesh *m);
bool mesh_part(Mesh *out,const Mesh *m,int first,int end);
V3 deform(const Vertex *vertex,const Mat *palette);
