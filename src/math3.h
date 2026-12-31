// Adapted from ZZZ-in-C src/core/math3.h (Apache-2.0).
// KKS-in-C reverses depth to resolve closely spaced clothing layers.
#pragma once
#include <math.h>
#include <stdbool.h>

#define PI 3.14159265358979f
#define TAU (2*PI)
typedef struct { float x,y,z; } V3;
typedef struct { float x,y,z,w; } V4;
typedef struct { float m[16]; } Mat; /* column vectors, +Y up, +Z towards camera */
typedef struct { V3 t; V4 r; V3 s; } TRS;

#define ZERO ((V3){0,0,0})
#define ONE ((V3){1,1,1})
#define IDQ ((V4){0,0,0,1})
#define REST ((TRS){ZERO,IDQ,ONE})
static inline float clampf(float a,float l,float h){return fminf(fmaxf(a,l),h);}
static inline float mixf(float a,float b,float t){return a+(b-a)*t;}
static inline V3 v(float x,float y,float z){return (V3){x,y,z};}
static inline V3 xyz(V4 a){return v(a.x,a.y,a.z);}
static inline V4 v4(V3 a,float w){return (V4){a.x,a.y,a.z,w};}
static inline V3 add(V3 a,V3 b){return v(a.x+b.x,a.y+b.y,a.z+b.z);}
static inline V3 sub(V3 a,V3 b){return v(a.x-b.x,a.y-b.y,a.z-b.z);}
static inline V3 mul(V3 a,float k){return v(a.x*k,a.y*k,a.z*k);}
static inline V3 lerp(V3 a,V3 b,float t){return add(a,mul(sub(b,a),t));}
static inline float dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static inline V3 cross(V3 a,V3 b){return v(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);}
static inline float len(V3 a){return sqrtf(dot(a,a));}
static inline V3 unit(V3 a){float n=len(a);return n<1e-8f?ZERO:mul(a,1/n);}
static inline V4 qmul(V4 a,V4 b){
    V3 x=xyz(a),y=xyz(b);
    return v4(add(add(mul(y,a.w),mul(x,b.w)),cross(x,y)),a.w*b.w-dot(x,y));
}
static inline V4 qnorm(V4 q){
    float d=sqrtf(dot(xyz(q),xyz(q))+q.w*q.w);
    return d<1e-8f?IDQ:v4(mul(xyz(q),1/d),q.w/d);
}
static inline V4 axis(V3 n,float r){return v4(mul(unit(n),sinf(r*.5f)),cosf(r*.5f));}
static inline V4 angles(float x,float y,float z){
    return qmul(axis(v(0,1,0),y),qmul(axis(v(1,0,0),x),axis(v(0,0,1),z)));
}
static inline V4 between(V3 a,V3 b) {
    a=unit(a); b=unit(b);
    if(dot(a,b)<-.99999f) return axis(cross(a,fabsf(a.x)<.9f?v(1,0,0):v(0,1,0)),PI);
    return qnorm(v4(cross(a,b),1+dot(a,b)));
}
static inline V4 slerp(V4 a,V4 b,float t){
    float d=dot(xyz(a),xyz(b))+a.w*b.w, sign=d<0?-1.f:1.f;
    float x=1-t, y=t;
    d=fabsf(d);
    if(d<.9995f){float r=acosf(d);x=sinf(x*r)/sinf(r);y=sinf(y*r)/sinf(r);}
    return qnorm(v4(add(mul(xyz(a),x),mul(xyz(b),y*sign)),a.w*x+b.w*y*sign));
}
static inline Mat identity(void){return (Mat){{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}};}
static inline Mat mm(Mat a,Mat b){
    Mat out={0};
    for(int c=0;c<4;c++)for(int k=0;k<4;k++)for(int r=0;r<4;r++)
        out.m[c*4+r]+=a.m[k*4+r]*b.m[c*4+k];
    return out;
}
/* Remove the component along a unit normal, keeping motion in its plane. */
static inline V3 perpendicular(V3 vector,V3 normal){
    return sub(vector,mul(normal,dot(vector,normal)));
}

/* Minimize distance to a unit viewing ray in its perpendicular plane.
   The segment parameter is clamped to the endpoints. For a bone seen
   end-on, use its nearer end. Callers still test depth and radius. */
static inline V3 segment_near_ray(V3 eye,V3 ray,V3 a,V3 b){
    V3 axis=sub(b,a);
    V3 projected=perpendicular(axis,ray);
    float length2=dot(projected,projected);
    if(length2<1.e-9f)return dot(axis,ray)<0?b:a;
    float t=dot(sub(eye,a),projected)/length2;
    return lerp(a,b,clampf(t,0,1));
}

static inline V3 column(Mat m,int i){const float *p=m.m+i*4;return v(p[0],p[1],p[2]);}
static inline V3 dir(Mat a,V3 p){
    return add(mul(column(a,0),p.x),add(mul(column(a,1),p.y),mul(column(a,2),p.z)));
}
static inline V3 point(Mat a,V3 p){return add(column(a,3),dir(a,p));}
static inline Mat transform(TRS k){
    float x=k.r.x,y=k.r.y,z=k.r.z,w=k.r.w;
    Mat m={{1-2*(y*y+z*z),2*(x*y+w*z),2*(x*z-w*y),0,
            2*(x*y-w*z),1-2*(x*x+z*z),2*(y*z+w*x),0,
            2*(x*z+w*y),2*(y*z-w*x),1-2*(x*x+y*y),0,
            k.t.x,k.t.y,k.t.z,1}};
    for(int i=0;i<3;i++){m.m[i]*=k.s.x;m.m[i+4]*=k.s.y;m.m[i+8]*=k.s.z;}
    return m;
}
static inline Mat inverse(Mat m){
    V3 a=column(m,0),b=column(m,1),c=column(m,2),p=column(m,3);
    float d=dot(a,cross(b,c));
    if(fabsf(d)<1e-12f)return identity();
    V3 x=mul(cross(b,c),1/d),y=mul(cross(c,a),1/d),z=mul(cross(a,b),1/d);
    return (Mat){{x.x,y.x,z.x,0,x.y,y.y,z.y,0,x.z,y.z,z.z,0,-dot(x,p),-dot(y,p),-dot(z,p),1}};
}
static inline Mat look(V3 eye,V3 aim){
    V3 z=unit(sub(eye,aim));
    V3 up=fabsf(z.y)>.99999f?v(0,0,-1):v(0,1,0);
    V3 x=unit(cross(up,z)),y=cross(z,x);
    return (Mat){{x.x,y.x,z.x,0,x.y,y.y,z.y,0,x.z,y.z,z.z,0,-dot(eye,x),-dot(eye,y),-dot(eye,z),1}};
}
// D32 float has much finer steps near zero. Project near to 1 and far
// to 0 directly, avoiding cancellation from subtracting depth from 1.
static inline Mat reversed_perspective(float fovy,float aspect,float nearZ,float farZ){
    float f=1/tanf(fovy/2),a=nearZ/(farZ-nearZ);
    return (Mat){{f/aspect,0,0,0,0,f,0,0,0,0,a,-1,0,0,a*farZ,0}};
}
