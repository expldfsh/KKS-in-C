#include "prefab.h"
static int tree(const char *path,const char *name){
    Unity u; Prefab p;
    if(!unity_open(&u,path))return 1;
    if(!prefab_read(&p,&u,name)){puts("missing hierarchy");unity_close(&u);return 1;}
    printf("%d nodes\n",p.count);
    for(int i=0;i<p.count;i++){
        Joint j=p.j[i];V3 w=column(j.world,3);
        printf("%d<%d %s %g %g %g",i,j.parent,j.name,w.x,w.y,w.z);
        if(j.renderer){
            Array bones=array(field(fields(&u,j.renderer),"m_Bones"));
            Bytes mesh=object_name(&u,j.mesh);
            printf(" mesh %.*s n%d active%d/%d",(int)mesh.n,mesh.p,bones.n,j.active,j.enabled);
        }
        puts("");
    }
    prefab_free(&p);unity_close(&u);
    return 0;
}
