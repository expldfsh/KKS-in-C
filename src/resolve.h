#pragma once
#include "mods.h"

typedef struct {
    char guid[256],property[192];
    int cat,slot,local;
} Reference;
typedef struct {
    Reference *refs;
    int count;
} Redirects;
bool redirects_read(Redirects *r,Value info);
const Reference *redirect(const Redirects *r,int cat,int id,int outfit,int accessory);
bool csv_match(Bytes csv,int cat,int id,Part *out);
typedef struct {
    Archive archive;
    Part part;
    Unity unity;
    void *allocation;
    int matches,method;
} Mounted;
bool mount_part(Mounted *m,const ModIndex *index,const Reference *ref);
void unmount_part(Mounted *m);
