#include "mods.h"
#include <SDL3/SDL_main.h>
#undef NDEBUG
#include <assert.h>

int main(int argc,char **argv) {
    Package packs[]={
        {.guid="unit.test",.version="v1.11",.rank=1},
        {.guid="UNIT.test",.version="v1.2",.rank=3},
        {.guid="unit.test",.version="v1.10",.rank=3}
    };
    ModIndex db={.items=packs,.count=3};
    int matches=0;
    assert(package_for(&db,"unit.test",&matches)==packs+2 && matches==3);
    assert(!package_for(&db,"other",&matches) && matches==0);
    SDL_AtomicInt serial={0};
    ModIndex empty={0};
    if(argc>1){
        Archive a;
        if(!archive_open(&a,argv[1]))return 1;
        int n=mz_zip_reader_locate_file(&a.zip,"manifest.xml",NULL,0);
        void *temp=NULL;
        Bytes xml=archive_read(&a,n,1<<20,&temp);
        assert(xml.p && xml.n);
        printf("valid manifest %zu bytes, entries=%u\n",xml.n,mz_zip_reader_get_num_files(&a.zip));
        mz_free(temp);archive_close(&a);
    }
    if(argc>2){
        assert(!mod_scan(&empty,argv[2],&serial,1));
        puts("cancelled before archive read");
    }
    return 0;
}
