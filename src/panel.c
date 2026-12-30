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
static void tiles(HDC dc,const Gallery *g){
    COLORREF ink=RGB(28,44,69),blue=RGB(48,86,165),muted=RGB(80,102,132);
    wchar_t title[128],filter[160]={0},search[220];
    swprintf(title,128,L"%ls    /    %ls   ·   %d%ls 张    ·    %d / %d",
        g->outfit?L"服装库":L"角色库",g->defaults?L"默认":L"用户",g->found,g->limited?L"+":L"",
        g->page+1,g->found?(g->found+PAGE_SIZE-1)/PAGE_SIZE:1);
    label(dc,28,33,600,ink,title);
    MultiByteToWideChar(CP_UTF8,0,g->filter,-1,filter,160);
    swprintf(search,220,L"%ls%ls",*filter?L"搜索    ":L"直接输入文件名或子文件夹名进行搜索",filter);
    box(dc,38,82,1042,48,24,RGB(225,236,252));
    label(dc,90,24,400,blue,search);
    if(!g->found)label(dc,390,31,400,muted,L"没有匹配的 PNG，可按 Tab 切换目录");
    for(int i=0;i<PAGE_SIZE;i++){
        const char *path=gallery_path(g,i);
        if(!path)break;
        int x=38+i%4*264,y=144+i/4*282;
        box(dc,x,y,250,268,18,RGB(233,239,246));
        Source s=source_open(path);
        Bytes png;
        CardType type=card_peek(s.bytes,&png);
        if(!thumbnail(dc,png,x+125,y+8,228,214))
            caption(dc,x,250,y+90,22,400,muted,L"预览不可用");
        source_close(&s);
        const char *name=strrchr(path,'\\');
        wchar_t file[300]={0};
        MultiByteToWideChar(CP_UTF8,0,name?name+1:path,-1,file,300);
        size_t n=wcslen(file);
        if(n>4)file[n-4]=0;
        caption(dc,x+8,234,y+229,22,500,type==(g->outfit?CLOTHES:CHARACTER)?ink:RGB(169,77,39),file);
    }
    label(dc,714,24,500,blue,L"滚轮或 ← → 翻页     ·     单击打开     ·     Enter 选本页首张");
    label(dc,758,23,400,muted,L"Tab 切换用户与默认目录     ·     F5 刷新     ·     Esc 返回");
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
    COLORREF ink=RGB(28,44,69),blue=RGB(48,86,165),muted=RGB(80,102,132);
    box(dc,0,0,w+1,h+1,0,RGB(217,227,237));
    box(dc,12,17,w-24,h-23,56,RGB(198,212,227));
    box(dc,12,8,w-24,h-25,56,RGB(250,252,255));
    if(gallery)tiles(dc,gallery);
    else {
    if(preview.p){
        thumbnail(dc,preview,560,55,370,330);
        label(dc,420,44,600,ink,L"卡片预览");
    }else{
        box(dc,474,86,140,152,28,RGB(197,216,251));
        box(dc,504,112,140,152,28,blue);
        box(dc,552,148,46,46,46,RGB(250,252,255));
        box(dc,533,206,84,33,32,RGB(250,252,255));
        label(dc,305,29,700,blue,L"K K S   /   I N   C");
        label(dc,387,58,700,ink,ready?L"拖入角色卡 PNG":L"选择你的 KKS 文件夹");
    }
    wchar_t note[384]={0};
    MultiByteToWideChar(CP_UTF8,0,text,-1,note,384);
    label(dc,508,28,400,muted,note);
    box(dc,320,600,480,100,50,blue);
    label(dc,626,34,600,RGB(255,255,255),ready?L"打开角色卡":L"选择 KKS 文件夹");
    label(dc,733,24,400,muted,ready?L"F2 角色库     ·     右键菜单     ·     R 更换资源目录":L"只读访问本机资源     ·     选择后自动记住");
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
