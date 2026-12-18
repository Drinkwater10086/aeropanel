#pragma once
#include <commdlg.h>
namespace tuning {
using Action=int(*)(HANDLE);
struct Feature {const wchar_t* dll;const char* entry;const wchar_t* name;const wchar_t* label;HMODULE module;Action run;bool enabled;int result;};
static Feature items[]={{L"AeroFrame","GamePriority",L"GamePriority",L"帧格 · CPU 优先级从普通提升到高于正常"},
    {L"AeroSystemOptimize","GamePower",L"GamePower",L"系统优化 · 关闭目标进程的执行速度节流"},
    {L"AeroSystemOptimize","MousePrecision",L"MousePrecision",L"系统优化 · 临时关闭系统指针加速"}};
static wchar_t target[2048];
static HANDLE tracked;
static bool watching;
static DWORD unmatchedPid=0;static ULONGLONG unmatchedUntil=0;
static void UpdateLabels(){
    if(!picker)return;
    SetDlgItemTextW(picker,68,*target?target:L"尚未选择游戏本体 EXE");
    for(int i=0;i<3;i++){
        auto& f=items[i];CheckDlgButton(picker,69+i,f.enabled?BST_CHECKED:BST_UNCHECKED);
        const auto state=f.result==-3?L"恢复失败，重试中":!f.enabled?L"关闭":f.result==-4?L"缺少插件":f.result==-2?L"系统不支持":
          f.result==-1?L"权限不足或请求失败":f.result==2?L"保持原设置":f.result==1?L"已应用":L"等待游戏前台";
        SetDlgItemTextW(picker,72+i,state);
    }
}
static bool Stop(){
    if(tracked){CloseHandle(tracked);tracked=nullptr;}
    bool ok=true;
    for(auto& f:items)if(f.run&&(f.result==1||f.result==-3)){
        f.result=f.run(nullptr);
        if(f.result==-3)ok=false;
    }
    return ok;
}
static void Load(){
    Stop();watching=false;unmatchedPid=0;unmatchedUntil=0;
    GetPrivateProfileStringW(L"GameTuning",L"Exe",L"",target,2048,iniPath);
    for(auto& f:items){
        auto installed=std::wstring(folder)+L"\\Plugins\\"+f.dll+L".dll";
        f.enabled=GetFileAttributesW(installed.c_str())!=INVALID_FILE_ATTRIBUTES&&*target&&GetPrivateProfileIntW(L"GameTuning",f.name,0,iniPath);
        if(f.result==-3){watching=true;continue;}
        f.result=0;
        if(!f.enabled){
            if(f.module)FreeLibrary(f.module);
            f.module=nullptr;f.run=nullptr;continue;
        }
        if(!f.module){
            auto file=std::wstring(folder)+L"\\Plugins\\"+f.dll+L".dll";
            f.module=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            if(f.module)f.run=(Action)GetProcAddress(f.module,f.entry);
        }
        if(!f.run)f.result=-4;else watching=true;
    }
    UpdateLabels();
}
static void Tick(){
    if(!watching)return;
    static ULONGLONG next;
    auto now=GetTickCount64();if(now<next)return;next=now+500;
    DWORD pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    if(tracked&&pid==GetProcessId(tracked)&&WaitForSingleObject(tracked,0)==WAIT_TIMEOUT)return;
    if(tracked){Stop();for(auto& f:items)if(f.run&&f.result!=-3)f.result=0;UpdateLabels();}
    for(auto& f:items)if(f.result==-3){if(Stop())Load();return;}
    if(!pid||pid==GetCurrentProcessId()||(pid==unmatchedPid&&now<unmatchedUntil))return;
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
    if(!h)return;
    wchar_t path[2048];DWORD n=2048;
    if(!QueryFullProcessImageNameW(h,0,path,&n)||_wcsicmp(path,target)){unmatchedPid=pid;unmatchedUntil=now+5000;CloseHandle(h);return;}
    unmatchedPid=0;
    tracked=h;
    for(auto& f:items)if(f.enabled&&f.run){
        f.result=f.run(h);
        Log((std::wstring(L"GameTuning ")+f.name+L" pid="+std::to_wstring(pid)+L" result="+std::to_wstring(f.result)).c_str());
    }
    UpdateLabels();
}
static void Command(HWND h,int id){
    const wchar_t* key=L"Exe";wchar_t file[2048]={};
    const wchar_t* value=file;
    if(id==67){
        OPENFILENAMEW of={sizeof(of)};of.hwndOwner=h;of.lpstrFilter=L"EXE\0*.exe\0";of.lpstrFile=file;of.nMaxFile=2048;
        of.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
        if(!GetOpenFileNameW(&of))return;
    }else{
        if(!*target){MessageBoxW(h,L"请先选择游戏本体 EXE。",L"游戏优化",MB_OK);UpdateLabels();return;}
        key=items[id-69].name;value=IsDlgButtonChecked(h,id)==BST_CHECKED?L"1":L"0";
    }
    if(!WritePrivateProfileStringW(L"GameTuning",key,value,iniPath))MessageBoxW(h,L"设置写入失败",L"游戏优化",MB_ICONWARNING);
    Load();
}
}

