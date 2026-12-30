#include "actor.h"

// Each mapping row selects components of position, Euler angles and scale
// from a named curve. Only components explicitly selected by the table
// contribute. Head keys specify local targets. Some face prefabs were
// saved at the first key (including lip corners), others at the midpoint.
typedef struct {char name[128]; Bytes frames; int count;} Shape;

static bool frame(const Shape *s,int k,float values[9]){
    Bytes b=slice(s->frames,(size_t)k*40,40);
    if(!b.p || u32(&b)!=k)return false;
    memcpy(values,b.p,36);
    for(int i=0;i<9;i++)if(!(fabsf(values[i])<1000))return false;
    return true;
}
static bool apply(Bone *b,const Shape *s,float value,const int flags[9],bool height,bool head){
    float x=clampf(value,-.5f,1.5f)*(s->count-1);
    int k=(int)clampf(floorf(x),0,(float)s->count-2);
    float a[9],z[9],mid[9];
    if(!frame(s,k,a) || !frame(s,k+1,z) || !frame(s,(s->count-1)/2,mid))return false;
    if(head){
        memcpy(mid,&b->rest.t,3*sizeof(float));
        memcpy(mid+6,&b->rest.s,3*sizeof(float));
    }
    float t[3]={0},r[3]={0},scale[3]={1,1,1};
    for(int i=0;i<3;i++){
        if(flags[i])t[i]=clampf(mixf(a[i],z[i],x-k)-mid[i],-.06f,.06f);
        if(flags[3+i]){
            float d=remainderf(z[i+3]-a[i+3],360);
            r[i]=remainderf(a[i+3]+(x-k)*d-(head?0:mid[i+3]),360)*PI/180;
        }
        if(flags[6+i] && mid[i+6]>.001f){
            float v=mixf(a[i+6],z[i+6],x-k);
            scale[i]=clampf(height?v:v/mid[i+6],.45f,1.8f);
        }
    }
    b->shape.t=add(b->shape.t,v(t[0],t[1],t[2]));
    if(flags[3] || flags[4] || flags[5]){
        V4 turn=angles(r[0],r[1],r[2]);
        if(head){
            V4 rest=b->rest.r;
            V4 undo={-rest.x,-rest.y,-rest.z,rest.w};
            b->shape.r=qmul(undo,turn);
        }else b->shape.r=qmul(b->shape.r,turn);
    }
    b->shape.s.x*=scale[0];b->shape.s.y*=scale[1];b->shape.s.z*=scale[2];
    b->shaped=true;
    return true;
}
static void mapping(Actor *a,Shape *curves,int count,Value sliders,char *text,bool head) {
    char *last=NULL;
    for(char *row=strtok_s(text,"\r\n",&last);row;row=strtok_s(NULL,"\r\n",&last)){
        int index,flags[9];char key[128];
        if(sscanf(row,"%d %127s %d %d %d %d %d %d %d %d %d",&index,key,
            flags,flags+1,flags+2,flags+3,flags+4,flags+5,flags+6,flags+7,flags+8)!=11 ||
            index<0 || index>=sliders.count)continue;
        Value slider=item(sliders,index);
        if(slider.kind!=NUMBER)continue;
        Shape *s=NULL;
        for(int i=0;i<count;i++)if(!strcmp(curves[i].name,key)){s=curves+i;break;}
        if(!s)continue;
        char base[136];
        bool height=!strcmp(key,"cf_a_height");
        if(head)strcpy(base,key);
        else if(height)strcpy(base,"cf_n_height");
        else if(!strcmp(key,"cf_a_shoulder"))strcpy(base,"cf_s_shoulder02");
        else if(!strcmp(key,"cf_a_farm01"))strcpy(base,"cf_s_forearm01");
        else if(!strncmp(key,"cf_a_",5))snprintf(base,sizeof(base),"cf_s_%s",key+5);
        else continue;
        int target=bone(a,base);
        if(target>=0){
            if(apply(a->bones+target,s,(float)slider.number,flags,height,head))a->shape_rows++;
        }else if(!head){
            for(int side=0;side<2;side++){
                char full[144];
                snprintf(full,sizeof(full),"%s_%c",base,side?'R':'L');
                target=bone(a,full);
                if(target>=0 && apply(a->bones+target,s,(float)slider.number,flags,false,false))a->shape_rows++;
            }
        }
    }
}
void shape_read(Actor *a,Unity *u,const char *root,const char *curve_name,Value sliders,bool head){
    Object *asset=find_object(u,49,curve_name);
    Bytes data=string(field(fields(u,asset),"m_Script"));
    int n=(int)u32(&data);
    if(n<=0 || n>2048 || sliders.kind!=LIST)return;
    Shape *curves=calloc(n,sizeof(Shape));
    if(!curves)return;
    for(int i=0;i<n;i++){
        int length=(int)read_num(&data,1,false);
        if(!copy_text(curves[i].name,sizeof(curves[i].name),take(&data,length)))goto done;
        int count=curves[i].count=(int)u32(&data);
        if(count<2 || count>1024)goto done;
        curves[i].frames=take(&data,(size_t)count*40);
        if(!data.p)goto done;
    }
    Unity table;
    if(open_resource(&table,root,"list/customshape.unity3d")){
        Object *obj=find_object(&table,49,head?"cf_customhead":"cf_custombody");
        Bytes t=string(field(fields(&table,obj),"m_Script"));
        if(t.p && t.n<65536){
            char *text=malloc(t.n+1);
            if(text && copy_text(text,t.n+1,t))mapping(a,curves,n,sliders,text,head);
            free(text);
        }
        unity_close(&table);
    }
done:
    free(curves);
}
