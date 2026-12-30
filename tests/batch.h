#include "gallery.h"

static int batch(const char *root,const char *dir,int per_group,bool all){
    Gallery files={0}; Catalog db={0};
    if(per_group<1 || !gallery_scan(&files,dir,false,false,NULL) || !files.count ||
       !catalog_load(&db,root))return 2;
    struct Stats {int total,cards,slots,assembled,motion,complete,incomplete,head,other,both,top,bottom;} groups[10]={0};
    int excluded=0,max_acc=0,total=0;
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
        for(int j=0;j<(all?card.count:1);j++){
            Actor a={0};
            int slot=all?j:card.initial;
            max_acc=SDL_max(max_acc,(int)card.slots[slot].accessories.count);
            stats->slots++;total++;
            if(assemble(&a,root,&db,&card,slot,NULL)){
                stats->assembled++;
                if(!a.missing)stats->complete++;
                Clip c={0};
                if(clip_load(&c,&a,root,"custom/custompose.unity3d","Stand_01_00")){
                    sample(&a,&c,.45f*c.duration);
                    Motion m=motion_start(&a);
                    V3 wrist=position(&a,m.grip[0].end);
                    if(m.grip[0].end>=0 && len(wrist)>.1f && len(wrist)<5)stats->motion++;
                }
                clip_free(&c);
            }else if(strstr(a.report,"无可用") || strstr(a.report,"未设置外层上装")){
                stats->incomplete++;
                int top=piece_id(card.slots[slot].clothes,0);
                int bottom=piece_id(card.slots[slot].clothes,1);
                if(top==0 && bottom==0)stats->both++;
                else if(top==0)stats->top++;
                else if(bottom==0)stats->bottom++;
            }
            else if(strstr(a.report,"\n100/"))stats->head++;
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
    printf("totalPNG=%d excluded=%d maxAccessories=%d ms=%llu\n",files.count,excluded,max_acc,SDL_GetTicks()-start);
    catalog_free(&db);gallery_free(&files);
    return total?0:2;
}
