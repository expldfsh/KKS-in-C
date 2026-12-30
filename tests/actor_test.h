#include "actor.h"
static int actor_test(const char *root,const char *path,int slot){
    Catalog db;
    Card c={0};
    Actor a={0};
    Source src=source_open(path);
    bool ok=catalog_load(&db,root) && card_read(&c,src.bytes)==CHARACTER && assemble(&a,root,&db,&c,slot,NULL);
    printf("ok=%d slot=%d bones=%d surfaces=%d v=%d i=%d overlays=%d loose=%d edits=%d shapeRows=%d custom=%d modifiers=%d ignored=%d conflicts=%d missing=%d%s\n",ok,slot,a.nb,a.ns,a.nv,a.ni,a.overlays,a.loose,a.edited,a.shape_rows,a.custom,a.modifiers,a.ignored,a.conflicts,a.missing,a.report);
    for(int i=0;i<a.ns;i++){
        Surface s=a.surfaces[i];
        Mesh m=s.mesh;
        Mat *palette=calloc(m.nb,sizeof(Mat));
        for(int b=0;b<m.nb;b++)palette[b]=mm(a.bones[m.bones[b].joint].world,m.bones[b].bind);
        V3 low=v(100,100,100),high=mul(low,-1);
        for(int k=0;k<m.nv;k++){
            V3 pos=deform(m.vertices+k,palette);
            assert(len(pos)<10);
            low=v(fminf(low.x,pos.x),fminf(low.y,pos.y),fminf(low.z,pos.z));
            high=v(fmaxf(high.x,pos.x),fmaxf(high.y,pos.y),fmaxf(high.z,pos.z));
        }
        printf("%dx%d fmt%d mask%d ",s.tex.w,s.tex.h,s.tex.format,s.mask.format);
        printf("%s [%0.3f %.3f %.3f] [%.3f %.3f %.3f]\n",s.name,low.x,low.y,low.z,high.x,high.y,high.z);
        free(palette);
    }
    actor_free(&a);card_free(&c);source_close(&src);catalog_free(&db);
    return !ok;
}
