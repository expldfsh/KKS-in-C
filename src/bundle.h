#pragma once
#include "data.h"
typedef struct {
    size_t start,offset;
    uint32_t size,packed,codec;
    bool ready;
} Block;
typedef struct { Bytes name; size_t offset,size; unsigned flags; } Entry;
typedef struct {
    Bytes file;
    Block *blocks;
    Entry *entries;
    uint8_t *space;
    size_t length,decoded;
    int count,files;
} Bundle;

bool lz4_read(Bytes src,uint8_t *out,size_t size);
bool lzma_block(Bytes src,uint8_t *out,size_t size);
bool bundle_open(Bundle *u, Bytes file);
Bytes bundle_get(Bundle *u,int entry,size_t offset,size_t n);
void bundle_close(Bundle *u);
Bytes zstring(Bytes *b);
