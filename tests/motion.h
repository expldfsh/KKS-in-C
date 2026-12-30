#include "clip.h"
static int pose_test(const char *root,const char *path,const char *name){
    Catalog db;
    Card c={0};
    Actor a={0};
    Source src=source_open(path);
    Clip clip={0};
    bool ok=catalog_load(&db,root) && card_read(&c,src.bytes)==CHARACTER &&
        assemble(&a,root,&db,&c,0,NULL) &&
        clip_load(&clip,&a,root,!strncmp(name,"Stand",5)?"custom/custompose.unity3d":"action/animator/00.unity3d",name);
    printf("clip=%d duration=%.3f loop=%d bindings=%d/%d streamed=%d dense=%d constants=%d\n",
        ok,clip.duration,clip.loop,clip.matched,clip.ntracks,clip.streamed,clip.dense,clip.constants);
    if(ok)for(int i=0;i<=4;i++){
        sample(&a,&clip,i*.24999f*clip.duration);
        const char *keys[]={"cf_j_head","cf_j_hand_L","cf_j_hand_R","cf_j_foot_L"};
        for(int j=0;j<4;j++){
            V3 pos=column(a.bones[bone(&a,keys[j])].world,3);
            printf("(%.3f %.3f %.3f) ",pos.x,pos.y,pos.z);
            assert(len(pos)<3);
        }
        puts("");
    }
    clip_free(&clip);actor_free(&a);card_free(&c);source_close(&src);catalog_free(&db);
    return !ok;
}
