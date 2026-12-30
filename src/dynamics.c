#include "editor.h"

// Dynamics are scoped to the prefab that supplied the component. Matching
// a generic joint name against the whole actor would modify other slots.
static float scalar(Field component,const char *name,float fallback){
    Field f=field(component,name);
    float x=real(f);
    return f.node && x>=0 && x<=1?x:fallback;
}
static float edited_value(Value row,const char *name,float fallback){
    Value x=member(row,name);
    return x.kind==NUMBER && x.number>=0 && x.number<=1?(float)x.number:fallback;
}
static int end_of_chain(const Prefab *p,int root){
    int i=root+1;
    while(i<p->count && p->j[i].depth>p->j[root].depth)i++;
    return i;
}
static void assign_chain(Actor *a,Prefab *p,int *map,int root,Spring param,Array excludes){
    int end=end_of_chain(p,root);
    for(int i=root;i<end;i++){
        Bone *b=a->bones+map[i];
        if(map[i]<a->base || b->parent<0)continue;
        bool skip=false;
        for(int j=0;j<excludes.n && j<128;j++){
            if(pointer(element(excludes,j))==p->j[i].transform->id){skip=true;break;}
        }
        if(skip){i=end_of_chain(p,i)-1;continue;}
        b->spring=param;
        b->spring.root=i==root;
        b->spring.chain=map[root];
        b->dynamic=param.weight>0;
    }
}
// The character loader replaces the placeholder arrays in hair and
// clothes with enabled DynamicBoneCollider components on the body rig.
void read_colliders(Actor *a,Prefab *p,const int *map){
    for(int j=0;j<p->count;j++){
        Array parts=array(field(fields(p->u,p->j[j].go),"m_Component"));
        while(parts.n && a->colliders<MAX_COLLIDERS){
            Object *obj=object(p->u,pointer(next_field(&parts)));
            if(!obj || obj->type->id!=114)continue;
            Field f=fields(p->u,obj);
            if(!field(f,"m_Bound").node || !number(field(f,"m_Enabled")) ||
               !field(f,"m_Direction").node || !field(f,"m_Radius").node)continue;
            Collider shape={.joint=map[j],.radius=real(field(f,"m_Radius")),
                .height=real(field(f,"m_Height")),.axis=number(field(f,"m_Direction")),
                .inside=number(field(f,"m_Bound"))!=0};
            if(!load_raw(field(f,"m_Center"),&shape.center,sizeof(shape.center)) ||
                !(len(shape.center)<3 && shape.radius>=0 && shape.radius<2 &&
                  shape.height>=0 && shape.height<4 && (unsigned)shape.axis<3))continue;
            a->collider[a->colliders++]=shape;
        }
    }
}
void read_dynamics(Actor *a,Prefab *p,int *map,Value edits,int outfit,int accessory){
    int count=0;
    for(int j=0;j<p->count && count<256;j++){
        Array parts=array(field(fields(p->u,p->j[j].go),"m_Component"));
        while(parts.n && count<256){
            Object *obj=object(p->u,pointer(next_field(&parts)));
            if(!obj || obj->type->id!=114)continue;
            Field f=fields(p->u,obj);
            if(!field(f,"m_Damping").node || !field(f,"m_Stiffness").node)continue;
            int root=joint_id(p,pointer(field(f,"m_Root")));
            if(root<0 || map[root]<a->base)continue;
            Spring param={.authored=true,.owner=map[j],.contacts=field(f,"m_Colliders").node!=NULL,.weight=number(field(f,"m_Enabled"))?1.f:0.f,
                .damping=scalar(f,"m_Damping",.2f),.elasticity=scalar(f,"m_Elasticity",.1f),
                .stiffness=scalar(f,"m_Stiffness",.1f),.inertia=scalar(f,"m_Inert",0),
                .radius=scalar(f,"m_Radius",0),.axis=number(field(f,"m_FreezeAxis"))};
            Field rate=field(f,"m_UpdateRate");
            param.rate=rate.node && real(rate)>=0 && real(rate)<=240?real(rate):60;
            float end=real(field(f,"m_EndLength"));
            if(end>0 && end<=10)param.end_length=end;
            V3 offset=ZERO;
            if(load_raw(field(f,"m_EndOffset"),&offset,sizeof(offset)) && len(offset)<2)
                param.end_offset=offset;
            V3 gravity=ZERO;
            if(load_raw(field(f,"m_Gravity"),&gravity,sizeof(gravity)) && len(gravity)<1)
                param.gravity=gravity;
            V3 force=ZERO;
            if(load_raw(field(f,"m_Force"),&force,sizeof(force)) && len(force)<1)
                param.force=force;
            assign_chain(a,p,map,root,param,array(field(f,"m_Exclusions")));
            a->spring_roots++;count++;
        }
    }
    edit_dynamics(a,p,map,edits,outfit,accessory);
}
// Editor records refer to component roots in one accessory. Never
// synthesize a new simulation on an arbitrary same-named transform.
void edit_dynamics(Actor *a,const Prefab *p,const int *map,Value edits,int outfit,int accessory){
    if(accessory<0 || edits.kind!=LIST)return;
    for(int i=0;i<4096 && edits.raw.n;i++){
        Value row=unpack(&edits.raw);
        if(integer(member(row,"Slot"),-1)!=accessory ||
           (outfit>=0 && integer(member(row,"CoordinateIndex"),-1)!=outfit))continue;
        Bytes name=member(row,"BoneName").raw;
        bool matched=false;
        for(int root=0;root<p->count;root++){
            Spring param=a->bones[map[root]].spring;
            if(map[root]<a->base || !param.authored || !param.root ||
               param.chain!=map[root] || !eq(name,p->j[root].name))continue;
            param.damping=edited_value(row,"Damping",param.damping);
            param.elasticity=edited_value(row,"Elasticity",param.elasticity);
            param.stiffness=edited_value(row,"Stiffness",param.stiffness);
            param.inertia=edited_value(row,"Inertia",param.inertia);
            param.weight=edited_value(row,"Weight",param.weight);
            param.radius=edited_value(row,"Radius",param.radius);
            param.axis=integer(member(row,"FreezeAxis"),param.axis);
            int end=end_of_chain(p,root);
            for(int k=root;k<end;k++){
                Bone *b=a->bones+map[k];
                // Preserve the component's exclusions and nested chains.
                if(!b->spring.authored || b->spring.chain!=param.chain)continue;
                b->spring=param;
                b->spring.root=k==root;
                b->dynamic=param.weight>0;
            }
            matched=true;
            a->spring_edits++;
        }
        if(!matched)a->ignored++;
    }
}
