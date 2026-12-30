#include "math3.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <SDL3/SDL.h>
#include <miniz.h>
#include "data.h"
#include "cards.h"
#include <SDL3/SDL_main.h>

static void data_test(void) {
    const uint8_t dict[]={0x81,0xa1,'a',0x93,0xd1,255,253,0xca,63,0,0,0,0xc4,1,'b'};
    Bytes s={dict,sizeof(dict)};
    Value a=member(unpack(&s),"a");
    assert(s.p && !s.n && a.count==3);
    assert(integer(item(a,0),0)==-3 && item(a,1).number==0.5 && eq(item(a,2).raw,"b"));
    for(size_t i=0;i<sizeof(dict);i++){
        s=(Bytes){dict,i};
        unpack(&s);
        assert(!s.p);
    }
    uint8_t nest[55];
    memset(nest,0x91,sizeof(nest));
    s=(Bytes){nest,sizeof(nest)};
    unpack(&s);
    assert(!s.p && !slice((Bytes){dict,2},SIZE_MAX,1).p);
    assert(safe_path("a/b.c") && !safe_path("a/../b") && !safe_path("a/.. /b"));
}

int main(int argc, char **argv) {
    if(argc==3 && !strcmp(argv[1],"inspect"))return inspect(argv[2]);
    card_test();
    data_test();
    TRS bone = {v(1,2,3), axis(v(0,1,0), PI/2), v(1,2,1)};
    Mat world = transform(bone);
    V3 p = point(world,v(1,1,0));
    assert(len(sub(p,v(1,4,2))) < 1e-5f);
    assert(len(sub(point(inverse(world),p),v(1,1,0))) < 1e-5f);
    assert(mz_crc32(0,(void*)"123456789",9) == 0xcbf43926);
    printf("math, CRC and SDL %d OK\n", SDL_GetVersion());
    return 0;
}
