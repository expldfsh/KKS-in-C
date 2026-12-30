#include "clip.h"

void clip_free(Clip *c){
    if(c->curves)for(int i=0;i<c->streamed;i++)free(c->curves[i].keys);
    free(c->tracks);free(c->samples);free(c->constant);free(c->curves);
    *c=(Clip){0};
}
static bool values(float **dst,Array arr,size_t n) {
    if(!n)return true;
    if(n!=arr.n || arr.stride!=4 || n>16000000 || !(*dst=malloc(4*n)))return false;
    memcpy(*dst,arr.element.bytes.p,n*4);
    for(size_t i=0;i<n;i++)if(!isfinite((*dst)[i]))return false;
    return true;
}
static bool stream_keys(Clip *c,Array data) {
    if(!c->streamed)return true;
    c->curves=calloc(c->streamed,sizeof(Curve));
    if(!c->curves || data.n>8000000)return false;
    Bytes b=slice(data.element.bytes,0,(size_t)data.n*4);
    while(b.n) {
        Key key={0};
        Bytes time=take(&b,4);
        if(!time.p)return false;
        memcpy(&key.time,time.p,4);
        unsigned count=u32(&b);
        if(!b.p || count>b.n/20 || isnan(key.time))return false;
        for(unsigned i=0;i<count;i++){
            unsigned idx=u32(&b);
            if(idx>=(unsigned)c->streamed)return false;
            Curve *curve=c->curves+idx;
            memcpy(&key.a,take(&b,16).p,16);
            if(curve->count && key.time<curve->keys[curve->count-1].time)return false;
            if(curve->count==curve->cap){
                int cap=curve->cap?curve->cap*2:8;
                Key *mem=realloc(curve->keys,cap*sizeof(Key));
                if(!mem)return false;
                curve->keys=mem;curve->cap=cap;
            }
            curve->keys[curve->count++]=key;
        }
    }
    for(int i=0;i<c->streamed;i++)if(!c->curves[i].count)return false;
    return true;
}
static bool unpack_clip(Clip *c,const Actor *a,Field obj) {
    Field muscle=field(obj,"m_MuscleClip"),data=field(field(muscle,"m_Clip"),"data");
    Field dense=field(data,"m_DenseClip"),stream=field(data,"m_StreamedClip");
    Array constants=array(field(field(data,"m_ConstantClip"),"data"));
    Array tracks=array(field(field(obj,"m_ClipBindingConstant"),"genericBindings"));
    c->start=real(field(muscle,"m_StartTime"));
    c->duration=real(field(muscle,"m_StopTime"))-c->start;
    c->loop=number(field(muscle,"m_LoopTime"))!=0;
    c->frames=number(field(dense,"m_FrameCount"));
    c->dense=number(field(dense,"m_CurveCount"));
    c->rate=real(field(dense,"m_SampleRate"));
    c->begin=real(field(dense,"m_BeginTime"));
    c->streamed=number(field(stream,"curveCount"));
    c->constants=constants.n;
    c->ntracks=tracks.n;
    if(!(c->duration>0 && c->duration<=3600) || c->frames<0 || c->frames>300000 ||
        c->dense<0 || c->dense>65536 || c->streamed<0 || c->streamed>65536 ||
        c->constants>65536 || !tracks.n || tracks.n>16384 ||
        (c->dense && (!c->frames || !(c->rate>0 && c->rate<=1000) || !isfinite(c->begin))))return false;
    c->tracks=calloc(tracks.n,sizeof(Track));
    if(!c->tracks)return false;
    int n=0;
    for(int i=0;i<c->ntracks;i++){
        Field binding=next_field(&tracks);
        unsigned path=number(field(binding,"path"));
        int prop=number(field(binding,"attribute"));
        if(number(field(binding,"typeID"))!=4 || prop<1 || prop>3)return false;
        n+=prop==2?4:3;
        int joint=-1;
        for(int k=0;k<a->base;k++)if(a->bones[k].path==path){joint=k;break;}
        if(joint>=0)c->matched++;
        c->tracks[i]=(Track){joint,prop};
    }
    return n==c->dense+c->streamed+c->constants && c->matched==c->ntracks &&
        values(&c->samples,array(field(dense,"m_SampleArray")),(size_t)c->frames*c->dense) &&
        values(&c->constant,constants,c->constants) && stream_keys(c,array(field(stream,"data")));
}
int stand_index(int number){
    return number==1?0:number==2?3:number==0?4:number+2;
}
// Keep the relaxed display pose independent from the animated copy in the
// stand picker. Only unpack_clip's fully matched tracks are eligible.
const Clip *display_clip(const Clip *clips,int index){
    if(index==NEUTRAL_STAND){
        int choices[]={stand_index(5),stand_index(15),STUDIO_POSE,0,1,2};
        for(int i=0;i<6;i++)if(clips[choices[i]].tracks)return clips+choices[i];
        return NULL;
    }
    return (unsigned)index<NATIVE_CLIPS?clips+index:NULL;
}
void load_stands(Clip *clips,const Actor *a,const char *root,SDL_AtomicInt *serial,int expected){
    Unity u;
    if(open_resource(&u,root,"studio/anime/00.unity3d")){
        Object *obj=find_object(&u,74,"Idle_00_00");
        if(obj && obj->size<(2u<<20) && !unpack_clip(clips+STUDIO_POSE,a,fields(&u,obj)))
            clip_free(clips+STUDIO_POSE);
        unity_close(&u);
    }
    if(!open_resource(&u,root,"custom/custompose.unity3d"))return;
    size_t budget=16u<<20;
    for(int i=0;i<STAND_COUNT;i++){
        if(serial && SDL_GetAtomicInt(serial)!=expected)break;
        char name[32];
        snprintf(name,sizeof(name),"Stand_%02d_00",i);
        Object *obj=find_object(&u,74,name);
        if(!obj || obj->size>budget)continue;
        budget-=obj->size;
        Clip *clip=clips+stand_index(i);
        if(!unpack_clip(clip,a,fields(&u,obj)))clip_free(clip);
    }
    unity_close(&u);
}
bool clip_load(Clip *c,const Actor *a,const char *root,const char *ab,const char *name){
    *c=(Clip){0};
    Unity u;
    if(!open_resource(&u,root,ab))return false;
    Object *obj=find_object(&u,74,name);
    bool ok=obj && unpack_clip(c,a,fields(&u,obj));
    unity_close(&u);
    if(!ok)clip_free(c);
    return ok;
}
static float evaluate(const Curve *c,float time) {
    int lo=0,hi=c->count;
    while(hi-lo>1){
        int mid=(lo+hi)/2;
        if(c->keys[mid].time<=time)lo=mid;else hi=mid;
    }
    Key k=c->keys[lo];
    float dt=time-k.time;
    if(!isfinite(dt) || dt<=0 || !isfinite(k.a) || lo+1==c->count)return k.d;
    return ((k.a*dt+k.b)*dt+k.c)*dt+k.d;
}
static float channel(const Clip *c,int index,float time,int frame) {
    if(index<c->streamed)return evaluate(c->curves+index,time);
    index-=c->streamed;
    if(index<c->dense)return c->samples[(size_t)frame*c->dense+index];
    return c->constant[index-c->dense];
}
void sample(Actor *a,const Clip *c,float time) {
    for(int i=0;i<a->nb;i++)a->bones[i].pose=a->bones[i].rest;
    if(c && c->tracks){
        float t=c->start+fmodf(fmaxf(0,time),c->duration);
        float f=c->dense?clampf((t-c->begin)*c->rate,0,(float)c->frames-1):0;
        int left=(int)f,right=left+1<c->frames?left+1:left,index=0;
        for(int i=0;i<c->ntracks;i++){
            Track track=c->tracks[i];
            TRS *pose=&a->bones[track.bone].pose;
            float x[4]={0},y[4]={0};
            for(int k=0;k<(track.property==2?4:3);k++,index++){
                x[k]=channel(c,index,t,left);
                y[k]=channel(c,index,t,right);
            }
            if(!track.bone)continue;
            V3 p=v(x[0],x[1],x[2]),q=v(y[0],y[1],y[2]);
            if(!(len(p)<100 && len(q)<100))continue;
            if(track.property==2){
                if(isfinite(x[3]) && isfinite(y[3]))pose->r=slerp(qnorm(v4(p,x[3])),qnorm(v4(q,y[3])),f-left);
            }else if(track.property==1)pose->t=lerp(p,q,f-left);
            else pose->s=lerp(p,q,f-left);
        }
    }
    customize_pose(a);
    world_pose(a);
}
