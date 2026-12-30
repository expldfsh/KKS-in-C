#include "pose.h"
#include <miniz.h>

// Version 1, little endian, IEEE 754. Slots always mean L/R wrist, L/R
// ankle and head, never transient indices into an assembled actor.
typedef struct {
    char magic[8];
    uint32_t clip;
    float time;
    uint32_t blink;
    struct {uint32_t flags;V3 target,pole;} joints[5];
    uint32_t crc;
} StoredPose;
_Static_assert(sizeof(StoredPose)==164,"Unexpected pose layout");

bool pose_save(const char *path,const Actor *a,const Motion *m){
    if(m->external)return false;
    StoredPose p={"KKSCPS1",m->current,m->time,m->blink};
    V3 root=position(a,0);
    for(int i=0;i<5;i++){
        const Grip *g=m->grip+i;
        if(g->locked){
            p.joints[i].flags=1+2*g->proximal;
            p.joints[i].target=i==4?g->target:sub(g->target,root);
            p.joints[i].pole=g->pole;
            if(!(len(p.joints[i].target)<32 && len(g->pole)<2))return false;
        }
    }
    p.crc=(uint32_t)mz_crc32(0,(void*)&p,sizeof(p)-4);
    return save_new(path,".kkpose",(Bytes){(void*)&p,sizeof(p)});
}
bool pose_read(Bytes bytes,const Actor *a,const Clip *clips,Motion *m){
    StoredPose p;
    if(!bytes.p || bytes.n!=sizeof(p))return false;
    memcpy(&p,bytes.p,sizeof(p));
    if(memcmp(p.magic,"KKSCPS1",8) || p.crc!=mz_crc32(0,bytes.p,bytes.n-4) ||
       p.clip>NATIVE_CLIPS || (p.clip<NATIVE_CLIPS && !clips[p.clip].tracks) ||
       !(p.time>=0 && p.time<604800) || p.blink>1)return false;
    Motion next=*m;
    next.external=NULL;next.loop_start=next.loop_end=0;
    next.paused=next.pose=true;next.automatic=false;next.transition=0;
    next.time=p.time;next.current=p.clip;next.blink=p.blink!=0;
    next.gaze=next.look=next.pull=ZERO;next.strand=-1;
    V3 root=position(a,0);
    for(int i=0;i<5;i++){
        Grip *g=next.grip+i;
        unsigned flags=p.joints[i].flags;
        if(flags!=0 && flags!=1 && flags!=3)return false;
        g->held=false;g->locked=(flags&1)!=0;g->proximal=(flags&2)!=0;
        g->mix=g->locked?1.f:0.f;
        if(!g->locked)continue;
        if(g->end<0 || g->mid<0 || g->top<0 ||
           !(len(p.joints[i].target)<32 && len(p.joints[i].pole)<2))return false;
        g->target=i==4?p.joints[i].target:add(p.joints[i].target,root);
        g->pole=p.joints[i].pole;
    }
    *m=next;
    return true;
}
