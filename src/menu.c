// Layout and palette adapted from ZZZ-in-C src/ui/menu.c (Apache-2.0).
// The picker adapts src/ui/color_panel.c from the same project to 24-bit RGB.
// KKS-in-C uses its own event dispatch, page contents and cached GPU surface.
#include "menu.h"
#include <windows.h>
#define AQUA RGB(112,239,212)
#define TEXT_INK RGB(245,248,252)
#define SOFT RGB(173,183,200)
#define INK_BG RGB(20,23,37)
#define HOVER_BG RGB(52,60,80)

void menu_close(Menu *m,Render *r){
    free(m->rows);*m=(Menu){0};
    if(r->overlay)render_overlay(r,(Image){0},(SDL_FRect){0});
}
void menu_page(Menu *m,int page,int parent,const wchar_t *title){
    if(m->page!=page){m->scroll=0;m->hover=-1;}
    m->title=title;m->page=page;m->parent=parent;
    m->count=0;m->dirty=true;menu_release(m);m->color=NULL;
}
void menu_add(Menu *m,int command,const wchar_t *label,bool on,bool branch){
    if(m->count==m->capacity){
        int cap=m->capacity?m->capacity*2:24;
        MenuEntry *next=realloc(m->rows,cap*sizeof(MenuEntry));
        if(!next)return;
        m->rows=next;m->capacity=cap;
    }
    MenuEntry *row=m->rows+m->count++;
    *row=(MenuEntry){.command=command,.on=on,.branch=branch};
    SDL_wcslcpy(row->label,label,SDL_arraysize(row->label));
}
enum { SLIDE_LEFT=92,SLIDE_RIGHT=208 };
void menu_slider(Menu *m,const wchar_t *label,float *value,float min,float max,float scale,const wchar_t *suffix){
    int i=m->count;
    menu_add(m,0,label,false,false);
    if(i==m->count)return;
    MenuEntry *row=m->rows+i;
    row->value=value;row->min=min;row->max=max;row->scale=scale;row->suffix=suffix;
}
bool menu_dragging(const Menu *m){
    return m->drag || m->moving || m->slider || m->picker;
}
void menu_release(Menu *m){
    if(menu_dragging(m))m->dirty=true;
    m->drag=m->moving=false;m->slider=m->picker=0;
}
static void slide(Menu *m,float x){
    MenuEntry *r=m->rows+m->slider-1;
    float t=clampf((x-m->x-SLIDE_LEFT)/(SLIDE_RIGHT-SLIDE_LEFT),0,1);
    *r->value=roundf(mixf(r->min,r->max,t)*r->scale)/r->scale;
    m->dirty=true;
}
static void rect(HDC dc,int x,int y,int w,int h,int radius,COLORREF c){
    HBRUSH brush=CreateSolidBrush(c);
    HGDIOBJ old=SelectObject(dc,brush);
    RoundRect(dc,2*x,2*y,2*(x+w)+1,2*(y+h)+1,radius*4,radius*4);
    SelectObject(dc,old);DeleteObject(brush);
}
static void label(HDC dc,int x,int y,int w,int size,COLORREF c,const wchar_t *s){
    HFONT font=CreateFontW(-size*2,0,0,0,size>15?600:400,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    HGDIOBJ old=SelectObject(dc,font);
    RECT r={2*x,2*y-32,2*(x+w),2*y+32};
    SetTextColor(dc,c);
    DrawTextW(dc,s,-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old);DeleteObject(font);
}
static void arrow(HDC dc,int x,int y,int dir,COLORREF c){
    POINT points[]={{2*x,2*y},{2*x-12*dir,2*y-11},{2*x-12*dir,2*y+11}};
    HBRUSH b=CreateSolidBrush(c);HGDIOBJ old=SelectObject(dc,b);
    Polygon(dc,points,3);
    SelectObject(dc,old);DeleteObject(b);
}
// Adapted from ZZZ-in-C src/ui/color_panel.c (Apache-2.0). Use 24-bit
// RGB and draw gradients into the same 2x DIB as the menu text.
enum { PICK_X=16,PICK_W=254,PICK_Y=62,PICK_H=130,HUE_Y=215,RED_Y=250,RGB_GAP=32,
       RGB_X=81,RGB_W=155,SV_BAR=1,HUE_BAR,RGB_BAR };
static uint32_t hsv_rgb(V3 hsv){
    const uint32_t stops[]={0xff0000,0xffff00,0x00ff00,0x00ffff,0x0000ff,0xff00ff,0xff0000};
    int sector=(int)fminf(hsv.x,5);
    uint32_t result=0;
    for(int shift=0;shift<=16;shift+=8){
        float a=(stops[sector]>>shift)&255,b=(stops[sector+1]>>shift)&255;
        float value=mixf(255,mixf(a,b,hsv.x-sector),hsv.y)*hsv.z;
        result|=(uint32_t)roundf(value)<<shift;
    }
    return result;
}
static void sync_rgb(Menu *m){
    uint32_t c=*m->color;
    float r=c>>16,g=(c>>8)&255,b=c&255;
    float peak=fmaxf(r,fmaxf(g,b)),d=peak-fminf(r,fminf(g,b));
    // Keep the last hue through white, gray and black.
    if(d>0){
        float h=peak==r?(g-b)/d:peak==g?2+(b-r)/d:4+(r-g)/d;
        m->hsv.x=h<0?h+6:h;
    }
    m->hsv.y=peak?d/peak:0;m->hsv.z=peak/255;
}
void menu_color(Menu *m,uint32_t *color){
    m->color=color;
    sync_rgb(m);
}
static void pick_color(Menu *m,float x,float y){
    int step=0;
    if(!m->picker){
        if(x<8 || x>MENU_W-8 || y<PICK_Y-6)return;
        if(y>=337){
            if(y>369 || x<PICK_X || x>PICK_X+PICK_W)return;
            *m->color=DEFAULT_BACKGROUND;sync_rgb(m);m->dirty=true;
            return;
        }
        if(y<=PICK_Y+PICK_H+6)m->picker=SV_BAR;
        else if(y<HUE_Y+17)m->picker=HUE_BAR;
        else if(y>=RED_Y-RGB_GAP/2 && y<RED_Y+3*RGB_GAP-RGB_GAP/2){
            if(x<50)return;
            m->picker=RGB_BAR+(int)((y-RED_Y+RGB_GAP/2)/RGB_GAP);
            if(x<RGB_X-7)step=-1;
            if(x>RGB_X+RGB_W+7)step=1;
        }else return;
    }
    if(m->picker==SV_BAR){
        m->hsv.y=clampf((x-PICK_X)/PICK_W,0,1);
        m->hsv.z=1-clampf((y-PICK_Y)/PICK_H,0,1);
        *m->color=hsv_rgb(m->hsv);
    }else if(m->picker==HUE_BAR){
        m->hsv.x=6*clampf((x-PICK_X)/PICK_W,0,1);
        *m->color=hsv_rgb(m->hsv);
    }else{
        int shift=16-8*(m->picker-RGB_BAR);
        float val=step?(float)((*m->color>>shift)&255)+step:roundf(255*(x-RGB_X)/RGB_W);
        *m->color=(*m->color&~(255u<<shift))|((uint32_t)clampf(val,0,255)<<shift);
        sync_rgb(m);
        if(step)m->picker=0;
    }
    m->dirty=true;
}
static void marker(HDC dc,int x,int y){
    rect(dc,x-7,y-7,14,14,7,INK_BG);
    rect(dc,x-5,y-5,10,10,5,RGB(255,255,255));
    rect(dc,x-3,y-3,6,6,3,INK_BG);
}
static void paint_color(Menu *m,HDC dc,uint32_t *pixels,int pitch,bool english){
    wchar_t buf[24];
    uint32_t c=*m->color;
    V3 hsv=m->hsv;
    rect(dc,157,16,19,19,5,RGB(c>>16,(c>>8)&255,c&255));
    swprintf(buf,24,L"#%06X",c);
    label(dc,184,25,92,15,TEXT_INK,buf);
    GdiFlush();
    for(int x=0;x<2*PICK_W;x++){
        float t=(float)x/(2*PICK_W-1);
        uint32_t hue=hsv_rgb(v(6*t,1,1));
        for(int y=-16;y<16;y++)pixels[(2*HUE_Y+y)*pitch+2*PICK_X+x]=hue;
        uint32_t top=hsv_rgb(v(hsv.x,t,1));
        for(int y=0;y<2*PICK_H;y++){
            float value=1-(float)y/(2*PICK_H-1);
            uint32_t shade=0;
            for(int k=0;k<=16;k+=8)shade|=(uint32_t)roundf(((top>>k)&255)*value)<<k;
            pixels[(2*PICK_Y+y)*pitch+2*PICK_X+x]=shade;
        }
    }
    for(int i=0;i<3;i++){
        int shift=16-8*i,cy=RED_Y+i*RGB_GAP;
        for(int x=0;x<2*RGB_W;x++){
            uint32_t channel=255u*x/(2*RGB_W-1);
            uint32_t color=(c&~(255u<<shift))|(channel<<shift);
            for(int y=-10;y<10;y++)pixels[(2*cy+y)*pitch+2*RGB_X+x]=color;
        }
    }
    marker(dc,PICK_X+(int)roundf(hsv.y*PICK_W),PICK_Y+(int)roundf((1-hsv.z)*PICK_H));
    marker(dc,PICK_X+(int)roundf(hsv.x*PICK_W/6),HUE_Y);
    for(int i=0;i<3;i++){
        int value=(c>>(16-i*8))&255,cy=RED_Y+i*RGB_GAP;
        swprintf(buf,24,L"%lc %3d",L"RGB"[i],value);
        label(dc,PICK_X,cy,46,13,TEXT_INK,buf);
        label(dc,59,cy,17,16,AQUA,L"−");
        marker(dc,RGB_X+RGB_W*value/255,cy);
        label(dc,250,cy,20,16,AQUA,L"+");
    }
    rect(dc,PICK_X,337,PICK_W,32,9,HOVER_BG);
    label(dc,english?125:115,353,80,14,TEXT_INK,english?L"Reset":L"恢复默认");
}
static int thumb(const Menu *m){
    return SDL_max(20,MENU_ROW*m->visible*m->visible/m->count);
}
static void paint(Menu *m,HDC dc){
    rect(dc,2,5,MENU_W,m->h,17,RGB(17,21,35));
    rect(dc,0,0,MENU_W,m->h,16,INK_BG);
    if(m->parent)arrow(dc,16,25,-1,AQUA);
    else rect(dc,17,17,7,17,3,AQUA);
    label(dc,34,25,m->color?121:185,17,TEXT_INK,m->title);
    if(m->count>m->visible){
        wchar_t pos[40];
        swprintf(pos,40,L"%d / %d",m->scroll+m->visible,m->count);
        label(dc,207,26,70,12,SOFT,pos);
    }
    rect(dc,17,48,MENU_W-34,1,0,RGB(50,55,69));
    for(int j=0;j<m->visible;j++){
        int i=j+m->scroll,top=MENU_TOP+j*MENU_ROW;
        MenuEntry *row=m->rows+i;
        if(i==m->hover || row->on)rect(dc,8,top+1,MENU_W-16,34,8,i==m->hover?HOVER_BG:RGB(27,39,50));
        if(row->value){
            wchar_t value[24];
            swprintf(value,24,L"%d%ls",(int)roundf(*row->value*row->scale),row->suffix);
            float t=clampf((*row->value-row->min)/(row->max-row->min),0,1);
            int x=SLIDE_LEFT+(int)roundf(t*(SLIDE_RIGHT-SLIDE_LEFT));
            label(dc,19,top+17,68,14,TEXT_INK,row->label);
            rect(dc,SLIDE_LEFT,top+16,SLIDE_RIGHT-SLIDE_LEFT,4,2,RGB(70,82,102));
            if(x>SLIDE_LEFT)rect(dc,SLIDE_LEFT,top+16,x-SLIDE_LEFT,4,2,AQUA);
            rect(dc,x-6,top+12,12,12,6,AQUA);
            label(dc,225,top+17,52,14,AQUA,value);
            continue;
        }
        label(dc,19,top+17,231,15,row->on?AQUA:TEXT_INK,row->label);
        if(row->branch)arrow(dc,264,top+18,1,SOFT);
        else if(row->on)rect(dc,256,top+14,8,8,4,AQUA);
    }
    if(m->count>m->visible){
        int size=thumb(m),h=MENU_ROW*m->visible;
        int top=MENU_TOP+(h-size)*m->scroll/(m->count-m->visible);
        rect(dc,MENU_W-8,top,4,size,2,m->drag?AQUA:SOFT);
    }
}
void menu_draw(Menu *m,Render *r,int width,int height){
    if(!m->page || width<=0 || height<=0 || (!m->dirty && width==m->wnd_w && height==m->wnd_h))return;
    m->wnd_w=width;m->wnd_h=height;
    m->visible=SDL_min(m->count,SDL_clamp((height-MENU_TOP-30)/MENU_ROW,1,64));
    m->scroll=SDL_clamp(m->scroll,0,m->count-m->visible);
    if(m->hover>=m->count)m->hover=-1;
    m->h=m->color?379:MENU_TOP+MENU_ROW*m->visible+10;
    m->x=SDL_clamp(m->anchor_x,10,SDL_max(10,width-MENU_W-10));
    m->y=SDL_clamp(m->anchor_y,10,SDL_max(10,height-m->h-10));
    int w=2*(MENU_W+3),h=2*(m->h+6);
    HDC dc=CreateCompatibleDC(NULL);
    void *data=NULL;
    BITMAPINFO bi={.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB}};
    HBITMAP bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,NULL,0);
    if(!bmp || !data){if(bmp)DeleteObject(bmp);DeleteDC(dc);return;}
    memset(data,0,w*h*4);
    HGDIOBJ old=SelectObject(dc,bmp);
    SelectObject(dc,GetStockObject(NULL_PEN));
    SetBkMode(dc,TRANSPARENT);
    paint(m,dc);
    if(m->color)paint_color(m,dc,data,w,r->english);
    GdiFlush();
    uint8_t *p=data;
    for(int i=0;i<w*h;i++,p+=4){
        uint8_t b=p[0];p[0]=p[2];p[2]=b;
        // Zero RGB outside the rounded panel is transparent. True black
        // in the swatch, gray ramp or RGB tracks is fully opaque.
        if(m->color && i%w>=16 && i%w<2*(MENU_W-8) && i/w>=32 && i/w<2*(m->h-16)){
            p[3]=255;continue;
        }
        p[3]=!p[0]&&!p[1]&&!b?0:p[0]==17&&p[1]==21&&b==35?50:p[0]==20&&p[1]==23&&b==37?247:255;
    }
    SDL_FRect region={(float)m->x/width,(float)m->y/height,w/(2.f*width),h/(2.f*height)};
    render_overlay(r,(Image){w,h,4,w*h*4,data},region);
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    m->dirty=!r->overlay;
}
bool menu_contains(const Menu *m,float x,float y){
    return m->page && x>=m->x && x<m->x+MENU_W && y>=m->y && y<m->y+m->h;
}
static int hit(Menu *m,float x,float y){
    float dy=y-m->y-MENU_TOP;
    if(x<m->x || x>=m->x+MENU_W || dy<0 || dy>=m->visible*MENU_ROW)return -1;
    return (int)(dy/MENU_ROW)+m->scroll;
}
static void scroll(Menu *m,float y){
    int range=m->visible*MENU_ROW-thumb(m);
    float pos=(y-m->y-MENU_TOP-thumb(m)*.5f)/SDL_max(1,range);
    m->scroll=(int)roundf(clampf(pos,0,1)*(m->count-m->visible));
    m->hover=-1;m->dirty=true;
}
int menu_input(Menu *m,const SDL_Event *e){
    int last=m->count-m->visible;
    switch(e->type){
    case SDL_EVENT_MOUSE_MOTION:{
        if(m->picker){pick_color(m,e->motion.x-m->x,e->motion.y-m->y);break;}
        if(m->slider){slide(m,e->motion.x);break;}
        if(m->moving){
            m->anchor_x=(int)e->motion.x-m->grab_x;
            m->anchor_y=(int)e->motion.y-m->grab_y;
            m->dirty=true;break;
        }
        if(m->drag && last>0){scroll(m,e->motion.y);break;}
        int i=hit(m,e->motion.x,e->motion.y);
        if(i!=m->hover){m->hover=i;m->dirty=true;}
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        m->scroll=SDL_clamp(m->scroll-(int)roundf(e->wheel.y*3),0,last);
        m->hover=-1;m->dirty=true;break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if(e->button.button==SDL_BUTTON_LEFT){
            if(m->picker)pick_color(m,e->button.x-m->x,e->button.y-m->y);
            if(m->slider)slide(m,e->button.x);
            menu_release(m);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:{
        int x=(int)e->button.x-m->x,y=(int)e->button.y-m->y;
        if(e->button.button!=SDL_BUTTON_LEFT || !menu_contains(m,e->button.x,e->button.y))break;
        if(y<MENU_TOP){
            if(m->parent && x<48)return MENU_BACK;
            m->moving=true;m->grab_x=x;m->grab_y=y;break;
        }
        if(m->color){pick_color(m,e->button.x-m->x,e->button.y-m->y);break;}
        if(last && x>MENU_W-15){m->drag=true;scroll(m,e->button.y);break;}
        int i=hit(m,e->button.x,e->button.y);
        if(i>=0 && m->rows[i].value){
            if(x>=SLIDE_LEFT-10 && x<=SLIDE_RIGHT+10){m->slider=i+1;slide(m,e->button.x);}
        }else if(i>=0)return m->rows[i].command;
        break;
    }
    case SDL_EVENT_KEY_DOWN:{
        SDL_Keycode key=e->key.key;
        if(key==SDLK_LEFT && m->parent)return MENU_BACK;
        if(!m->count)break;
        if(key==SDLK_DOWN || key==SDLK_UP){
            int i=m->hover<0?m->scroll:(m->hover+(key==SDLK_DOWN?1:m->count-1))%m->count;
            m->hover=i;m->dirty=true;
            m->scroll=SDL_clamp(m->scroll,i-m->visible+1,i);
        }else if(m->hover>=0 && (key==SDLK_RETURN || (key==SDLK_RIGHT && m->rows[m->hover].branch)))
            return m->rows[m->hover].command;
        break;
    }
    }
    return 0;
}
