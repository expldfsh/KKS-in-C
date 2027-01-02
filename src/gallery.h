#pragma once
#include "library.h"

enum { PAGE_SIZE=8 };
typedef struct {
    char **paths;
    int *matches;
    int count,capacity,found,page,folders;
    size_t root_length;
    bool limited,outfit,defaults;
    char filter[160];
    char *dir;
} Gallery;

void gallery_free(Gallery *g);
void gallery_prioritize(Gallery *g,const char *recent);
bool gallery_batch(Gallery *g,const char *dir);
bool gallery_folder(const Gallery *g,int cell);
bool gallery_enter(Gallery *g,int cell);
bool gallery_up(Gallery *g);
bool gallery_refresh(Gallery *g);
bool gallery_scan(Gallery *g,const char *dir,bool outfit,bool defaults,const char *recent);
void gallery_filter(Gallery *g,const char *text);
void gallery_page(Gallery *g,int delta);
const char *gallery_path(const Gallery *g,int cell);
int gallery_hit(int x,int y);
