#pragma once
#include <shlobj.h>
#include <objbase.h>
namespace resolution {
static std::wstring startupOverride; // Isolated test backend; empty in the application.
static bool Exists(const std::wstring& p){return GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES;}
static std::wstring StartupPath(){if(!startupOverride.empty())return startupOverride;wchar_t p[MAX_PATH];if(FAILED(SHGetFolderPathW(NULL,CSIDL_STARTUP,NULL,SHGFP_TYPE_CURRENT,p)))return L"";return std::wstring(p)+L"\\AeroPanel.lnk";}
static DWORD RunStartupTask(const wchar_t* option){
    const std::wstring script=std::wstring(folder)+L"\\Start-InstalledAeroPanel.ps1";
    if(!Exists(script))return 2;
    wchar_t system[MAX_PATH];
    const UINT length=GetSystemDirectoryW(system,MAX_PATH);
    if(!length||length>=MAX_PATH)return 2;
    std::wstring application=std::wstring(system)+L"\\WindowsPowerShell\\v1.0\\powershell.exe";
    std::wstring command=L"\""+application+L"\" -NoProfile -ExecutionPolicy Bypass -File \""+script+L"\" "+option;
    STARTUPINFOW si={sizeof(si)};
    PROCESS_INFORMATION pi={};
    if(!CreateProcessW(application.c_str(),command.data(),NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,folder,&si,&pi))return 2;
    CloseHandle(pi.hThread);
    DWORD code=2;
    if(WaitForSingleObject(pi.hProcess,8000)==WAIT_OBJECT_0)GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hProcess);
    return code;
}
static bool StartupEnabled(){
    if(!startupOverride.empty())return Exists(StartupPath());
    return RunStartupTask(L"-Status")==0||Exists(StartupPath());
}
static bool SetStartup(bool enabled){
    std::wstring path=StartupPath();if(path.empty())return false;
    if(startupOverride.empty()&&Exists(std::wstring(folder)+L"\\Start-InstalledAeroPanel.ps1")){
        if(RunStartupTask(enabled?L"-Enable":L"-Disable")!=0)return false;
        return !Exists(path)||DeleteFileW(path.c_str());
    }
    if(!enabled)return !Exists(path)||DeleteFileW(path.c_str());
    HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);if(FAILED(init)&&init!=RPC_E_CHANGED_MODE)return false;
    IShellLinkW* link=NULL;IPersistFile* file=NULL;
    HRESULT hr=CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&link);
    wchar_t exe[MAX_PATH];GetModuleFileNameW(NULL,exe,MAX_PATH);
    if(SUCCEEDED(hr))hr=link->SetPath(exe);
    if(SUCCEEDED(hr))hr=link->SetWorkingDirectory(folder);
    if(SUCCEEDED(hr))hr=link->SetArguments(L"--background");
    if(SUCCEEDED(hr))hr=link->QueryInterface(IID_IPersistFile,(void**)&file);
    if(SUCCEEDED(hr))hr=file->Save(path.c_str(),TRUE);
    if(file)file->Release();if(link)link->Release();if(SUCCEEDED(init))CoUninitialize();return SUCCEEDED(hr);
}
}
