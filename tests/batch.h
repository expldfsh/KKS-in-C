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
    puts("");fflush(stdout);
}

typedef bool (*FrameProbe)(void *state,Actor *actor);
static int batch(const char *root,const char *dir,int per_group,bool all,FrameProbe probe,void *state){
    Gallery files={0}; Catalog db={0};
    if(per_group<1 || !gallery_batch(&files,dir) || !files.count ||
       !catalog_load(&db,root))return 2;
    struct Stats {int total,cards,slots,assembled,motion,complete,incomplete,head,other,both,top,bottom;} groups[10]={0};
    bool trace=SDL_getenv("KKS_BATCH_TRACE")!=NULL;
    mz_ulong sample_crc=0;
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
            bool ok=assemble(&a,root,&db,&card,slot,NULL);
            if(trace)trace_outfit(i,group,slot,&card,&a,ok);
            if(ok){
                stats->assembled++;
                if(!a.missing)stats->complete++;
                Clip c={0};
                if(clip_load(&c,&a,root,"custom/custompose.unity3d","Stand_01_00")){
                    sample(&a,&c,.45f*c.duration);
                    Motion m=motion_start(&a);
                    V3 wrist=position(&a,m.grip[0].end);
                    if(m.grip[0].end>=0 && len(wrist)>.1f && len(wrist)<5)stats->motion++;
                }
                if(probe){
                    if(probe(state,&a))drawn++;
                    else{failed++;printf("drawFailed=%d/%d/%d\n",i,group,slot);}
                }
                clip_free(&c);
            }else if(a.failure==EMPTY_TOP || a.failure==BAD_TOP || a.failure==BAD_BOTTOM || a.failure==EMPTY_BOTTOM){
                stats->incomplete++;
                int top=piece_id(card.slots[slot].clothes,0);
                int bottom=piece_id(card.slots[slot].clothes,1);
                if(top==0 && bottom==0)stats->both++;
                else if(top==0)stats->top++;
                else if(bottom==0)stats->bottom++;
            }
            else if(a.failure==BAD_HEAD)stats->head++;
            else stats->other++;
            actor_free(&a);
        }
done:
        card_free(&card);source_close(&s);
    }
    for(int i=0;i<10;i++){
        struct Stats g=groups[i];
        if(g.total)printf("group=%d eligible=%d selected=%d slots=%d assembled=%d sampled=%d noWarnings=%d blockedOutfit=%d head=%d other=%d blockedIDs(bothZero/topZero/bottomZero/bothSet)=%d/%d/%d/%d\n",
            i,g.total,g.cards,g.slots,g.assembled,g.motion,g.complete,g.incomplete,g.head,g.other,
            g.both,g.top,g.bottom,g.incomplete-g.both-g.top-g.bottom);
    }
    printf("totalPNG=%d excluded=%d maxAccessories=%d sample=%08lx ms=%llu\n",files.count,excluded,max_acc,sample_crc,SDL_GetTicks()-start);
    catalog_free(&db);gallery_free(&files);
    if(probe)printf("gpu=%d failed=%d\n",drawn,failed);
    return total && !failed?0:2;
}
