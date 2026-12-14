#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <string>
#include "LimiterDrs.h"
using Str=std::wstring;
constexpr unsigned capId=0x10835002;
struct Driver {
    HMODULE lib=LoadLibraryExW(L"nvapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    using Query=void*(__cdecl*)(unsigned);
    Query query=lib?(Query)GetProcAddress(lib,"nvapi_QueryInterface"):nullptr;
    void *session=nullptr,*profile=nullptr;
    bool initialized=false;
    template<class... Args> int call(const char* name,Args... args){
        if(query)for(auto &e:ids)if(!strcmp(e.name,name)){
            auto fn=(int(__cdecl*)(Args...))query(e.id);
            if(fn)return fn(args...);
            break;
        }
        return -10000;
    }
    ~Driver(){
        if(session)call("NvAPI_DRS_DestroySession",session);
        if(initialized)call("NvAPI_Unload");
        if(lib)FreeLibrary(lib);
    }
    int open(const Str& exe,bool create){
        int rc=call("NvAPI_Initialize");
        if(rc)return rc;
        initialized=true;
        if((rc=call("NvAPI_DRS_CreateSession",&session))||
           (rc=call("NvAPI_DRS_LoadSettings",session)))return rc;
        if(exe.empty())return call("NvAPI_DRS_GetCurrentGlobalProfile",session,&profile);
        auto name=exe.substr(exe.find_last_of(L"\\/")+1);
        if(name.size()>255||name.size()<5||_wcsicmp(name.c_str()+name.size()-4,L".exe"))return -10001;
        NVDRS_APPLICATION app={};app.version=NVDRS_APPLICATION_VER;
        NvAPI_UnicodeString key={};
        memcpy(key,name.data(),name.size()*2);
        rc=call("NvAPI_DRS_FindApplicationByName",session,key,&profile,&app);
        if(rc!=-166||!create)return rc;
        NVDRS_PROFILE p={};p.version=NVDRS_PROFILE_VER;
        Str title=L"AeroPanel - "+name;
        memcpy(p.profileName,title.data(),title.size()*2);
        if((rc=call("NvAPI_DRS_CreateProfile",session,&p,&profile)))return rc;
        app={};app.version=NVDRS_APPLICATION_VER;
        memcpy(app.appName,key,sizeof(key));
        return call("NvAPI_DRS_CreateApplication",session,profile,&app);
    }
    int read(unsigned& fps){
        NVDRS_SETTING v={};v.version=NVDRS_SETTING_VER;
        int rc=call("NvAPI_DRS_GetSetting",session,profile,capId,&v);
        if(!rc)fps=v.u32CurrentValue;
        return rc;
    }
    int write(unsigned fps,bool reset){
        if(fps>1023||!profile)return -10001;
        NVDRS_SETTING v={};v.version=NVDRS_SETTING_VER;v.settingId=capId;
        v.settingType=NVDRS_DWORD_TYPE;v.u32CurrentValue=fps;
        int rc=reset?call("NvAPI_DRS_DeleteProfileSetting",session,profile,capId):
            call("NvAPI_DRS_SetSetting",session,profile,&v);
        return rc?rc:call("NvAPI_DRS_SaveSettings",session);
    }
};
extern "C" __declspec(dllexport) int ReadDriverLimit(const wchar_t* path,unsigned* fps){
    Driver d;int rc=d.open(path,false);return rc?rc:d.read(*fps);
}
static Str rtssDir(){
    wchar_t dir[MAX_PATH]={};DWORD size=sizeof(dir);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Unwinder\\RTSS",L"InstallDir",RRF_RT_REG_SZ,nullptr,dir,&size)!=ERROR_SUCCESS)return {};
    return dir;
}
struct Rate {DWORD num=0,den=1,mode=0;};
static bool parse(const wchar_t* s,Rate& r,bool decimal){
    if(!s||*s<L'0'||*s>L'9')return false;
    DWORD n=0,d=1;bool dot=false;
    for(;*s;++s){
        if(decimal&&!dot&&*s==L'.'){dot=true;continue;}
        if(*s<L'0'||*s>L'9'||d>=1000)return false;
        if(dot)d*=10;
        n=n*10+(*s-L'0');
        if(n>1023*d)return false;
    }
    if(dot&&d==1)return false;
    while(d>1&&n%10==0){n/=10;d/=10;}
    r.num=n;r.den=d;return true;
}
static Str describe(const Rate& r){
    wchar_t buf[64];swprintf(buf,64,L"%.3f",double(r.num)/r.den);
    Str s=buf;while(s.back()==L'0')s.pop_back();if(s.back()==L'.')s.pop_back();return s;
}
struct Rt {
    using Profile=void(*)(const char*);
    using Field=BOOL(*)(const char*,BYTE*,DWORD);
    using Update=void(*)();
    HMODULE lib=nullptr;Profile load=nullptr,save=nullptr;
    Field get=nullptr,set=nullptr;Update update=nullptr;
    char name[MAX_PATH]={};
    ~Rt(){if(lib)FreeLibrary(lib);}
    bool open(const Str& exe){
        auto dir=rtssDir();if(dir.empty())return false;
        if(!exe.empty()){
            auto base=exe.substr(exe.find_last_of(L"\\/")+1);
            if(base.size()<5||_wcsicmp(base.c_str()+base.size()-4,L".exe"))return false;
            if(!WideCharToMultiByte(CP_ACP,0,base.c_str(),-1,name,MAX_PATH,nullptr,nullptr))return false;
            wchar_t check[MAX_PATH];
            if(!MultiByteToWideChar(CP_ACP,0,name,-1,check,MAX_PATH)||base!=check)return false;
        }
        lib=LoadLibraryExW((dir+L"\\RTSSHooks.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
        if(!lib)return false;
        load=(Profile)GetProcAddress(lib,"LoadProfile");save=(Profile)GetProcAddress(lib,"SaveProfile");
        get=(Field)GetProcAddress(lib,"GetProfileProperty");set=(Field)GetProcAddress(lib,"SetProfileProperty");
        update=(Update)GetProcAddress(lib,"UpdateProfiles");
        return load&&save&&get&&set&&update;
    }
    bool fields(Field fn,Rate& r){
        return fn("SyncLimiter",(BYTE*)&r.mode,4)&&fn("FramerateLimitDenominator",(BYTE*)&r.den,4)&&fn("FramerateLimit",(BYTE*)&r.num,4);
    }
    bool read(Rate& r){load(name);return fields(get,r)&&r.den&&r.mode<=3;}
    bool write(Rate r){
        Rate old;if(!read(old)||r.mode>3||!r.den)return false;
        if(!fields(set,r)){fields(set,old);return false;}
        save(name);update();
        Rate check;return read(check)&&check.mode==r.mode&&check.num==r.num&&check.den==r.den;
    }
};
extern "C" __declspec(dllexport) int ReadModes(){
    Rt rt;Rate r;
    return rt.open(L"")&&rt.read(r)?int(r.mode):-1;
}
static void refresh(HWND h,const Str& exe){
    SetDlgItemTextW(h,10,exe.empty()?L"全局（所有应用）":exe.c_str());
    unsigned fps=0;int rc=ReadDriverLimit(exe.c_str(),&fps);
    bool available=!rc||rc==-160||rc==-166;
    EnableWindow(GetDlgItem(h,14),available);EnableWindow(GetDlgItem(h,15),!rc);
    SetDlgItemTextW(h,13,!rc?std::to_wstring(fps).c_str():L"");
    SetDlgItemTextW(h,16,!rc?L"已读取当前驱动上限。0 表示关闭。":rc==-166?L"暂无应用配置，保存时新建。":rc==-160?L"未设置独立上限，可输入新值。":(L"驱动不可用，错误 "+std::to_wstring(rc)).c_str());
    Rt rt;Rate r;bool ok=rt.open(exe)&&rt.read(r);
    EnableWindow(GetDlgItem(h,20),ok);
    SendDlgItemMessageW(h,18,CB_SETCURSEL,ok?int(r.mode):-1,0);
    SetDlgItemTextW(h,19,ok?describe(r).c_str():L"");
    SetDlgItemTextW(h,21,ok?L"支持最多三位小数。Reflex 需兼容的 NVIDIA 显卡和 DX11/12 游戏。":L"RTSS 接口不可用或模式未知，未改动原配置。");
}
static INT_PTR CALLBACK dialog(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_INITDIALOG){
        SetWindowLongPtrW(h,DWLP_USER,l);
        for(auto s:{L"异步 Async",L"前沿 Front Edge Sync",L"后沿 Back Edge Sync",L"NVIDIA Reflex"})
            SendDlgItemMessageW(h,18,CB_ADDSTRING,0,(LPARAM)s);
        refresh(h,*(Str*)l);return TRUE;
    }
    if(msg==WM_CLOSE){EndDialog(h,0);return TRUE;}
    if(msg!=WM_COMMAND)return FALSE;
    auto& exe=*(Str*)GetWindowLongPtrW(h,DWLP_USER);
    int id=LOWORD(w);
    if(id==IDCANCEL){EndDialog(h,0);return TRUE;}
    if(id==11||id==12){
        wchar_t path[2048]={};
        OPENFILENAMEW of={sizeof(of)};of.hwndOwner=h;of.lpstrFilter=L"EXE\0*.exe\0";of.lpstrFile=path;of.nMaxFile=2048;of.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
        if(id==11&&!GetOpenFileNameW(&of))return TRUE;
        exe=path;refresh(h,exe);return TRUE;
    }
    if(id==17){
        auto dir=rtssDir();
        if(dir.empty()||(INT_PTR)ShellExecuteW(h,L"open",(dir+L"\\RTSS.exe").c_str(),nullptr,dir.c_str(),SW_SHOWNORMAL)<=32)
            MessageBoxW(h,L"未能启动已注册的 RTSS。",L"锁帧",MB_ICONERROR);
        return TRUE;
    }
    if(id!=14&&id!=15&&id!=20)return FALSE;
    bool rt=id==20,reset=id==15;
    wchar_t text[32]={};int field=rt?19:13;
    Rate r;r.mode=(DWORD)SendDlgItemMessageW(h,18,CB_GETCURSEL,0,0);
    GetDlgItemTextW(h,field,text,32);
    if(!reset&&(GetWindowTextLengthW(GetDlgItem(h,field))>=31||!parse(text,r,rt)||(rt&&r.mode>3))){
        MessageBoxW(h,rt?L"请选择模式并输入 0–1023 FPS，最多三位小数。":L"请输入 0–1023 之间的整数。",L"锁帧",MB_ICONWARNING);return TRUE;
    }
    Str prompt=exe.empty()?L"全局设置将影响所有应用。":L"修改 "+exe.substr(exe.find_last_of(L"\\/")+1)+L" 对应的配置，同名程序或共享配置可能受影响。";
    prompt+=rt?L"\n保存到 RTSS？":reset?L"\n清除驱动上限覆盖，恢复继承或默认设置？":L"\n保存到 NVIDIA 驱动？";
    if(MessageBoxW(h,prompt.c_str(),L"确认持久化修改",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return TRUE;
    int rc=0;
    if(rt){Rt api;if(!api.open(exe)||!api.write(r))rc=-1;}
    else{
        {Driver d;rc=d.open(exe,!reset);if(!rc)rc=d.write(r.num,reset);}
        if(!rc&&!reset){unsigned value=0;rc=ReadDriverLimit(exe.c_str(),&value);if(!rc&&value!=r.num)rc=-10002;}
    }
    refresh(h,exe);
    if(rc)MessageBoxW(h,(L"保存或回读失败，检查实际设置。错误 "+std::to_wstring(rc)).c_str(),L"锁帧",MB_ICONWARNING);
    else SetDlgItemTextW(h,rt?21:16,rt?L"已保存。请确保 RTSS 正在运行。":L"已保存。请重启游戏验证。");
    return TRUE;
}
extern "C" __declspec(dllexport) int ShowLimiter(HMODULE lib,HWND owner,const wchar_t* initial){
    Str exe=initial;
    return (int)DialogBoxParamW(lib,MAKEINTRESOURCEW(101),owner,dialog,(LPARAM)&exe);
}

#ifdef LIMITER_TESTS
static Rate saved,working;
static DWORD* slot(const char* key){
    if(!strcmp(key,"SyncLimiter"))return &working.mode;
    if(!strcmp(key,"FramerateLimitDenominator"))return &working.den;
    if(!strcmp(key,"FramerateLimit"))return &working.num;
    return nullptr;
}
static BOOL fakeGet(const char* key,BYTE* data,DWORD n){
    auto v=slot(key);if(n!=4||!v)return FALSE;memcpy(data,v,n);return TRUE;
}
static BOOL fakeSet(const char* key,BYTE* data,DWORD n){
    auto v=slot(key);if(n!=4||!v)return FALSE;memcpy(v,data,n);return TRUE;
}

extern "C" __declspec(dllexport) int TestLimiter(){
    Rate r;
    Rt api;api.get=fakeGet;api.set=fakeSet;
    api.load=[](const char*){working=saved;};api.save=[](const char*){saved=working;};api.update=[](){};
    for(unsigned i=0;i<4;++i)if(!api.write({5994,100,i})||saved.mode!=i||saved.num!=5994||saved.den!=100)return 4;
    if(api.write({60,1,4})||api.write({60,0,1})||!api.write({0,1,0})||saved.num)return 5;
    if(!parse(L"59.94",r,true)||r.num!=5994||r.den!=100||describe(r)!=L"59.94")return 1;
    if(parse(L"0.0001",r,true)||parse(L"59.94",r,false)||parse(L"-1",r,true)||parse(L"1024",r,false)||parse(L"",r,false))return 2;
    if(!parse(L"0",r,true)||r.num||!parse(L"240",r,false)||r.num!=240)return 3;
    return 0;
}
#endif
