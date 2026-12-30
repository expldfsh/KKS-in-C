#include "desktop.h"

enum { WIDTH=352, HEIGHT=484 };
static LRESULT CALLBACK window_proc(HWND window,UINT msg,WPARAM wp,LPARAM lp){
    Desktop *d=(Desktop*)GetWindowLongPtrW(window,GWLP_USERDATA);
    if(d){
        if(msg==WM_NCHITTEST)return HTCAPTION;
        if(msg==WM_CLOSE || msg==WM_NCRBUTTONUP){
            d->closing=true;return 0;
        }
    }
    return DefWindowProcW(window,msg,wp,lp);
}
void desktop_close(Desktop *d,Render *r){
    if(d->hwnd)DestroyWindow(d->hwnd);
    if(d->previous)SelectObject(d->dc,d->previous);
    if(d->bitmap)DeleteObject(d->bitmap);
    if(d->dc)DeleteDC(d->dc);
    if(d->depth)SDL_ReleaseGPUTexture(r->gpu,d->depth);
    if(d->msaa)SDL_ReleaseGPUTexture(r->gpu,d->msaa);
    *d=(Desktop){0};
}
bool desktop_open(Desktop *d,bool hidden){
    if(d->hwnd)return true;
    HINSTANCE module=GetModuleHandleW(NULL);
    const wchar_t *name=L"KKS-in-C.Desktop";
    WNDCLASSW cls={.lpfnWndProc=window_proc,.hInstance=module,.lpszClassName=name,
        .hCursor=LoadCursorW(NULL,MAKEINTRESOURCEW(32512))};
    if(!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
    RECT work={0};
    if(!SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0))return false;
    d->hidden=hidden;
    d->hwnd=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,name,L"KKS-in-C",
        WS_POPUP,work.right-WIDTH-20,work.bottom-HEIGHT-16,WIDTH,HEIGHT,NULL,NULL,module,NULL);
    if(!d->hwnd)return false;
    SetWindowLongPtrW(d->hwnd,GWLP_USERDATA,(LONG_PTR)d);
    d->dc=CreateCompatibleDC(NULL);
    BITMAPINFO bi={.bmiHeader={sizeof(BITMAPINFOHEADER),WIDTH,-HEIGHT,1,32,BI_RGB}};
    d->bitmap=CreateDIBSection(d->dc,&bi,DIB_RGB_COLORS,(void**)&d->pixels,NULL,0);
    if(d->bitmap && d->dc)d->previous=SelectObject(d->dc,d->bitmap);
    if(!d->pixels || !d->previous){desktop_close(d,NULL);return false;}
    return true;
}
bool desktop_option(Desktop *d,bool topmost){
    if(!d->hwnd)return false;
    LONG_PTR style=GetWindowLongPtrW(d->hwnd,GWL_EXSTYLE);
    if(topmost)return SetWindowPos(d->hwnd,(style&WS_EX_TOPMOST)?HWND_NOTOPMOST:HWND_TOPMOST,
        0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)!=0;
    return SetWindowLongPtrW(d->hwnd,GWL_EXSTYLE,style^WS_EX_TRANSPARENT)!=0;
}
bool desktop_update(Desktop *d,Render *r,const Actor *a,Camera cam){
    if(!d->hwnd || !a || r->gallery)return true;
    if(d->closing){desktop_close(d,r);return true;}
    Uint64 now=SDL_GetTicks();
    if(d->last && now-d->last<33)return true;
    d->last=now;
    if(r->format!=SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM && r->format!=SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM)return false;
    // Borrow immutable resources, retain a second set of depth/MSAA targets
    // so rendering a small frame does not reallocate the primary swap size.
    Render preview=*r;
    preview.depth=d->depth;preview.msaa=d->msaa;preview.w=d->w;preview.h=d->h;
    cam.background=3;
    bool ok=render_frame(&preview,a,cam,d->pixels,WIDTH,HEIGHT);
    d->depth=preview.depth;d->msaa=preview.msaa;d->w=preview.w;d->h=preview.h;
    if(!ok)return false;
    if(r->format==SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM){
        for(int i=0;i<WIDTH*HEIGHT;i++){
            Uint8 *p=d->pixels+i*4;
            Uint8 swap=p[0];p[0]=p[2];p[2]=swap;
        }
    }
    POINT origin={0};
    SIZE size={WIDTH,HEIGHT};
    BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if(!UpdateLayeredWindow(d->hwnd,NULL,NULL,&size,d->dc,&origin,0,&blend,ULW_ALPHA))return false;
    if(!d->hidden && !IsWindowVisible(d->hwnd))ShowWindow(d->hwnd,SW_SHOWNOACTIVATE);
    return true;
}
