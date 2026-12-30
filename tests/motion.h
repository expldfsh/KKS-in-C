#include "../src/motion.h"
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
        int l=bone(&a,"cf_d_bust01_L"),r=bone(&a,"cf_d_bust01_R");
        if(l>=0 && r>=0){
            float separation=len(sub(position(&a,l),position(&a,r)));
            assert(separation>.025f && separation<.4f);
            if(!i)printf("torso pivot separation=%.4f\n",separation);
        }
        const char *keys[]={"cf_j_head","cf_j_hand_L","cf_j_hand_R","cf_j_foot_L"};
        for(int j=0;j<4;j++){
            V3 pos=column(a.bones[bone(&a,keys[j])].world,3);
            printf("(%.3f %.3f %.3f) ",pos.x,pos.y,pos.z);
            assert(len(pos)<3);
        }
        puts("");
    }
    if(ok){
        for(int k=0;k<a.nb;k++)if(a.bones[k].modified){
            assert(isfinite(len(a.bones[k].pose.s)));
            if(k>=a.base){
                V3 base=a.bones[k].rest.s,adjust=a.bones[k].adjust.s;
                if(a.bones[k].absolute&TARGET_SCALE)base=ONE;
                assert(fabsf(a.bones[k].pose.s.x-base.x*adjust.x*a.bones[k].shape.s.x)<1e-4f);
            }
        }
        Motion m=motion_start(&a);
        motion_update(&a,&m,&clip,0);
        for(int n=0;n<60;n++)motion_update(&a,&m,&clip,1.f/60);
        V3 hands[2];
        for(int i=0;i<2;i++)hands[i]=position(&a,m.limbs[i].end);
        sample(&a,&clip,m.time);
        for(int i=0;i<2;i++)assert(len(sub(hands[i],position(&a,m.limbs[i].end)))<.001f);
    }
    clip_free(&clip);actor_free(&a);card_free(&c);source_close(&src);catalog_free(&db);
    return !ok;
}
