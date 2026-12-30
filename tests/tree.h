#include "mesh.h"
static int tree(const char *path,const char *name){
    Unity u; Prefab p;
    if(!unity_open(&u,path))return 1;
    if(!prefab_read(&p,&u,name)){puts("missing hierarchy");unity_close(&u);return 1;}
    printf("%d nodes\n",p.count);
    for(int i=0;i<p.count;i++){
        Joint j=p.j[i];V3 w=column(j.world,3);
        printf("%d<%d %s %g %g %g",i,j.parent,j.name,w.x,w.y,w.z);
        if(j.renderer){
            Mesh m;
            if(mesh_read(&m,&p,i)){
                Mat *palette=calloc(m.nb,sizeof(Mat));
                for(int b=0;b<m.nb;b++)palette[b]=mm(p.j[m.bones[b].joint].world,m.bones[b].bind);
                float worst=0;
                for(int k=0;k<m.nv;k++){
                    V3 pos=deform(m.vertices+k,palette);
                    float error=len(sub(pos,point(j.world,m.vertices[k].pos)));
                    assert(isfinite(error));
                    worst=fmaxf(worst,error);
                }
                printf(" v%d i%d err%.4g",m.nv,m.ni,worst);
                free(palette);mesh_free(&m);
            }else printf(" unsupported");
            Array bones=array(field(fields(&u,j.renderer),"m_Bones"));
            Bytes mesh=object_name(&u,j.mesh);
            printf(" mesh %.*s n%d active%d/%d",(int)mesh.n,mesh.p,bones.n,j.active,j.enabled);
        }
        puts("");
    }
    prefab_free(&p);unity_close(&u);
    return 0;
}
