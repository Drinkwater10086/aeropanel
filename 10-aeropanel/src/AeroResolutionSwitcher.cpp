// Hardware sensors come from the LibreHardwareMonitor worker.
// Optional PresentMon CLI captures frame timing in a uniquely named session.
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <commctrl.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <limits.h>
#include <stdio.h>
#include <float.h>
#include <time.h>
#include <math.h>
#include <algorithm>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "SwitcherApi.h"
static HWND picker;
static HFONT fontHandle;
static HINSTANCE appInstance;
static wchar_t iniPath[MAX_PATH],logPath[MAX_PATH],folder[MAX_PATH];
static int Clamp(int v,int low,int high) {return v<low?low:(v>high?high:v);}
static void Log(const wchar_t* text) {
    FILE* f=_wfopen(logPath,L"a, ccs=UTF-8");if(f){fwprintf(f,L"%ls\n",text);fclose(f);}
}
#include "ResolutionEngine.h"
static HWND SettingControl(HWND h,const wchar_t* cls,const wchar_t* text,int id,int x,int y,int width,int height,DWORD style=0){
    HWND c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,x,y,width,height,h,(HMENU)(INT_PTR)id,appInstance,NULL);
    SendMessageW(c,WM_SETFONT,(WPARAM)fontHandle,TRUE);return c;
}
#include "ResolutionUI.h"
static void Start(const wchar_t* root,const wchar_t* ini,const wchar_t* log){
    wcscpy_s(folder,root);wcscpy_s(iniPath,ini);wcscpy_s(logPath,log);
    resolution::Init();
}
static void CreatePage(HWND h,HFONT font){
    picker=h;fontHandle=font;appInstance=GetModuleHandleW(nullptr);
    resolutionui::Create(h);resolutionui::Refresh();resolutionui::CurrentMode();
}
static void ReleasePage(){resolutionui::ReleaseRuleUI();picker=nullptr;}
extern "C" __declspec(dllexport) const SwitcherApi* AeroResolutionSwitcher(unsigned abi){
    static const SwitcherApi api={Start,resolution::Tick,resolution::Shutdown,CreatePage,
        resolutionui::Layout,resolutionui::Show,resolutionui::Status,resolutionui::Notify,
        resolutionui::Command,resolutionui::DisplayChanged,ReleasePage};
    return abi==1?&api:nullptr;
}
