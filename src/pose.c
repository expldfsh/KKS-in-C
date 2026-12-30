#include "pose.h"
#include <miniz.h>

// Versions 1 and 2, little endian, IEEE 754. Slots always mean L/R wrist, L/R
// ankle and head, never transient indices into an assembled actor.
typedef struct {
    char magic[8];
    uint32_t clip;
    float time;
    uint32_t eyes; // v1: blink. v2: bit 0 = blink, upper bits = selected eye pose.
    struct {uint32_t flags;V3 target,pole;} joints[5];
    uint32_t crc;
} StoredPose;
_Static_assert(sizeof(StoredPose)==164,"Unexpected pose layout");

bool pose_save(const char *path,const Actor *a,const Motion *m){
    if(m->external || (unsigned)m->eyes>=EYES_COUNT)return false;
    StoredPose p={"KKSCPS1",m->current,m->time,m->blink};
    if(m->eyes!=EYES_MOTION){p.magic[6]='2';p.eyes|=(uint32_t)m->eyes<<1;}
    // KKSCPS1 reserved wire ID 4 for procedural idle.
    if(m->current==NATIVE_CLIPS)p.clip=4;
    else if(m->current>=4)p.clip++;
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
    bool v2=!memcmp(p.magic,"KKSCPS2",8);
    if((!v2 && memcmp(p.magic,"KKSCPS1",8)) || p.crc!=mz_crc32(0,bytes.p,bytes.n-4) ||
       p.clip>NATIVE_CLIPS || !(p.time>=0 && p.time<604800) || p.eyes>=(v2?2*EYES_COUNT:2))return false;
    if(p.clip==4)p.clip=NATIVE_CLIPS;
    else if(p.clip>4)p.clip--;
    const Clip *clip=display_clip(clips,p.clip);
    if(p.clip<NATIVE_CLIPS && (!clip || !clip->tracks))return false;
    Motion next=*m;
    next.external=NULL;next.loop_start=next.loop_end=0;
    next.paused=next.pose=true;next.automatic=false;next.transition=0;
    next.time=p.time;next.current=p.clip;next.blink=(p.eyes&1)!=0;next.eyes=p.eyes>>1;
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

// Restricted preview of Studio v101 standing IK targets. Skip the opaque
// name, animation selection and inactive FK records. Never execute data.
StudioType studio_targets(Bytes file,V3 targets[13]){
    size_t mark=read_num(&file,1,false);
    if(!eq(take(&file,mark),"【pose】"))return STUDIO_INVALID;
    if(u32(&file)!=101 || u32(&file)!=1)return STUDIO_UNSUPPORTED;
    size_t n=read_num(&file,1,false);
    if(n>=128)return STUDIO_UNSUPPORTED;
    take(&file,n);take(&file,16);
    Bytes enabled=take(&file,6);
    if(!enabled.p || u32(&file)!=13)return STUDIO_INVALID;
    unsigned seen=0;
    for(int i=0;i<13;i++){
        unsigned id=u32(&file);
        Bytes trs=take(&file,36);
        if(!trs.p || id>=13 || (seen&(1u<<id)))return STUDIO_INVALID;
        seen|=1u<<id;
        memcpy(targets+id,trs.p,sizeof(V3));
        if(!(len(targets[id])<30))return STUDIO_INVALID;
    }
    take(&file,8);
    unsigned count=u32(&file);
    if(!file.p || count>512 || file.n!=count*40+4)return STUDIO_INVALID;
    if(!enabled.p[0])return STUDIO_IK_OFF;
    for(int i=1;i<6;i++)if(enabled.p[i]!=1)return STUDIO_UNSUPPORTED;
    if(targets[0].y<.65f || targets[0].y>1.6f ||
       targets[1].y-targets[7].y<.18f || targets[4].y-targets[10].y<.18f ||
       targets[9].y>targets[7].y-.35f || targets[12].y>targets[10].y-.35f)
        return STUDIO_UNSUPPORTED;
    return STUDIO_STANDING;
}
bool studio_apply(Actor *a,const Clip *clips,Motion *m,const V3 targets[13]){
    Motion next=motion_start(a);
    if(!clips[0].tracks)return false;
    for(int i=0;i<4;i++){
        Grip g=next.grip[i];
        if(g.top<0 || g.mid<0 || g.end<0)return false;
    }
    next.current=0;
    sample(a,clips,0);
    for(int i=0;i<4;i++){
        Grip *g=next.grip+i;
        const V3 *chain=targets+1+3*i;
        V3 root=position(a,g->top),mid=position(a,g->mid),end=position(a,g->end);
        V3 reach=sub(chain[2],chain[0]),bend=sub(chain[1],chain[0]);
        float size=len(bend)+len(sub(chain[2],chain[1]));
        float scale=clampf((len(sub(mid,root))+len(sub(end,mid)))/fmaxf(.001f,size),.65f,1.4f);
        g->pole=unit(perpendicular(bend,unit(reach)));
        g->target=add(root,mul(reach,scale));
        g->locked=true;g->mix=1;
    }
    next.tracking=false;next.paused=next.pose=true;
    next.blink=m->blink;next.physics=m->physics;next.automatic=false;
    *m=next;
    return true;
}
