#pragma once
// Included in namespace resolution. Use the active Windows scope and standard SDR slot.
namespace icc {
struct Target { LUID adapter{}; UINT source=0; int scope=0; std::wstring id; };
static HMODULE module=nullptr;
template<class F> static F api(const char* name){
    if(!module)module=LoadLibraryExW(L"mscms.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module?(F)GetProcAddress(module,name):nullptr;
}
static bool resolve(const Config& rule,Target& t){
    SavedMode m;
    if(!CurrentFor(rule,m))return false;
    UINT np=0,nm=0;
    if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&np,&nm))return false;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(np);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(nm);
    if(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&np,paths.data(),&nm,modes.data(),nullptr))return false;
    bool found=false;
    for(UINT i=0;i<np;i++){
        auto& p=paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME s{};
        s.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(s),p.sourceInfo.adapterId,p.sourceInfo.id};
        if(DisplayConfigGetDeviceInfo(&s.header)||_wcsicmp(s.viewGdiDeviceName,m.device))continue;
        if(found)return false; // ambiguous cloned display
        DISPLAYCONFIG_TARGET_DEVICE_NAME d{};
        d.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(d),p.targetInfo.adapterId,p.targetInfo.id};
        if(DisplayConfigGetDeviceInfo(&d.header)||!d.monitorDevicePath[0])return false;
        t.id=d.monitorDevicePath;t.adapter=p.targetInfo.adapterId;t.source=p.sourceInfo.id;found=true;
    }
    auto scope=api<HRESULT(WINAPI*)(LUID,UINT,int*)>("ColorProfileGetDisplayUserScope");
    return found&&scope&&SUCCEEDED(scope(t.adapter,t.source,&t.scope));
}
static std::wstring current(const Target& t){
    auto get=api<HRESULT(WINAPI*)(int,LUID,UINT,int,int,LPWSTR*)>("ColorProfileGetDisplayDefault");
    LPWSTR p=nullptr;
    if(!get||FAILED(get(t.scope,t.adapter,t.source,0,4,&p))||!p)return {};
    std::wstring name=p;LocalFree(p);
    return name.substr(name.find_last_of(L"\\/")+1);
}
static std::wstring directory(){
    wchar_t path[MAX_PATH]={};DWORD n=sizeof(path);
    auto dir=api<BOOL(WINAPI*)(PCWSTR,PWSTR,PDWORD)>("GetColorDirectoryW");
    return dir&&dir(nullptr,path,&n)?std::wstring(path)+L"\\":L"";
}
static bool valid(const std::wstring& name){
    if(name.size()<5||name.find_first_of(L"\\/:")!=name.npos)return false;
    auto ext=name.c_str()+name.size()-4;
    if(_wcsicmp(ext,L".icc")&&_wcsicmp(ext,L".icm"))return false;
    auto dir=directory();if(dir.empty())return false;
    HANDLE h=CreateFileW((dir+name).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    char data[40];DWORD n=0;
    bool ok=ReadFile(h,data,sizeof(data),&n,nullptr)&&n==sizeof(data)&&!memcmp(data+12,"mntrRGB ",8)&&!memcmp(data+36,"acsp",4);
    CloseHandle(h);return ok;
}
static bool set(const Target& t,const std::wstring& name){
    if(!_wcsicmp(current(t).c_str(),name.c_str())&&!name.empty())return true;
    if(!valid(name))return false;
    auto change=api<HRESULT(WINAPI*)(int,PCWSTR,int,int,LUID,UINT)>("ColorProfileSetDisplayDefaultAssociation");
    auto add=api<HRESULT(WINAPI*)(int,PCWSTR,LUID,UINT,BOOL,BOOL)>("ColorProfileAddDisplayAssociation");
    if(!change)return false;
    HRESULT hr=change(t.scope,name.c_str(),0,4,t.adapter,t.source);
    if(FAILED(hr)&&add)hr=add(t.scope,name.c_str(),t.adapter,t.source,TRUE,FALSE);
    Log((L"ICC "+name+L" HRESULT="+std::to_wstring(hr)).c_str());
    return SUCCEEDED(hr)&&!_wcsicmp(current(t).c_str(),name.c_str());
}
static std::wstring key(std::wstring text){
    CharLowerBuffW(text.data(),(DWORD)text.size());
    unsigned long long h=14695981039346656037ULL;
    for(auto c:text)h=(h^c)*1099511628211ULL;
    return std::to_wstring(h);
}
static std::wstring read(const std::wstring& k){
    wchar_t buf[2048]={};GetPrivateProfileStringW(L"DisplayICC",k.c_str(),L"",buf,2048,iniPath);return buf;
}
static bool write(const std::wstring& k,const std::wstring& v){
    return WritePrivateProfileStringW(L"DisplayICC",k.c_str(),v.empty()?nullptr:v.c_str(),iniPath)!=0;
}
static std::wstring ruleKey(const Config& c){return L"App"+key(c.monitor+L"|"+c.path);}
static std::wstring defaultKey(const Target& t){return L"Default"+key(t.id);}
static std::wstring active,pending;
static ULONGLONG retry=0;
static auto locate=&resolve;
static auto applyProfile=&set;
static auto readProfile=&current;
static auto usable=&valid;
static bool restore(){
    if(pending.empty())return true;
    auto pos=pending.find(L'|');
    if(pos==pending.npos||pos+3>=pending.size()||pending[pos+2]!=L'|'){
        Note(L"ICC 恢复记录无效，未修改色彩设置");retry=GetTickCount64()+30000;return false;
    }
    Config c;c.monitor=pending.substr(0,pos);Target t;
    if(!locate(c,t)||_wcsicmp(t.id.c_str(),c.monitor.c_str())||pending[pos+1]!=L'0'+t.scope||
       !applyProfile(t,pending.substr(pos+3))||!write(L"Recovery",L"")){
        Note(L"ICC 默认配置恢复失败，已保留重试记录");retry=GetTickCount64()+10000;return false;
    }
    pending.clear();active.clear();retry=0;return true;
}
static void sync(const Config* rule){
    if(GetTickCount64()<retry)return;
    auto k=rule?ruleKey(*rule):L"";
    if(!active.empty()&&active==k)return;
    if(!restore()||!rule)return;
    retry=0;
    auto name=read(k);if(name.empty())return;
    Target t;
    if(locate(*rule,t)){
        auto base=read(defaultKey(t));
        if(base.empty())base=readProfile(t);
        if(usable(base)&&usable(name)){
            auto record=t.id+L"|"+std::to_wstring(t.scope)+L"|"+base;
            if(write(L"Recovery",record)&&read(L"Recovery")==record){
                pending=record;
                if(applyProfile(t,name)){active=k;return;}
                restore();
            }
        }
    }
    Note(L"ICC 切换失败，请检查显示器、权限及默认配置");retry=GetTickCount64()+10000;
}
static void menu(HWND owner,const Config& rule,HWND button){
    Target t;
    if(!resolve(rule,t)){MessageBoxW(owner,L"无法定位显示器或读取 Windows 色彩管理范围。请检查复制模式及系统版本。",L"ICC",MB_ICONWARNING);return;}
    auto actual=current(t),base=read(defaultKey(t)),app=read(ruleKey(rule));
    auto dir=directory();std::vector<std::wstring> list;
    WIN32_FIND_DATAW f{};HANDLE search=dir.empty()?INVALID_HANDLE_VALUE:FindFirstFileW((dir+L"*").c_str(),&f);
    if(search!=INVALID_HANDLE_VALUE){
        do{if(valid(f.cFileName))list.emplace_back(f.cFileName);}while(FindNextFileW(search,&f));FindClose(search);
    }
    HMENU root=CreatePopupMenu(),apps=CreatePopupMenu(),defaults=CreatePopupMenu();
    AppendMenuW(root,MF_GRAYED,0,(L"Windows 当前 · "+(actual.empty()?L"未指定":actual)).c_str());
    AppendMenuW(root,MF_GRAYED,0,t.scope?L"当前用户 · SDR":L"系统范围 · SDR");
    AppendMenuW(apps,MF_STRING|(app.empty()?MF_CHECKED:0),1,L"不切换");
    AppendMenuW(defaults,MF_STRING|(base.empty()?MF_CHECKED:0),2,L"恢复启动程序前的 ICC");
    for(size_t i=0;i<list.size();++i){
        auto& n=list[i];
        AppendMenuW(apps,MF_STRING|(!_wcsicmp(app.c_str(),n.c_str())?MF_CHECKED:0),3+2*i,n.c_str());
        AppendMenuW(defaults,MF_STRING|(!_wcsicmp(base.c_str(),n.c_str())?MF_CHECKED:0),4+2*i,n.c_str());
    }
    AppendMenuW(root,MF_POPUP,(UINT_PTR)apps,(L"程序 ICC · "+(app.empty()?L"不切换":app)).c_str());
    AppendMenuW(root,MF_POPUP,(UINT_PTR)defaults,(L"本屏默认 ICC · "+(base.empty()?L"自动恢复":base)).c_str());
    RECT r;GetWindowRect(button,&r);
    int id=TrackPopupMenu(root,TPM_RETURNCMD|TPM_BOTTOMALIGN,r.left,r.top,0,owner,nullptr);
    DestroyMenu(root);if(!id)return;
    std::wstring value=id<3?L"":list[(id-3)/2];
    if(!t.scope&&!value.empty()&&MessageBoxW(owner,L"此显示器使用系统范围的 ICC。自动切换会影响其他用户，是否继续保存？",L"ICC",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return;
    if(id%2&&!value.empty()&&base.empty()&&!valid(actual)){
        MessageBoxW(owner,L"请先在本屏默认 ICC 中指定可恢复的配置。",L"ICC",MB_ICONWARNING);return;
    }
    if(!write(id%2?ruleKey(rule):defaultKey(t),value))
        MessageBoxW(owner,L"ICC 规则保存失败",L"ICC",MB_ICONERROR);
    else Note(L"ICC 已保存，下次启动目标程序时生效");
}
}
