#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

// Bytes is a borrowed view. Copying it creates an independent read cursor
// over the same storage. Closing the underlying Source invalidates all views.
typedef struct { const uint8_t *p; size_t n; } Bytes;
typedef struct { Bytes bytes; void *file, *mapping; } Source;
Source source_open(const char *path);
void source_close(Source *s);
bool safe_path(const char *name);
static inline Bytes slice(Bytes b, size_t at, size_t n) {
    // Validate at first so the range check never needs an overflowing at + n.
    if (!b.p || at>b.n || n>b.n-at) return (Bytes){0};
    return (Bytes){b.p+at,n};
}
static inline Bytes take(Bytes *b,size_t n) {
    Bytes r=slice(*b,0,n);
    *b=slice(*b,n,b->n-n);
    return r;
}
static inline uint64_t read_num(Bytes *b,int n,bool big) {
    Bytes r=take(b,n);
    uint64_t x=0;
    if (r.p) for(int i=0;i<n;i++) x=x*256+r.p[big?i:n-i-1];
    return x;
}
static inline uint32_t u32(Bytes *b){return (uint32_t)read_num(b,4,false);}
static inline uint32_t be32(Bytes *b){return (uint32_t)read_num(b,4,true);}
static inline uint64_t u64(Bytes *b){return read_num(b,8,false);}
static inline bool eq(Bytes s,const char *name) {
    return s.p && s.n==strlen(name) && !memcmp(s.p,name,s.n);
}
static inline bool copy_text(char *out,size_t cap,Bytes s) {
    if (!s.p || s.n>=cap || memchr(s.p,0,s.n)) return false;
    memcpy(out,s.p,s.n);
    out[s.n]=0;
    return true;
}

// MessagePack containers keep a view of their encoded elements. Walking
// a copy of raw lets callers inspect nested data without building a tree.
typedef enum { EMPTY, NUMBER, TEXT, BIN, LIST, MAP, EXT } Kind;
typedef struct {
    Kind kind;
    Bytes raw;
    double number;
    size_t count;
} Value;
Value unpack(Bytes *src);
Value member(Value v,const char *name);
Value item(Value v,size_t i);
int integer(Value v,int fallback);
