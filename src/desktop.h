#pragma once
#include "render.h"
#include <windows.h>

typedef struct {
    HWND hwnd;
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ previous;
    Uint8 *pixels;
    bool hidden,closing;
    Uint64 last;
    SDL_GPUTexture *depth,*msaa;
    int w,h;
} Desktop;

bool desktop_open(Desktop *d,bool hidden);
void desktop_close(Desktop *d,Render *r);
bool desktop_option(Desktop *d,bool topmost);
bool desktop_update(Desktop *d,Render *r,const Actor *a,Camera cam);
