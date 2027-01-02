#include "actor.h"
static int actor_test(const char *root,const char *path,int slot,const char *trial){
    Catalog db={0};
    Source costume=trial?source_open(trial):(Source){0};
    Card outfit={0};
    Card c={0};
    Actor a={0};
    Source src=source_open(path);
    bool ok=catalog_load(&db,root) && card_read(&c,src.bytes)==CHARACTER &&
        (!trial || card_read(&outfit,costume.bytes)==CLOTHES) &&
        assemble_job(&a,root,&db,&c,slot,trial?&outfit:NULL,(Wear){0},NULL,0);
    printf("ok=%d slot=%d bones=%d surfaces=%d v=%d i=%d overlays=%d kcox=%d/%d loose=%d cross=%d springs=%d/%d edits=%d uv=%d floats=%d shapeRows=%d custom=%d modifiers=%d ignored=%d reduced=%d conflicts=%d layers=%03x missing=%d%s\n",ok,slot,a.nb,a.ns,a.nv,a.ni,a.overlays,a.body_masks,a.cloth_maps,a.loose,a.cross_maps,a.spring_roots,a.spring_edits,a.edited,a.uv_edits,a.float_edits,a.shape_rows,a.custom,a.modifiers,a.ignored,a.reduced,a.conflicts,a.garments,a.missing,a.report);
    printf("textureBytes=%zu shared=%d budget=%zu\n",a.texture_bytes,a.reused,a.texture_limit);
    int copies=0,groups=0;
    for(int i=0;i<a.ns;i++){
        copies+=a.surfaces[i].copy;
        groups+=!strcmp(a.surfaces[i].name,"cf_O_face");
    }
    printf("headRig=%d faceGroups=%d eyeRig=%d baseGaze=%.4f/%.4f/%.4f opening=%.3f/%.3f brow=%.3f\n",
        bone(&a,"p_cf_head_bone")>=0,groups,a.eyes.distance>0,a.eye_look.x,a.eye_look.y,a.eye_look.z,
        1-a.eyelids[0],1-a.eyelids[1],1-a.brow);
    printf("restLids=%f blinkMeshes=%d materialCopies=%d hairPivots=%d\n",a.rest_lids,a.blink_meshes,copies,a.hair_pivots);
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
        if(s.kind==HAIR)printf("hair=%d root=%.3f/%.3f/%.3f tip=%.3f/%.3f/%.3f\n",i,s.colors[1].x,s.colors[1].y,s.colors[1].z,s.colors[2].x,s.colors[2].y,s.colors[2].z);
        int weighted=0,tangents=0;
        for(int k=0;k<m.nv;k++){
            Vertex *p=m.vertices+k;
            weighted+=p->weights[1]>0;
            tangents+=fabsf(p->tangent.w)>.5f;
        }
        printf("part=%d kind=%d mesh=%d/%d bindings=%d weighted=%d tangents=%d shader=%d edited=%d color=%.3f/%.3f/%.3f alpha=%.3f gloss=%.3f metallic=%.3f rim=%.3f\n",
            i,s.kind,m.nv,m.ni/3,m.nb,weighted,tangents,s.shader,s.edited,s.colors[0].x,s.colors[0].y,s.colors[0].z,s.opacity,s.gloss,s.metallic,s.rim);
        if(s.native_cloth){
            assert(s.kind==CLOTH && s.dual_ramp && !s.knit.enabled && !s.cap.uts);
            printf("cloth=%d spec=%.3f/%.3f/%.3f selector=%.3f/%.3f shadow=%.3f/%.3f maps=%d/%d/%d/%d\n",
                i,s.specular_power,s.spec_alpha,s.spec_height,s.detail_strength,s.detail_line,
                s.shadow_extend,s.shadow_edge,!!s.fx[FX_NORMAL].pixels,!!s.fx[FX_DETAIL].pixels,
                !!s.fx[FX_CAP_MASK].pixels,!!s.fx[FX_RAMP].pixels);
        }
        for(int k=0;k<3;k++)if(s.prints[k].id){
            DyePattern p=s.prints[k];
            printf("print=%d/%d id=%d repeat=%.3f/%.3f strength=%.3f\n",i,k,p.id,p.uv.x,p.uv.y,p.ink.w);
        }
        for(int k=0;k<MAP_COUNT;k++){
            Image *img=surface_map(&s,k);
            if(img->pixels)printf("map=%d/%d source=%dx%d actual=%dx%d users=%d embedded=%d\n",
                i,k,img->ref?img->ref->w:img->w,img->ref?img->ref->h:img->h,
                img->w,img->h,img->ref?img->ref->users:1,img->ref && img->ref->key!=0);
        }
        printf("%dx%d fmt%d mask%d shader=%d ",s.tex.w,s.tex.h,s.tex.format,s.mask.format,s.shader);
        printf("%s [%0.3f %.3f %.3f] [%.3f %.3f %.3f]\n",s.name,low.x,low.y,low.z,high.x,high.y,high.z);
        free(palette);
    }
    actor_free(&a);card_free(&c);source_close(&src);catalog_free(&db);
    card_free(&outfit);source_close(&costume);
    return !ok;
}
