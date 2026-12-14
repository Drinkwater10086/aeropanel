#pragma once
#include "SwitcherApi.h"
static const SwitcherApi* switcher=nullptr;
static bool SwitcherInstalled(){
    return resolution::Exists(std::wstring(folder)+L"\\Plugins\\AeroResolutionSwitcher.dll");
}
namespace resolution {
static void Init(){
    if(!SwitcherInstalled())return;
    const auto path=std::wstring(folder)+L"\\Plugins\\AeroResolutionSwitcher.dll";
    HMODULE module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto get=module?(GetSwitcherApi)GetProcAddress(module,"AeroResolutionSwitcher"):nullptr;
    if(get)switcher=get(1);
    if(!switcher){
        if(module)FreeLibrary(module);
        Log(L"AeroResolutionSwitcher: load failed or incompatible ABI.");return;
    }
    switcher->init(folder,iniPath,logPath);
    Log(L"AeroResolutionSwitcher loaded.");
}
static void Tick(){if(switcher)switcher->tick();}
static void Shutdown(){if(switcher)switcher->shutdown();}
}
namespace resolutionui {
static void Create(HWND h){if(switcher)switcher->create(h,fontHandle);}
static void Layout(HWND h,double s,int w,int ht){if(switcher)switcher->layout(h,s,w,ht);}
static void Show(bool show){if(switcher)switcher->show(show);}
static void Status(){if(switcher)switcher->status();}
static bool Notify(NMHDR* n){return switcher&&switcher->notify(n);}
static void Command(int id){if(switcher)switcher->command(id);}
static void DisplayChanged(){if(switcher)switcher->displayChanged();}
static void ReleaseRuleUI(){if(switcher)switcher->release();}
}
