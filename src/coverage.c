#include "actor.h"

// The Coordinate flag by itself also occurs on short or open garments.
// Probe the assembled upper garment in bind pose at three heights around
// the hip. Require both front and rear intersections across the width.
static unsigned coverage(const Mesh *m,const Actor *a,V3 hip,float length){
    V3 *points=malloc(m->nv*sizeof(V3));
    Mat *palette=malloc(m->nb*sizeof(Mat));
    unsigned mask=0;
    if(!points || !palette)goto done;
    for(int i=0;i<m->nb;i++)palette[i]=mm(a->bones[m->bones[i].joint].world,m->bones[i].bind);
    for(int i=0;i<m->nv;i++)points[i]=sub(deform(m->vertices+i,palette),hip);
    for(int i=0;i<m->ni;i+=3){
        V3 p=points[m->indices[i]],q=points[m->indices[i+1]],r=points[m->indices[i+2]];
        V3 u=sub(q,p),v2=sub(r,p);
        float det=u.x*v2.y-u.y*v2.x;
        if(fabsf(det)<1e-10f)continue;
        for(int y=0;y<3;y++){
            float height=(.12f-y*.15f)*length;
            if((p.y>height && q.y>height && r.y>height) || (p.y<height && q.y<height && r.y<height))continue;
            for(int x=0;x<5;x++){
                float dx=(x-2)*.085f*length-p.x,dy=height-p.y;
                float b=(dx*v2.y-dy*v2.x)/det,c=(dy*u.x-dx*u.y)/det;
                if(b<-.0001f || c<-.0001f || b+c>1.0001f)continue;
                float depth=p.z+u.z*b+v2.z*c;
                mask|=1u<<(y*5+x+(depth<0?15:0));
            }
        }
    }
done:
    free(points);free(palette);
    return mask;
}
bool covers_hips(Actor *a,int first){
    int left=bone(a,"cf_j_thigh00_L"),right=bone(a,"cf_j_thigh00_R"),knee=bone(a,"cf_j_leg01_L");
    if(left<0 || right<0 || knee<0 || first>=a->ns)return false;
    world_pose(a);
    V3 l=column(a->bones[left].world,3),r=column(a->bones[right].world,3);
    float length=len(sub(l,column(a->bones[knee].world,3)));
    if(!(length>.15f && length<1))return false;
    unsigned mask=0;
    for(int i=first;i<a->ns;i++)
        if(a->surfaces[i].kind==CLOTH)
            mask|=coverage(&a->surfaces[i].mesh,a,lerp(l,r,.5f),length);
    return mask==0x3fffffffu;
}

bool covers_torso(Actor *a,int first){
    int l=bone(a,"cf_j_arm00_L"),r=bone(a,"cf_j_arm00_R"),waist=bone(a,"cf_j_waist02");
    if(l<0 || r<0 || waist<0 || first>=a->ns)return false;
    world_pose(a);
    V3 left=column(a->bones[l].world,3),right=column(a->bones[r].world,3);
    float span=len(sub(left,right));
    if(!(span>.15f && span<.8f))return false;
    V3 center=lerp(lerp(left,right,.5f),column(a->bones[waist].world,3),.38f);
    unsigned mask=0;
    for(int i=first;i<a->ns;i++)if(a->surfaces[i].kind==CLOTH)
        mask|=coverage(&a->surfaces[i].mesh,a,center,span);
    return mask==0x3fffffffu;
}
