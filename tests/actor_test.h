#include "actor.h"
static int actor_test(const char *root,const char *path,int slot,const char *trial){
    Catalog db={0};
    Source costume=trial?source_open(trial):(Source){0};
    Card override={0};
    Card c={0};
    Actor a={0};
    Source src=source_open(path);
    bool ok=catalog_load(&db,root) && card_read(&c,src.bytes)==CHARACTER &&
        (!trial || card_read(&override,costume.bytes)==CLOTHES) && assemble(&a,root,&db,&c,slot,override.slots);
    printf("ok=%d slot=%d bones=%d surfaces=%d v=%d i=%d overlays=%d kcox=%d/%d loose=%d cross=%d springs=%d/%d edits=%d uv=%d floats=%d shapeRows=%d custom=%d modifiers=%d ignored=%d reduced=%d conflicts=%d layers=%03x missing=%d%s\n",ok,slot,a.nb,a.ns,a.nv,a.ni,a.overlays,a.body_masks,a.cloth_maps,a.loose,a.cross_maps,a.spring_roots,a.spring_edits,a.edited,a.uv_edits,a.float_edits,a.shape_rows,a.custom,a.modifiers,a.ignored,a.reduced,a.conflicts,a.garments,a.missing,a.report);
    printf("textureBytes=%zu shared=%d budget=%zu\n",a.texture_bytes,a.reused,a.texture_limit);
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
        for(int k=0;k<MAP_COUNT;k++){
            Image *img=surface_map(&s,k);
            if(img->ref)printf("map=%d/%d source=%dx%d actual=%dx%d users=%d\n",
                i,k,img->ref->w,img->ref->h,img->w,img->h,img->ref->users);
        }
        printf("%dx%d fmt%d mask%d shader=%d ",s.tex.w,s.tex.h,s.tex.format,s.mask.format,s.shader);
        printf("%s [%0.3f %.3f %.3f] [%.3f %.3f %.3f]\n",s.name,low.x,low.y,low.z,high.x,high.y,high.z);
        free(palette);
    }
    card_free(&override);source_close(&costume);
    actor_free(&a);card_free(&c);source_close(&src);catalog_free(&db);
    return !ok;
}
