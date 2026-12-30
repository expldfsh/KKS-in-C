#include "mods.h"
static int index_test(const char *root){
    ModIndex index={0};
    for(int i=0;i<2;i++){
        Uint64 t=SDL_GetTicks();
        if(!mod_scan(&index,root,NULL,0))return 1;
        int usable=0,recognized=0;
        for(int j=0;j<index.count;j++){
            usable+=index.items[j].rank!=0;
            recognized+=*index.items[j].guid!=0;
        }
        printf("archives=%d guid=%d compatible=%d parsed=%d reused=%d ms=%llu\n",
            index.count,recognized,usable,index.parsed,index.reused,SDL_GetTicks()-t);
    }
    int result=index.count?0:2;
    mod_free(&index);return result;
}
