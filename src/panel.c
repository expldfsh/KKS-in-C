#include "render.h"
#include <windows.h>
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#include <stb_image.h>

static void box(HDC dc,int x,int y,int w,int h,int r,COLORREF color){
    HBRUSH b=CreateSolidBrush(color);
    HGDIOBJ old=SelectObject(dc,b);
    RoundRect(dc,x,y,x+w,y+h,r,r);
    SelectObject(dc,old);DeleteObject(b);
}
static void caption(HDC dc,int x,int width,int y,int size,int weight,COLORREF color,const wchar_t *text){
    HFONT font=CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    HGDIOBJ old=SelectObject(dc,font);
    RECT rect={x,y,x+width,y+size*2};
    SetTextColor(dc,color);
    DrawTextW(dc,text,-1,&rect,DT_CENTER|DT_TOP|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old);DeleteObject(font);
}
static void label(HDC dc,int y,int size,int weight,COLORREF color,const wchar_t *text){
    caption(dc,24,1072,y,size,weight,color,text);
}
static bool thumbnail(HDC dc,Bytes png,int x,int y,int maxw,int maxh){
    int w,h,channels;
    if(!png.p || png.n>12u<<20 ||
       !stbi_info_from_memory(png.p,(int)png.n,&w,&h,&channels) ||
       w<=0 || h<=0 || w>4096 || h>4096 || (uint64_t)w*h>8000000)return false;
    unsigned char *pixels=stbi_load_from_memory(png.p,(int)png.n,&w,&h,&channels,4);
    if(!pixels)return false;
    for(int i=0;i<w*h;i++){
        unsigned char *q=pixels+i*4;
        unsigned char tmp=q[2];q[2]=q[0];q[0]=tmp;
    }
    BITMAPINFO bi={.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB}};
    int width=(int)fmin(maxw,(double)maxh*w/h),height=width*h/w;
    SetStretchBltMode(dc,HALFTONE);
    StretchDIBits(dc,x-width/2,y+(maxh-height)/2,width,height,0,0,w,h,pixels,&bi,DIB_RGB_COLORS,SRCCOPY);
    stbi_image_free(pixels);
    return true;
}
static void control(HDC dc,int x,int y,int w,const wchar_t *title){
    box(dc,x,y,w,58,20,RGB(225,236,252));
    caption(dc,x,w,y+9,26,500,RGB(40,66,111),title);
}
static void tiles(HDC dc,const Gallery *g,bool en){
    COLORREF ink=RGB(28,44,69),blue=RGB(48,86,165),muted=RGB(80,102,132);
    wchar_t title[512],filter[160]={0},folder[320]={0};
    const char *name=strrchr(g->dir,'\\');
    if(name)MultiByteToWideChar(CP_UTF8,0,name+1,-1,folder,320);
    bool nested=strlen(g->dir)>g->root_length;
    swprintf(title,512,L"%ls  /  %ls",g->outfit?(en?L"Outfits":L"服装库"):(en?L"Characters":L"角色库"),
             nested?folder:g->defaults?(en?L"Default":L"默认"):(en?L"User":L"用户"));
    if(nested)control(dc,38,22,160,en?L"Up":L"上一级");
    caption(dc,205,710,28,32,600,ink,title);
    control(dc,918,22,162,en?L"Close":L"关闭");
    MultiByteToWideChar(CP_UTF8,0,g->filter,-1,filter,160);
    box(dc,38,88,1042,44,20,RGB(239,243,249));
    label(dc,92,24,400,*filter?blue:muted,*filter?filter:en?L"Search this folder":L"搜索当前文件夹");
    if(!g->found)label(dc,390,31,400,muted,*filter?(en?L"No matches":L"无匹配项"):(en?L"Empty folder":L"空文件夹"));
    for(int i=0;i<PAGE_SIZE;i++){
        const char *path=gallery_path(g,i);
        if(!path)break;
        int x=38+i%4*264,y=144+i/4*282;
        box(dc,x,y,250,268,18,RGB(233,239,246));
        const char *name=strrchr(path,'\\');
        wchar_t file[300]={0};
        MultiByteToWideChar(CP_UTF8,0,name?name+1:path,-1,file,300);
        if(gallery_folder(g,i)){
            box(dc,x+39,y+61,80,58,20,RGB(224,166,58));
            box(dc,x+39,y+77,172,114,18,RGB(224,166,58));
            box(dc,x+45,y+88,160,90,10,RGB(255,250,225));
            box(dc,x+39,y+98,172,93,16,RGB(254,199,85));
            caption(dc,x+8,234,y+212,26,600,ink,file);
            continue;
        }
        Source s=source_open(path);
        Bytes png;
        CardType type=card_peek(s.bytes,&png);
        if(!thumbnail(dc,png,x+125,y+8,228,214))
            caption(dc,x,250,y+90,22,400,muted,en?L"No preview":L"预览不可用");
        source_close(&s);
        size_t n=wcslen(file);
        if(n>4)file[n-4]=0;
        caption(dc,x+8,234,y+229,22,500,type==(g->outfit?CLOTHES:CHARACTER)?ink:RGB(169,77,39),file);
    }
    control(dc,38,723,182,g->defaults?(en?L"User":L"用户目录"):(en?L"Default":L"默认目录"));
    control(dc,238,723,140,en?L"Refresh":L"刷新");
    swprintf(title,512,L"%d / %d%ls",g->page+1,g->found?(g->found-1)/PAGE_SIZE+1:1,g->limited?L"+":L"");
    caption(dc,386,340,735,26,500,ink,title);
    if(g->page>0)control(dc,730,723,166,en?L"Previous":L"上一页");
    if((g->page+1)*PAGE_SIZE<g->found)control(dc,914,723,166,en?L"Next":L"下一页");
}
static int welcome_y(bool ready,bool preview){
    return preview?466:ready?308:360;
}
int welcome_hit(bool ready,bool preview,int x,int y){
    if(x>=928 && x<1088 && y>=20 && y<78)return START_LANGUAGE;
    y-=welcome_y(ready,preview);
    if(y>=0 && y<100 && x>=320 && x<800)return ready?START_CARD:START_FOLDER;
    x-=320;
    if(ready && y>=126 && y<204 && x>=0 && x<480 && x%246<234)
        return x<246?START_LIBRARY:START_FOLDER;
    return START_NONE;
}
static void panel(Render *r,bool ready,const char *text,Bytes preview,const Gallery *gallery){
    const int w=1120,h=820;
    HDC dc=CreateCompatibleDC(NULL);
    void *data=NULL;
    BITMAPINFO bi={.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB}};
    HBITMAP image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,NULL,0);
    if(!image || !data){DeleteDC(dc);return;}
    HGDIOBJ old=SelectObject(dc,image);
    SelectObject(dc,GetStockObject(NULL_PEN));
    SetBkMode(dc,TRANSPARENT);
    box(dc,0,0,w+1,h+1,0,RGB(DEFAULT_BACKGROUND>>16,(DEFAULT_BACKGROUND>>8)&255,DEFAULT_BACKGROUND&255));
    if(gallery){
        box(dc,12,8,w-24,h-25,40,RGB(250,252,255));
        tiles(dc,gallery,r->english);
    }else{
        bool en=r->english;
        control(dc,928,20,160,en?L"中文":L"English");
        int y=welcome_y(ready,preview.p!=NULL);
        if(preview.p)thumbnail(dc,preview,560,35,370,324);
        if(text && *text){
            wchar_t note[384]={0};
            MultiByteToWideChar(CP_UTF8,0,text,-1,note,384);
            label(dc,y-76,28,400,RGB(242,245,250),note);
        }
        box(dc,320,y,480,100,42,RGB(48,86,165));
        label(dc,y+26,34,600,RGB(255,255,255),ready?(en?L"Open card":L"打开角色卡"):(en?L"Choose KKS folder":L"选择 KKS 文件夹"));
        if(ready){
            const wchar_t *options[]={en?L"Library":L"角色库",en?L"Folder":L"更换目录"};
            for(int i=0;i<2;i++){
                int x=320+i*246;
                box(dc,x,y+126,234,78,32,RGB(250,252,255));
                caption(dc,x,234,y+144,28,500,RGB(40,66,111),options[i]);
            }
        }
    }
    GdiFlush();
    uint8_t *p=data;
    for(int i=0;i<w*h;i++,p+=4){uint8_t b=p[2];p[2]=p[0];p[0]=b;p[3]=255;}
    render_panel(r,(Image){w,h,4,w*h*4,data});
    SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);
}
void welcome(Render *r,bool ready,const char *text,Bytes preview){
    r->gallery=false;
    panel(r,ready,text,preview,NULL);
}
void gallery_show(Render *r,const Gallery *g){
    r->gallery=true;
    panel(r,false,NULL,(Bytes){0},g);
}
float panel_scale(bool gallery,int w,int h){
    return fminf(gallery?1.5f:.5f,fminf(w/1180.f,h/880.f));
}
