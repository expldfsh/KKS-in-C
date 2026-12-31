#include "gallery.h"

// Keep traces comparable without logging file names, package GUIDs or card text.
static void trace_outfit(int index,int group,int slot,const Card *card,const Actor *a,bool ok){
    Value clothes=card->slots[slot].clothes;
    printf("case=%d/%d/%d ids=%d/%d ok=%d warnings=%d surfaces=%d cross=%d kcox=%d maps=%d/%d springs=%d/%d material=%d/%d reduced=%d retries=%d",index,group,slot,
           piece_id(clothes,0),piece_id(clothes,1),ok,a->missing,a->ns,a->cross_maps,member(card->plugins,"KCOX").kind!=EMPTY,a->body_masks,a->cloth_maps,a->spring_roots,a->spring_edits,a->uv_edits,a->float_edits,a->reduced,a->retries);
    for(const char *p=strchr(a->report,'\n');p;p=strchr(p+1,'\n')){
        const char *issue=strstr(p,"  ");
        if(!issue)continue;
        const char *end=strstr(issue+2,"  ");
        if(end)printf(" [%.*s]",(int)(end-p-1),p+1);
    }
    int shaders[SHADER_OTHER+1]={0},extra[4]={0},edited=0;
    for(int i=0;i<a->ns;i++){
        const Surface *s=&a->surfaces[i];
        shaders[s->shader]++;
        edited+=s->edited;
        for(int j=0;j<4;j++)extra[j]+=s->fx[j].pixels!=NULL;
    }
    printf(" shaders=%d/%d/%d/%d/%d/%d replaced=%d fx=%d/%d/%d/%d shared=%d bytes=%zu ignored=%d\n",
           shaders[SHADER_BASE],shaders[SHADER_HAIR],shaders[SHADER_ALPHA],shaders[SHADER_IBL_ALPHA],
           shaders[SHADER_OPAQUE],shaders[SHADER_OTHER],edited,extra[0],extra[1],extra[2],extra[3],
           a->reused,a->texture_bytes,a->ignored);
    fflush(stdout);
}

// Alpha coverage can pass even when an entire accessory has escaped
// the visible scene. Measure all indexed skinned positions independently.
static bool inspect_bounds(const Actor *a,int index,int slot){
    bool ok=true;
    for(int i=0;i<a->ns;i++){
        const Surface *s=a->surfaces+i;
        const Mesh *mesh=&s->mesh;
        Mat *palette=calloc(mesh->nb,sizeof(Mat));
        if(!palette)return false;
        for(int k=0;k<mesh->nb;k++){
            Binding b=mesh->bones[k];
            palette[k]=mm(a->bones[b.joint].world,b.bind);
        }
        float farthest=0;
        for(int k=0;k<mesh->ni;k++){
            float r=len(deform(mesh->vertices+mesh->indices[k],palette));
            if(!isfinite(r)){farthest=INFINITY;break;}
            farthest=fmaxf(farthest,r);
        }
        if(farthest>4.f){
            printf("outlier=%d/%d kind=%d category=%d accessory=%d distance=%.3f\n",
                   index,slot,s->kind,s->category,s->accessory,farthest);
            ok=false;
        }
        free(palette);
    }
    return ok;
}

static Motion settle_pose(Actor *a,const Clip *c){
    Motion motion=motion_start(a);
    motion.blink=false;
    // Preserve the first-frame fixture for historical material comparisons.
    const float dt=1.f/60;
    for(int i=0;i<120;i++){
        motion.time=-dt;
        motion_update(a,&motion,c,dt);
    }
    return motion;
}
typedef bool (*FrameProbe)(void *state,Actor *actor);
static int batch(const char *root,const char *dir,int per_group,bool all,FrameProbe probe,void *state){
    Gallery files={0}; Catalog db={0};
    if(per_group<1 || !gallery_batch(&files,dir) || !files.count ||
       !catalog_load(&db,root))return 2;
    struct Stats {int total,cards,slots,assembled,motion,complete,head,other,without_top,without_bottom;} groups[10]={0};
    bool trace=SDL_getenv("KKS_BATCH_TRACE")!=NULL;
    mz_ulong sample_crc=0;
    bool geometry=SDL_getenv("KKS_TEST_GEOMETRY")!=NULL;
    const char *mode=SDL_getenv("KKS_TEST_SETTLE");
    bool settle=mode!=NULL,rest=settle && !strcmp(mode,"rest");
    int issues=0,checked=0,settled=0;
    int excluded=0,max_acc=0,total=0,drawn=0,failed=0;
    Uint64 start=SDL_GetTicks();
    for(int i=0;i<files.count;i++){
        Source s=source_open(files.paths[i]);
        Card card;
        if(card_read(&card,s.bytes)!=CHARACTER || card.legacy || integer(member(card.parameter,"sex"),-1)!=1){
            excluded++;goto done;
        }
        int group=SDL_min(card.count,9);
        struct Stats *stats=groups+group;
        stats->total++;
        if(stats->cards>=per_group)goto done;
        stats->cards++;
        sample_crc=mz_crc32(sample_crc,s.bytes.p,s.bytes.n);
        for(int j=0;j<(all?card.count:1);j++){
            Actor a={0};
            int slot=all?j:card.initial;
            max_acc=SDL_max(max_acc,(int)card.slots[slot].accessories.count);
            stats->slots++;total++;
            if(trace){printf("assemble=%d/%d/%d\n",i,group,slot);fflush(stdout);}
            bool ok=assemble(&a,root,&db,&card,slot,NULL);
            if(trace)trace_outfit(i,group,slot,&card,&a,ok);
            if(ok){
                stats->assembled++;
                stats->without_top+=!(a.garments&1);
                stats->without_bottom+=!(a.garments&2);
                if(!a.missing)stats->complete++;
                Clip c={0};
                if(rest || clip_load(&c,&a,root,"custom/custompose.unity3d",settle?"Stand_05_00":"Stand_01_00")){
                    Motion m=motion_start(&a);
                    if(settle){m=settle_pose(&a,rest?NULL:&c);settled++;}
                    else sample(&a,&c,.45f*c.duration);
                    V3 wrist=position(&a,m.limbs[0].end);
                    if(m.limbs[0].end>=0 && len(wrist)>.1f && len(wrist)<5)stats->motion++;
                }
                if(trace){
                    printf("sampled=%d/%d/%d tracks=%d\n",i,group,slot,c.matched);
                    fflush(stdout);
                }
                if(geometry){
                    checked++;
                    if(!inspect_bounds(&a,i,slot))issues++;
                }
                if(probe){
                    if(probe(state,&a))drawn++;
                    else{failed++;printf("drawFailed=%d/%d/%d\n",i,group,slot);}
                }
                clip_free(&c);
            }else if(a.failure==BAD_HEAD)stats->head++;
            else stats->other++;
            actor_free(&a);
            if(trace){printf("released=%d/%d/%d\n",i,group,slot);fflush(stdout);}
        }
done:
        card_free(&card);source_close(&s);
    }
    for(int i=0;i<10;i++){
        struct Stats g=groups[i];
        if(g.total)printf("group=%d eligible=%d selected=%d slots=%d assembled=%d sampled=%d noWarnings=%d head=%d other=%d noOuterTop=%d noOuterBottom=%d\n",
            i,g.total,g.cards,g.slots,g.assembled,g.motion,g.complete,g.head,g.other,g.without_top,g.without_bottom);
    }
    printf("totalPNG=%d excluded=%d maxAccessories=%d sample=%08lx ms=%llu\n",files.count,excluded,max_acc,sample_crc,SDL_GetTicks()-start);
    catalog_free(&db);gallery_free(&files);
    if(geometry)printf("checked=%d outlierSlots=%d\n",checked,issues);
    if(settle)printf("settled=%d expected=%d\n",settled,total);
    if(probe)printf("gpu=%d failed=%d\n",drawn,failed);
    return total && !failed && !issues && (!settle || settled==total)?0:2;
}
