#pragma once
#include "render.h"

enum { MENU_W=286,MENU_TOP=52,MENU_ROW=36,MENU_BACK=-2 };
typedef struct {
    wchar_t label[80];
    int command;
    bool on,branch;
} MenuEntry;
typedef struct {
    MenuEntry *rows;
    const wchar_t *title;
    int page,parent,count,capacity,scroll,visible,hover;
    int x,y,h,wnd_w,wnd_h,anchor_x,anchor_y;
    int grab_x,grab_y;
    bool dirty,drag,moving;
} Menu;

void menu_page(Menu *m,int page,int parent,const wchar_t *title);
void menu_add(Menu *m,int command,const wchar_t *label,bool on,bool branch);
void menu_draw(Menu *m,Render *r,int width,int height);
bool menu_contains(const Menu *m,float x,float y);
int menu_input(Menu *m,const SDL_Event *e);
void menu_close(Menu *m,Render *r);
