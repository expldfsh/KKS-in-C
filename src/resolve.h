#pragma once
#include "mods.h"
#include "texture.h"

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
typedef enum { LIST_OTHER, LIST_NO_ID, LIST_INVALID, LIST_FOUND } ListResult;
ListResult csv_lookup(Bytes csv,int cat,int id,Part *out);
bool csv_match(Bytes csv,int cat,int id,Part *out);
bool empty_face_map(const Part *p);
typedef struct {
    Unity unity;
    void *data;
} Dependency;
typedef struct {
    Archive archive;
    Dependency dependencies[4];
    size_t inspected;
    unsigned next_entry;
    int dependency_count;
    Part part;
    Unity unity;
    void *allocation;
    int matches,method;
    const char *issue;
} Mounted;
Object *linked_object(Mounted *m,Unity *src,Field ref,Unity **owner);
bool mount_part(Mounted *m,const ModIndex *index,const Reference *ref);
bool mounted_png(Mounted *m,Image *image,const char *bundle,const char *name);
bool face_map(Image *out,Unity *u,Mounted *m,const Part *map,int head,bool shadow,int *loose);
void unmount_part(Mounted *m);
bool bundle_resource(Unity *u,void **allocation,Mounted *m,const char *root,const char *ab);
bool named_texture(Image *img,Unity *u,Mounted *m,const char *root,const Part *part,
                   bool mask,int *cross,int *loose);
