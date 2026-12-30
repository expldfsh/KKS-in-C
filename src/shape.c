#include "actor.h"

// Each mapping row selects components of position, Euler angles and scale
// from a named curve. Only components explicitly selected by the table
// contribute. Head keys specify local targets. Some face prefabs were
// saved at the first key (including lip corners), others at the midpoint.
typedef struct {char name[128]; Bytes frames; int count; float euler[3];} Shape;

static bool frame(const Shape *s,int k,float values[9]){
    Bytes b=slice(s->frames,(size_t)k*40,40);
    if(!b.p || u32(&b)!=k)return false;
    memcpy(values,b.p,36);
    for(int i=0;i<9;i++)if(!(fabsf(values[i])<1000))return false;
    return true;
}
static bool apply(Bone *b,Shape *s,float value,const int flags[9],bool absolute_scale,bool target){
    if(!isfinite(value))return false;
    // Extended controls extrapolate between the two endpoints. Using
    // the terminal segment instead can invert eyelid and brow slopes.
    float x=clampf(value,-2,3);
    bool outside=x<0 || x>1;
    int k=outside?0:(int)fminf(floorf(x*(s->count-1)),s->count-2);
    float tkey=outside?x:x*(s->count-1)-k;
    float a[9],z[9],mid[9];
    if(!frame(s,k,a) || !frame(s,outside?s->count-1:k+1,z) || !frame(s,(s->count-1)/2,mid))return false;
    if(target){
        // A target row assigns components. Repeated rows replace just those
        // axes, never accumulate a second offset from the prefab pose.
        float p[3],scale[3];
        memcpy(p,&b->shape.t,sizeof(p));
        memcpy(scale,&b->shape.s,sizeof(scale));
        unsigned mask=b->absolute;
        for(int i=0;i<3;i++){
            if(flags[i]){
                p[i]=mixf(a[i],z[i],tkey);
                if(fabsf(p[i])>1)return false;
                mask|=TARGET_X<<i;
            }
            if(flags[3+i]){
                float d=remainderf(z[i+3]-a[i+3],360);
                s->euler[i]=remainderf(a[i+3]+tkey*d,360)*PI/180;
                mask|=TARGET_ROTATION;
            }
            if(flags[6+i]){
                scale[i]=clampf(mixf(a[i+6],z[i+6],tkey),.002f,10);
                mask|=TARGET_SCALE;
            }
        }
        b->absolute=mask;
        b->shape=(TRS){v(p[0],p[1],p[2]),angles(s->euler[0],s->euler[1],s->euler[2]),
            v(scale[0],scale[1],scale[2])};
        b->shaped=true;
        return true;
    }
    float t[3]={0},r[3]={0},scale[3]={1,1,1};
    for(int i=0;i<3;i++){
        if(flags[i])t[i]=clampf(mixf(a[i],z[i],tkey)-mid[i],-.06f,.06f);
        if(flags[3+i]){
            float d=remainderf(z[i+3]-a[i+3],360);
            r[i]=remainderf(a[i+3]+tkey*d-mid[i+3],360)*PI/180;
        }
        if(flags[6+i] && mid[i+6]>.001f){
            float v=mixf(a[i+6],z[i+6],tkey);
            scale[i]=clampf(absolute_scale?v:v/mid[i+6],.45f,1.8f);
        }
    }
    b->shape.t=add(b->shape.t,v(t[0],t[1],t[2]));
    if(flags[3] || flags[4] || flags[5]){
        for(int i=0;i<3;i++)if(flags[3+i])s->euler[i]=r[i];
        b->shape.r=qmul(b->shape.r,angles(r[0],r[1],r[2]));
    }
    b->shape.s.x*=scale[0];b->shape.s.y*=scale[1];b->shape.s.z*=scale[2];
    b->shaped=true;
    return true;
}
// Body curve names describe controls, not necessarily joints. Apply each
// contribution in the local frame shared by the body and skinned garments.
static int accumulate(Actor *a,const char *joint,TRS d){
    int k=bone(a,joint);
    if(k<0 || k>=a->base)return 0;
    Bone *b=a->bones+k;
    b->shape.t=add(b->shape.t,d.t);
    b->shape.r=qnorm(qmul(b->shape.r,d.r));
    b->shape.s.x*=d.s.x;b->shape.s.y*=d.s.y;b->shape.s.z*=d.s.z;
    b->shaped=true;
    return 1;
}
static int contribute(Actor *a,const char *name,int side,TRS d){
    char joint[128];
    snprintf(joint,sizeof(joint),"cf_%s_%c",name,side?'R':'L');
    return accumulate(a,joint,d);
}
static TRS reflected(TRS d){
    d.t.x=-d.t.x;
    d.r.y=-d.r.y;d.r.z=-d.r.z;
    return d;
}
static int body_control(Actor *a,const char *key,TRS d){
    if(!strcmp(key,"berry"))return accumulate(a,"cf_s_spine01",d)+accumulate(a,"cf_s_waist01",d);
    if(!strcmp(key,"spine02_aid_berry"))return accumulate(a,"cf_s_spine02",d);
    int n=0;
    for(int side=0;side<2;side++){
        TRS q=side?reflected(d):d;
        if(!strcmp(key,"bust01_size"))n+=contribute(a,"d_bust01",side,q);
        else if(!strcmp(key,"bust02_size"))n+=contribute(a,"d_bust02",side,q);
        else if(!strcmp(key,"bust03_size"))n+=contribute(a,"d_bust03",side,q);
        else if(!strcmp(key,"bust01_shape1"))n+=contribute(a,"s_bust01",side,q);
        else if(!strcmp(key,"bust02_shape1"))n+=contribute(a,"s_bust02",side,q);
        else if(!strcmp(key,"bust03_shape1")){
            q.s.z=1;
            n+=contribute(a,"s_bust03",side,q);
        }else if(!strcmp(key,"bust_tz")){
            TRS reach=REST,width=REST,depth=REST;
            reach.t.z=d.t.z;
            n+=contribute(a,"d_bust02",side,reach);
            reach.t.z*=.5f;
            n+=contribute(a,"d_bust03",side,reach);
            width.s=v(d.s.x,d.s.y,1);depth.s.z=d.s.z;
            n+=contribute(a,"s_bust01",side,depth);
            n+=contribute(a,"s_bust02",side,width);
            n+=contribute(a,"s_bust03",side,width);
        }else if(!strcmp(key,"bust_ty") || !strcmp(key,"bust_rx") ||
                 !strcmp(key,"bust00_aid02_sz") || !strcmp(key,"bust00_aid03_sz"))
            n+=contribute(a,"s_bust00",side,d);
        else if(!strcmp(key,"bust_L_ry") || !strcmp(key,"bust_R_ry")){
            if(key[5]=='L')n+=contribute(a,"s_bust00",side,(TRS){.t={0,0,d.t.z},.s=ONE,.r=IDQ});
            if(key[5]==(side?'R':'L')){
                q=d;q.t=ZERO;n+=contribute(a,"d_bust01",side,q);
            }
        }else if(!strcmp(key,side?"bust_R_tx":"bust_L_tx"))n+=contribute(a,"d_bust01",side,d);
        else if(!strcmp(key,side?"arm_R_aid03":"arm_L_aid03"))n+=contribute(a,"s_arm01",side,d);
        else if(!strcmp(key,side?"shoulder_R_aid03":"shoulder_L_aid03"))n+=contribute(a,"s_shoulder02",side,d);
        else if(!strcmp(key,"shoulder")){
            n+=contribute(a,"s_shoulder02",side,q);
            q.t.x=0;q.s.x=1;
            n+=contribute(a,"s_arm01",side,q);
        }else if(!strcmp(key,"arm03_blend01") || !strcmp(key,"arm03_blend02"))
            n+=contribute(a,"s_arm03",side,d);
        else if(!strcmp(key,"farm02_blend01") || !strcmp(key,"farm02_blend03"))
            n+=contribute(a,"s_forearm02",side,d);
        else if(!strcmp(key,"farm03"))n+=contribute(a,"s_wrist",side,d);
    }
    return n;
}

// The height curve scales the entire rig. A second curve compensates
// selected cross-sections, without changing the length of the limbs.
static int height_aid(Actor *a,V3 scale){
    const char *body[]={"cf_s_neck","cf_s_spine01","cf_s_spine02","cf_s_spine03","cf_s_waist01","cf_s_waist02"};
    const char *arm[]={"s_shoulder02","s_arm01","s_arm02","s_arm03","s_forearm01","s_forearm02","s_wrist"};
    const char *leg[]={"s_thigh01","s_thigh02","s_thigh03","s_leg01","s_leg02"};
    const char *uniform[]={"cf_s_head","cf_d_sk_top"};
    int n=0;
    for(int group=0;group<2;group++){
        const char **names=group?uniform:body;
        int count=group?SDL_arraysize(uniform):SDL_arraysize(body);
        for(int i=0;i<count;i++){
            TRS d=REST;
            d.s=v(scale.x,group?scale.y:1,scale.z);
            n+=accumulate(a,names[i],d);
        }
    }
    for(int side=0;side<2;side++){
        TRS d=REST;d.s=scale;
        n+=contribute(a,"s_hand",side,d);
        d.s.x=1;
        for(int j=0;j<SDL_arraysize(arm);j++)n+=contribute(a,arm[j],side,d);
        d.s=v(scale.x,1,scale.z);
        for(int j=0;j<SDL_arraysize(leg);j++)n+=contribute(a,leg[j],side,d);
    }
    return n;
}
// Garment roots are eight sectors around the waist. Two translation
// controls and a local flare angle feed each sector before simulation.
typedef struct {
    V3 offset[8][2],front,rear,base_angle[8];
    float angle[8],width,depth,back;
    bool active[8];
} Skirt;
static void skirt_control(Skirt *sk,Shape *s,const int flags[9],V3 delta){
    const char *key=s->name+8; // cf_a_sk_
    if(!strcmp(key,"thigh01_sx"))sk->width=s->euler[0];
    else if(!strcmp(key,"thigh01_sz"))sk->depth=s->euler[0];
    else if(!strcmp(key,"berry"))sk->front=delta;
    else if(!strcmp(key,"siri")){
        if(flags[3])sk->back=s->euler[0];
        else sk->rear=delta;
    }else if(strlen(key)==5 && key[0]=='0' && key[1]>='0' && key[1]<='7' &&
             key[2]=='_' && key[3]=='0' && (key[4]=='0' || key[4]=='1')){
        int i=key[1]-'0',j=key[4]-'0';
        if(!j){
            sk->active[i]=true;
            sk->base_angle[i]=v(s->euler[0],s->euler[1],s->euler[2]);
        }
        if(flags[0])sk->offset[i][j].x=delta.x;
        if(flags[2])sk->offset[i][j].z=delta.z;
        if(j)sk->angle[i]=s->euler[0]+s->euler[2];
    }
}
static void fit_skirt(Actor *a,const Skirt *sk){
    for(int i=0;i<8;i++)if(sk->active[i]){
        int sector=i<=4?i:8-i;
        float side=i<=4?1.f:-1.f;
        TRS d=REST;
        d.t=add(sk->offset[i][0],sk->offset[i][1]);
        float tilt=sk->angle[i];
        if(sector==2){
            d.t.x+=side*(.5f*sk->rear.x-sk->front.x);
            tilt+=sk->width;
        }else{
            bool rear=sector>2;
            V3 offset=rear?sk->rear:sk->front;
            d.t.z+=offset.z;
            if(rear)tilt+=sk->back;
            if(sector%2){
                d.t.x+=side*(rear?1.f:-.5f)*offset.x;
                tilt+=.6f*(sk->width+sk->depth);
            }else tilt+=sk->depth;
        }
        V3 base=sk->base_angle[i];
        d.r=angles(base.x+tilt,base.y,base.z);
        char name[32];
        snprintf(name,sizeof(name),"cf_d_sk_%02d_00",i);
        int n=bone(a,name);
        if(n<0 || n>=a->base)continue;
        // The clip owns local Y. The two skirt controls fully specify X,
        // Z and the three angles, including the diagonals' intrinsic roll.
        Bone *b=a->bones+n;
        b->shape=d;
        b->absolute=TARGET_X|TARGET_Z|TARGET_ROTATION;
        b->shaped=true;
        a->shape_rows++;
    }
}
static void mapping(Actor *a,Shape *curves,int count,Value sliders,char *text,bool head) {
    Skirt skirt={0};
    float hip_width=0,hip_depth=0,hip_offset=0;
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
        else if(!strcmp(key,"cf_a_height_aid")){
            Bone control={.shape=REST};
            if(apply(&control,s,(float)slider.number,flags,true,false))
                a->shape_rows+=height_aid(a,control.shape.s);
            continue;
        }
        else if(!strncmp(key,"cf_a_sk_",8)){
            Bone control={.shape=REST};
            if(apply(&control,s,(float)slider.number,flags,false,true))
                skirt_control(&skirt,s,flags,control.shape.t);
            continue;
        }
        else if(!strncmp(key,"cf_a_thigh0",11) && (strstr(key,"_blend") || strstr(key,"_aid"))){
            // Upper and lower thigh controls both contribute to the
            // middle section. The pelvis supplies a separate upper offset.
            if(!strncmp(key,"cf_a_thigh01_",13) || !strncmp(key,"cf_a_thigh02_",13))
                snprintf(base,sizeof(base),"cf_s_%.9s",key+5);
            else continue;
        }
        else if(!strcmp(key,"cf_a_waist01") || !strcmp(key,"cf_a_waist02")){
            Bone control={.shape=REST};
            if(!apply(&control,s,(float)slider.number,flags,false,false))continue;
            TRS d=control.shape;
            // The rear hip receives half the change in width/depth, not
            // the scale of the full waist around its own pivot.
            if(!strcmp(key,"cf_a_waist02")){
                hip_width+=(d.s.x-1)*.5f;
                hip_offset+=d.t.z*.3f;
            }
            hip_depth+=(d.s.z-1)*.5f;
            snprintf(base,sizeof(base),"cf_s_%s",key+5);
            a->shape_rows+=accumulate(a,base,d);
            continue;
        }
        else if(!strncmp(key,"cf_a_",5) && (strstr(key,"berry") || strstr(key,"bust") || strstr(key,"shoulder") ||
                strstr(key,"_aid03") || strstr(key,"_blend") || !strcmp(key,"cf_a_farm03"))){
            Bone control={.shape=REST};
            if(apply(&control,s,(float)slider.number,flags,false,false))
                a->shape_rows+=body_control(a,key+5,control.shape);
            continue;
        }
        else if(!strcmp(key,"cf_a_farm01"))strcpy(base,"cf_s_forearm01");
        else if(!strncmp(key,"cf_a_",5))snprintf(base,sizeof(base),"cf_s_%s",key+5);
        else continue;
        int target=bone(a,base);
        if(target>=0){
            bool absolute=height || !strcmp(key,"cf_a_head");
            if(apply(a->bones+target,s,(float)slider.number,flags,absolute,head))a->shape_rows++;
        }else if(!head){
            for(int side=0;side<2;side++){
                char full[144];
                snprintf(full,sizeof(full),"%s_%c",base,side?'R':'L');
                target=bone(a,full);
                if(target>=0 && apply(a->bones+target,s,(float)slider.number,flags,false,false))a->shape_rows++;
            }
        }
    }
    if(head)return;
    fit_skirt(a,&skirt);
    for(int side=0;side<2;side++){
        int i=bone(a,side?"cf_s_siri_R":"cf_s_siri_L");
        if(i<0 || i>=a->base)continue;
        Bone *b=a->bones+i;
        b->shape.s.x=clampf(b->shape.s.x+hip_width,.3f,2.5f);
        b->shape.s.z=clampf(b->shape.s.z+hip_depth,.3f,2.5f);
        b->shape.t.z+=hip_offset;
        b->shaped=true;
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
