#include "render.h"
#include <windows.h>
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

static void box(HDC dc,int x,int y,int w,int h,int r,COLORREF color){
    HBRUSH b=CreateSolidBrush(color);
    HGDIOBJ old=SelectObject(dc,b);
    RoundRect(dc,x,y,x+w,y+h,r,r);
    SelectObject(dc,old);DeleteObject(b);
}
static void label(HDC dc,int y,int size,int weight,COLORREF color,const wchar_t *text){
    HFONT font=CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    HGDIOBJ old=SelectObject(dc,font);
    RECT rect={24,y,1096,y+size*2};
    SetTextColor(dc,color);
    DrawTextW(dc,text,-1,&rect,DT_CENTER|DT_TOP|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old);DeleteObject(font);
}
static void thumbnail(HDC dc,Bytes png){
    int w,h,channels;
    if(!png.p || png.n>12u<<20)return;
    unsigned char *pixels=stbi_load_from_memory(png.p,(int)png.n,&w,&h,&channels,4);
    if(!pixels)return;
    for(int i=0;i<w*h;i++){
        unsigned char *q=pixels+i*4;
        unsigned char tmp=q[2];q[2]=q[0];q[0]=tmp;
    }
    BITMAPINFO bi={.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB}};
    int width=(int)fmin(370,330.*w/h),height=width*h/w;
    SetStretchBltMode(dc,HALFTONE);
    StretchDIBits(dc,560-width/2,55+(330-height)/2,width,height,0,0,w,h,pixels,&bi,DIB_RGB_COLORS,SRCCOPY);
    stbi_image_free(pixels);
}
void welcome(Render *r,bool ready,const char *text,Bytes preview){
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
    if(preview.p){
        thumbnail(dc,preview);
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
    label(dc,733,24,400,muted,ready?L"右键打开菜单     ·     R 更换资源目录":L"只读访问本机资源     ·     选择后自动记住");
    GdiFlush();
    uint8_t *p=data;
    for(int i=0;i<w*h;i++,p+=4){uint8_t b=p[2];p[2]=p[0];p[0]=b;p[3]=255;}
    render_panel(r,(Image){w,h,4,w*h*4,data});
    SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);
}
