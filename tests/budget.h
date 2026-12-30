#pragma once
#define COBJMACROS
#include <dxgi1_4.h>

// Query the current process only. Summing local adapter segments avoids
// assuming SDL selected the first enumerated device on hybrid machines.
static long long local_budget(void){
    static const GUID factoryId={0x770aae78,0xf26f,0x4dba,{0xa8,0x29,0x25,0x3c,0x83,0xd1,0xb3,0x87}};
    static const GUID adapterId={0x645967a4,0x1392,0x4310,{0xa7,0x98,0x80,0x53,0xce,0x3e,0x93,0xfd}};
    IDXGIFactory1 *factory=NULL;
    if(FAILED(CreateDXGIFactory1(&factoryId,(void**)&factory)))return -1;
    unsigned long long used=0;
    bool valid=false;
    for(UINT i=0;;i++){
        IDXGIAdapter1 *item=NULL;
        if(FAILED(IDXGIFactory1_EnumAdapters1(factory,i,&item)))break;
        IDXGIAdapter3 *adapter=NULL;
        if(SUCCEEDED(IDXGIAdapter1_QueryInterface(item,&adapterId,(void**)&adapter))){
            DXGI_QUERY_VIDEO_MEMORY_INFO info;
            if(SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter,0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info))){
                used+=info.CurrentUsage;valid=true;
            }
            IDXGIAdapter3_Release(adapter);
        }
        IDXGIAdapter1_Release(item);
    }
    IDXGIFactory1_Release(factory);
    return valid?(long long)(used>>20):-1;
}
