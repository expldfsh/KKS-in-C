#include "prefab.h"
#include <miniz.h>

bool load_raw(Field f,void *data,size_t n) {
    if(!f.bytes.p || f.bytes.n<n)return false;
    memcpy(data,f.bytes.p,n);
    return true;
}
int joint_id(Prefab *p,int64_t id){
    for(int i=0;i<p->count;i++)if(p->j[i].transform->id==id)return i;
    return -1;
}
static bool visit(Prefab *p,Object *t,int parent,int depth) {
    if(!t || t->type->id!=4 || depth>=128 || p->count>=8192 || joint_id(p,t->id)>=0)return false;
    Unity *u=p->u;
    Field tr=fields(u,t);
    Object *go=object(u,pointer(field(tr,"m_GameObject")));
    if(!go || go->type->id!=1)return false;
    if(p->count==p->capacity){
        int cap=p->capacity?2*p->capacity:128;
        Joint *more=realloc(p->j,cap*sizeof(Joint));
        if(!more)return false;
        p->capacity=cap;p->j=more;
    }
    int index=p->count++;
    Joint *j=p->j+index;
    *j=(Joint){.transform=t,.go=go,.parent=parent,.depth=depth};
    Field g=fields(u,go);
    TRS *r=&j->rest;
    if(!copy_text(j->name,sizeof(j->name),string(field(g,"m_Name"))) ||
        !load_raw(field(tr,"m_LocalPosition"),&r->t,12) ||
        !load_raw(field(tr,"m_LocalRotation"),&r->r,16) ||
        !load_raw(field(tr,"m_LocalScale"),&r->s,12) ||
        !(len(r->t)<10000 && len(r->s)<1000 && len(xyz(r->r))<=1.01f && fabsf(r->r.w)<=1.01f))return false;
    if(parent>=0){
        uint32_t hash=p->j[parent].path_hash;
        if(parent>0)hash=(uint32_t)mz_crc32(hash,(const unsigned char*)"/",1);
        j->path_hash=(uint32_t)mz_crc32(hash,(const unsigned char*)j->name,strlen(j->name));
    }
    j->world=mm(parent<0?identity():p->j[parent].world,transform(*r));
    j->active=number(field(g,"m_IsActive"))!=0;
    Array parts=array(field(g,"m_Component"));
    while(parts.n){
        Object *comp=object(u,pointer(next_field(&parts)));
        if(!comp)continue;
        int id=comp->type->id;
        if(id==137 || id==23) {
            j->renderer=comp;
            j->enabled=number(field(fields(u,comp),"m_Enabled"))!=0;
        }
        if(id==137 || id==33){
            j->mesh_ref=field(fields(u,comp),"m_Mesh");
            j->mesh=object(u,pointer(j->mesh_ref));
            j->mesh_source=u;
        }
    }
    Array children=array(field(tr,"m_Children"));
    while(children.n)
        if(!visit(p,object(u,pointer(next_field(&children))),index,depth+1))return false;
    return true;
}
// Some accessory slots carry a complete body armature (e.g. gloves
// and nails). Only its descendants share deformers with the character.
// A matching leaf name on a rigid prop is not enough to opt in.
int body_armature(const Prefab *p){
    for(int i=2;i<p->count;i++){
        if(strcmp(p->j[i].name,"cf_j_hips"))continue;
        int height=p->j[i].parent;
        if(height<1 || strcmp(p->j[height].name,"cf_n_height"))continue;
        int root=p->j[height].parent;
        if(root>=0 && !strcmp(p->j[root].name,"cf_j_root"))return root;
    }
    return -1;
}
bool prefab_read(Prefab *p,Unity *u,const char *name) {
    *p=(Prefab){.u=u};
    Object *go=find_asset(u,1,name);
    if(!go)return false;
    Array components=array(field(fields(u,go),"m_Component"));
    Object *root=object(u,pointer(element(components,0)));
    if(!visit(p,root,-1,0)){
        prefab_free(p);
        return false;
    }
    return true;
}
void prefab_free(Prefab *p){
    free(p->j);
    *p=(Prefab){0};
}
