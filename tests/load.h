#include "loader.h"
static Candidate *finish_load(Loader *l) {
    Uint64 deadline=SDL_GetTicks()+30000;
    while(busy(l) && SDL_GetTicks()<deadline){
        Candidate *c=poll_result(l);
        if(c)return c;
        SDL_Delay(2);
    }
    return NULL;
}
static int load_test(const char *root,const char *path,int cycles){
    Loader l={0};
    assert(valid_root(root) && !valid_root("missing"));
    assert(request(&l,root,path,-1,NULL));
    Candidate *active=finish_load(&l);
    assert(active && !active->error);
    for(int n=0;n<cycles;n++){
        assert(request(&l,root,path,1,NULL));
        assert(request(&l,root,path,2,NULL));
        assert(request(&l,root,path,n%3,NULL));
        Candidate *next=finish_load(&l);
        assert(next && !next->error && next->actor.slot==n%3);
        candidate_free(active);active=next;
    }
    request(&l,root,path,9999,NULL);
    Candidate *bad=finish_load(&l);
    assert(bad && bad->error && active->actor.ns);
    candidate_free(bad);
    request(&l,root,path,0,NULL);
    loader_cancel(&l,true);
    assert(!busy(&l));
    candidate_free(active);
    printf("%d latest-choice swaps, invalid slot, shutdown OK\n",cycles);
    return 0;
}
