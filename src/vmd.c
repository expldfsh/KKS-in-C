#include "vmd.h"
#include <windows.h>

void vmd_free(Vmd *vmd){
    for(int i=0;i<VMD_CHANNELS;i++)free(vmd->tracks[i].keys);
    for(int i=0;i<5;i++)free(vmd->eyelids[i].keys);
    *vmd=(Vmd){0};
}
static int compare(const void *a,const void *b){
    const VmdKey *x=a,*y=b;
    return (x->frame>y->frame)-(x->frame<y->frame);
}
static bool append(VmdChannel *t,VmdKey key){
    if(t->count==t->capacity){
        int n=t->capacity?2*t->capacity:32;
        VmdKey *keys=realloc(t->keys,n*sizeof(*keys));
        if(!keys)return false;
        t->capacity=n;t->keys=keys;
    }
    t->keys[t->count++]=key;
    return true;
}
// Blink and wink weights are linear VMD morph tracks. Keep alternate
// wink names on separate curves so their zero keys do not cancel.
static bool read_eyes(Vmd *v,Bytes *file,unsigned *last){
    if(!file->n)return true;
    uint32_t count=u32(file);
    if(!file->p || count>500000 || count>file->n/23)return false;
    static const wchar_t *names[]={L"まばたき",L"ウィンク",L"ウィンク右",L"ウィンク２",L"ウィンク２右",
                                   L"ウィンク1_左",L"ウィンク1_右",L"ウィンク2_左",L"ウィンク2_右"};
    char tags[9][16]={0};
    for(int i=0;i<9;i++)if(!WideCharToMultiByte(932,0,names[i],-1,tags[i],16,NULL,NULL))return false;
    while(count--){
        Bytes record=take(file,23);
        char label[16]={0};
        memcpy(label,take(&record,15).p,15);
        int i=0;
        while(i<9 && strcmp(label,tags[i]))i++;
        if(i==9)continue;
        VmdKey key={.frame=u32(&record)};
        float weight;
        memcpy(&weight,record.p,4);
        if(key.frame>30*60*60 || !isfinite(weight))return false;
        key.position.x=clampf(weight,0,1);
        if(!append(&v->eyelids[i>4?i-4:i],key))return false;
        if(key.frame>*last)*last=key.frame;
        v->eye_keys++;
    }
    for(int i=0;i<5;i++){
        VmdChannel *t=v->eyelids+i;
        if(t->count>1)qsort(t->keys,t->count,sizeof(VmdKey),compare);
    }
    return true;
}
// Retarget rotations in each target joint's rest-parent space.
bool vmd_load(Vmd *out,const Actor *a,Bytes file){
    static const wchar_t *labels[]={L"上半身",L"上半身2",L"首",L"頭",
        L"左腕",L"右腕",L"左ひじ",L"右ひじ",L"左手首",L"右手首",
        L"下半身",L"左足",L"右足",L"左ひざ",L"右ひざ",L"左足首",L"右足首",
        L"左つま先",L"右つま先",L"左肩",L"右肩"};
    static const char *names[]={"cf_j_spine01","cf_j_spine03","cf_j_neck","cf_j_head",
        "cf_j_arm00_L","cf_j_arm00_R","cf_j_forearm01_L","cf_j_forearm01_R","cf_j_hand_L","cf_j_hand_R",
        "cf_j_waist01","cf_j_thigh00_L","cf_j_thigh00_R","cf_j_leg01_L","cf_j_leg01_R",
        "cf_j_leg03_L","cf_j_leg03_R","cf_j_toes_L","cf_j_toes_R","cf_j_shoulder_L","cf_j_shoulder_R"};
    static const wchar_t *root_labels[]={L"センター",L"グルーブ",L"全ての親"};
    static const char *root_names[]={"cf_j_hips","cf_n_height","cf_j_root"};
    static const wchar_t *fingers[]={L"親指",L"人指",L"中指",L"薬指",L"小指"};
    static const char *digits[]={"thumb","index","middle","ring","little"};
    Bytes header=take(&file,30);
    take(&file,20);
    uint32_t count=u32(&file);
    if(!header.p || memcmp(header.p,"Vocaloid Motion Data 0002",25) || !count ||
       count>1000000 || count>file.n/111)return false;
    Vmd next={0};
    Mat local[VMD_CHANNELS];
    char tags[VMD_CHANNELS][16]={0};
    for(int i=0;i<VMD_CHANNELS;i++){
        wchar_t finger[16];
        char node[48];
        if(i>=VMD_CENTER){
            wcscpy(finger,root_labels[i-VMD_CENTER]);strcpy(node,root_names[i-VMD_CENTER]);
        }else if(i>=VMD_FINGERS){
            int n=i-VMD_FINGERS,side=n/15,digit=n%15/3,segment=n%3;
            swprintf(finger,16,L"%lc%ls%lc",side?L'右':L'左',fingers[digit],L'０'+segment+(digit!=0));
            snprintf(node,48,"cf_j_%s%02d_%c",digits[digit],segment+1,side?'R':'L');
        }
        if(!WideCharToMultiByte(932,0,i<VMD_FINGERS?labels[i]:finger,-1,tags[i],16,NULL,NULL))goto bad;
        int joint=bone(a,i<VMD_FINGERS?names[i]:node);
        next.tracks[i].joint=joint;
        if(joint<0)continue;
        Mat parent=identity();
        for(int p=a->bones[joint].parent;p>=0;p=a->bones[p].parent)
            parent=mm(transform(a->bones[p].rest),parent);
        local[i]=inverse(parent);
    }
    unsigned last=0;
    for(uint32_t k=0;k<count;k++){
        Bytes record=take(&file,111);
        char label[16]={0};
        memcpy(label,take(&record,15).p,15);
        int i=0;
        while(i<VMD_CHANNELS && strcmp(label,tags[i]))i++;
        if(i==VMD_CHANNELS || next.tracks[i].joint<0)continue;
        VmdKey key={.frame=u32(&record)};
        if(key.frame>30*60*60)goto bad;
        V3 offset;
        memcpy(&offset,take(&record,12).p,12);
        if(i>=VMD_CENTER){
            if(!(len(offset)<10000))goto bad;
            // MMD units to viewer units, with the same axis conversion
            // as the rotation tracks. Translation is relative to frame 0.
            key.position=mul(v(-offset.x,offset.y,-offset.z),.08f);
        }
        V4 q;memcpy(&q,take(&record,16).p,16);
        float d=dot(xyz(q),xyz(q))+q.w*q.w;
        if(!(d>.01f && d<4))goto bad;
        q=qnorm(q);
        V3 axis=dir(local[i],v(-q.x,q.y,-q.z));
        key.rotation=v4(mul(unit(axis),len(xyz(q))),q.w);
        for(int k=0;k<4;k++)for(int j=0;j<4;j++)key.timing[k][j]=record.p[k+j*4];
        if(!append(next.tracks+i,key))goto bad;
        if(key.frame>last)last=key.frame;
        next.keys++;
    }
    if(!next.keys || !read_eyes(&next,&file,&last))goto bad;
    for(int i=0;i<VMD_CHANNELS;i++){
        VmdChannel *t=next.tracks+i;
        if(t->count>1)qsort(t->keys,t->count,sizeof(VmdKey),compare);
    }
    next.duration=(last+1)/30.f;
    vmd_free(out);*out=next;
    return true;
bad:
    vmd_free(&next);
    return false;
}
static float cubic(float x,float a,float b){
    float y=1-x;
    return x*(3*y*y*a+x*(3*y*b+x));
}
static int interval(const VmdChannel *t,float frame,int *right){
    const VmdKey *keys=t->keys;
    int l=0,h=t->count-1;
    if(frame<=keys[l].frame)return *right=l;
    if(frame>=keys[h].frame)return *right=h;
    while(h-l>1){
        int mid=(h+l)/2;
        if(frame<keys[mid].frame)h=mid;else l=mid;
    }
    *right=h;return l;
}
static float interpolate(const VmdKey *a,const VmdKey *end,float frame,int channel){
    if(end->frame<=a->frame)return 0;
    float u=(frame-a->frame)/(end->frame-a->frame);
    const uint8_t *b=end->timing[channel];
    if(b[0]<=127 && b[1]<=127 && b[2]<=127 && b[3]<=127 && (b[0]!=b[1] || b[2]!=b[3])){
        float lo=0,hi=1;
        for(int i=0;i<12;i++){
            float x=(lo+hi)/2;
            if(cubic(x,b[0]/127.f,b[2]/127.f)<u)lo=x;else hi=x;
        }
        u=cubic((lo+hi)/2,b[1]/127.f,b[3]/127.f);
    }
    return u;
}
float vmd_eye(const Vmd *vmd,float time,bool right){
    if(!vmd || !vmd->duration || !vmd->eye_keys)return 0;
    float frame=fmodf(fmaxf(time,0),vmd->duration)*30;
    float weight=0;
    for(int i=0;i<5;i++){
        if(i && (i%2)==right)continue;
        const VmdChannel *t=vmd->eyelids+i;
        if(!t->count)continue;
        int j,l=interval(t,frame,&j);
        const VmdKey *a=t->keys+l,*b=t->keys+j;
        weight=fmaxf(weight,mixf(a->position.x,b->position.x,interpolate(a,b,frame,0)));
    }
    return weight;
}
static V4 rotation(const VmdChannel *t,float frame){
    int right,left=interval(t,frame,&right);
    VmdKey *a=t->keys+left,*b=t->keys+right;
    return slerp(a->rotation,b->rotation,interpolate(a,b,frame,3));
}
V3 vmd_offset(const Vmd *vmd,float time){
    V3 total=ZERO;
    if(!vmd || !vmd->duration)return total;
    float frame=fmodf(fmaxf(time,0),vmd->duration)*30;
    for(int i=VMD_CENTER;i<VMD_CHANNELS;i++){
        const VmdChannel *t=vmd->tracks+i;
        if(!t->count)continue;
        int right,left=interval(t,frame,&right);
        VmdKey *a=t->keys+left,*b=t->keys+right;
        V3 p=v(mixf(a->position.x,b->position.x,interpolate(a,b,frame,0)),
               mixf(a->position.y,b->position.y,interpolate(a,b,frame,1)),
               mixf(a->position.z,b->position.z,interpolate(a,b,frame,2)));
        total=add(total,sub(p,t->keys->position));
    }
    return total;
}
void vmd_apply(const Vmd *vmd,Actor *a,float time){
    if(!vmd || !vmd->duration)return;
    float frame=fmodf(fmaxf(time,0),vmd->duration)*30;
    for(int i=0;i<VMD_CHANNELS;i++){
        const VmdChannel *t=vmd->tracks+i;
        if(!t->count || t->joint<0 || t->joint>=a->base)continue;
        Bone *b=a->bones+t->joint;
        V4 rest=b->rest.r;
        if(b->shaped)rest=b->absolute&TARGET_ROTATION?b->shape.r:qmul(rest,b->shape.r);
        if(b->modified)rest=qmul(rest,b->adjust.r);
        if(i==4 || i==5)rest=qmul(axis(v(0,0,1),(i==4?1:-1)*.55f),rest);
        b->pose.r=qnorm(qmul(rotation(t,frame),rest));
    }
    if(vmd->travel){
        int root=bone(a,"cf_j_root");
        if(root>=0)a->bones[root].pose.t=add(a->bones[root].rest.t,vmd_offset(vmd,time));
    }
    world_pose(a);
}
