#include "actor.h"

static V3 product(V3 a,V3 b){return v(a.x*b.x,a.y*b.y,a.z*b.z);}
void customize_pose(Actor *a) {
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(b->shaped){
            if(b->absolute&TARGET_X)b->pose.t.x=b->shape.t.x;
            if(b->absolute&TARGET_Y)b->pose.t.y=b->shape.t.y;
            if(b->absolute&TARGET_Z)b->pose.t.z=b->shape.t.z;
            if(!b->absolute)b->pose.t=add(b->pose.t,b->shape.t);
            b->pose.r=b->absolute&TARGET_ROTATION?b->shape.r:qmul(b->pose.r,b->shape.r);
            b->pose.s=b->absolute&TARGET_SCALE?b->shape.s:product(b->pose.s,b->shape.s);
        }
        if(!b->modified)continue;
        b->pose.s=product(b->pose.s,b->adjust.s);
        b->pose.t=add(mul(b->pose.t,b->length),b->adjust.t);
        b->pose.r=qmul(b->pose.r,b->adjust.r);
    }
}
static void apply_record(Actor *a,Value rec) {
    char name[128];
    Value list=item(rec,1);
    if(!copy_text(name,sizeof(name),item(rec,0).raw) || list.kind!=LIST)return;
    int target=bone(a,name);
    if(target<0){a->ignored++;return;}
    size_t index=list.count==1?0:a->slot;
    Value value=item(list,index);
    if(value.kind!=LIST || value.count<4){a->ignored++;return;}
    Value length=item(value,1);
    float factor=length.kind==NUMBER?(float)length.number:1;
    V3 scale=vector(item(value,0),ONE);
    V3 offset=vector(item(value,2),ZERO);
    V3 rot=mul(vector(item(value,3),ZERO),PI/180);
    // ABMX multiplies the captured scale component by component. A leaf
    // facial control needs no inverse for descendants, so its authored
    // zero is meaningful. Keep skeletal parents invertible.
    bool valid=scale.x>.001f && scale.y>.001f && scale.z>.001f;
    if(!valid && target>=a->base && !strncmp(name,"cf_J_",5) &&
       scale.x>=0 && scale.y>=0 && scale.z>=0){
        int head=bone(a,"cf_s_head");
        for(int i=target;head>=0 && i>=0;i=a->bones[i].parent)if(i==head){
            valid=true;
            for(int j=target+1;j<a->nb;j++)if(a->bones[j].parent==target){
                scale.x=fmaxf(.002f,scale.x);
                scale.y=fmaxf(.002f,scale.y);
                scale.z=fmaxf(.002f,scale.z);
                break;
            }
            break;
        }
    }
    if(!(valid && len(scale)<9 &&
         factor>=0 && factor<4 && len(offset)<1)){a->ignored++;return;}
    Bone *b=a->bones+target;
    b->modified=true;
    b->adjust=(TRS){offset,angles(rot.x,rot.y,rot.z),scale};
    b->length=factor;
    a->modifiers++;
}
void abmx(Actor *a,Value plugins) {
    Value plugin=member(plugins,"KKABMPlugin.ABMData");
    if(!plugin.kind)return;
    if(integer(item(plugin,0),-1)!=2){a->ignored++;return;}
    Value data=member(item(plugin,1),"boneData");
    if(data.kind!=BIN){a->ignored++;return;}
    Bytes src=data.raw;
    Value outer=unpack(&src);
    uint8_t *buffer=NULL;
    if(outer.kind==EXT && outer.raw.n>5 && *take(&outer.raw,1).p==99){
        int n=integer(unpack(&outer.raw),0);
        if(n>0 && n<=(8<<20) && (buffer=malloc(n))!=NULL && lz4_read(outer.raw,buffer,n)){
            Bytes records={buffer,n};
            outer=unpack(&records);
        }
    }
    if(outer.kind==LIST && outer.count<=8192){
        for(size_t i=0;i<outer.count;i++)apply_record(a,unpack(&outer.raw));
    }else a->ignored++;
    free(buffer);
}
