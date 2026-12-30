#include "math3.h"
#include <assert.h>
#include <stdio.h>
#include <SDL3/SDL.h>
#include <miniz.h>

int main(int argc, char **argv) {
    TRS bone = {v(1,2,3), axis(v(0,1,0), PI/2), v(1,2,1)};
    Mat world = transform(bone);
    V3 p = point(world,v(1,1,0));
    assert(len(sub(p,v(1,4,2))) < 1e-5f);
    assert(len(sub(point(inverse(world),p),v(1,1,0))) < 1e-5f);
    assert(mz_crc32(0,(void*)"123456789",9) == 0xcbf43926);
    printf("math, CRC and SDL %d OK\n", SDL_GetVersion());
    return 0;
}
