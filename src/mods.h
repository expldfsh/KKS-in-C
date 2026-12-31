#pragma once
#include "catalog.h"
#include <miniz.h>
#include <SDL3/SDL.h>

enum { MOD_PENDING=-1 };
typedef struct {
    char *path;
    char guid[256],version[64];
    uint64_t size,stamp;
    int rank;
} Package;
typedef struct {
    Package *items;
    int count,capacity,parsed,reused;
    char *root;
} ModIndex;
typedef struct {
    Source file;
    mz_zip_archive zip;
} Archive;

void mod_manifest(Package *p,const char *xml);
bool mod_cached(ModIndex *index,const char *root,SDL_AtomicInt *serial,int expected);
bool mod_scan(ModIndex *index,const char *root,SDL_AtomicInt *serial,int expected);
void mod_free(ModIndex *index);
const Package *package_for(const ModIndex *index,const char *guid,int *matches);
bool archive_open(Archive *a,const char *path);
void archive_close(Archive *a);
Bytes archive_read(Archive *a,int index,size_t limit,void **allocation);
