#pragma once
#include <tlhelp32.h>
#include <commdlg.h>
#include <shlobj.h>
#include <objbase.h>
#include <io.h>
#include <set>
#include "Startup.h"
#include "ResolutionPolicy.h"
namespace resolution {
struct Config {bool enabled=false,automatic=true,startup=false,dualMode=false;int platform=2,width=2880,height=2160,refreshHz=0,restoreWidth=0,restoreHeight=0,restoreHz=0;std::wstring path,monitor;};
struct SavedMode {DWORD magic=0x44535532,version=1;wchar_t device[32]={};DEVMODEW mode={};};
static Config config,session;
static Policy policy;
static SavedMode original;
static std::wstring recoveryFile;
static std::wstring status=L"自动切换已关闭";
static ULONGLONG nextPoll=0,retryAt=0,previewUntil=0;
static bool pendingRecovery=false,preview=false;
static HANDLE activeGameProcess=nullptr;
static void ReleaseActiveGameProcess(){if(activeGameProcess){CloseHandle(activeGameProcess);activeGameProcess=nullptr;}}
static unsigned long pollCount=0;
static std::vector<Config> foregroundRules;
static unsigned ruleRevision=0;
static ULONGLONG nextDeltaScan=0;
static Presence ruleDeltaGame=Presence::Unknown,ruleDeltaLauncher=Presence::Unknown;
static std::wstring RulesPath(){return std::wstring(iniPath)+L".rules";}
static bool ParseRestoreMode(const std::wstring& text,Config& rule){
    rule.restoreWidth=rule.restoreHeight=rule.restoreHz=0;
    if(text.empty())return true;
    unsigned width=0,height=0,hz=0;int end=0;
    if(swscanf(text.c_str(),L"%ux%u%n",&width,&height,&end)!=2||end<=0)return false;
    if(text[end]){
        int suffix=0;
        if(text[end]!=L'@'||swscanf(text.c_str()+end+1,L"%u%n",&hz,&suffix)!=1||
           suffix<=0||text[end+1+suffix]||hz<20||hz>1000)return false;
    }
    if(width<320||width>16384||height<200||height>16384)return false;
    rule.restoreWidth=(int)width;rule.restoreHeight=(int)height;rule.restoreHz=(int)hz;
    return true;
}
static std::wstring RestoreModeText(const Config& rule){
    if(!rule.restoreWidth)return L"";
    return std::to_wstring(rule.restoreWidth)+L"x"+std::to_wstring(rule.restoreHeight)+
        (rule.restoreHz?L"@"+std::to_wstring(rule.restoreHz):L"");
}
static bool ParseFallbackModes(const std::wstring& text,std::vector<Config>& modes){
    if(text.empty())return true;
    size_t start=0;
    for(;;){
        const auto end=text.find(L';',start);
        auto token=text.substr(start,end==std::wstring::npos?end:end-start);
        auto first=token.find_first_not_of(L" ");
        if(first==std::wstring::npos)return false;
        token=token.substr(first,token.find_last_not_of(L" ")-first+1);
        Config mode;
        if(!ParseRestoreMode(token,mode)||!mode.restoreWidth||!mode.restoreHz)return false;
        modes.push_back(mode);
        if(end==std::wstring::npos)return true;
        start=end+1;
    }
}
// The ordered recovery table belongs to the display, never to an executable.
static std::vector<Config> fallbackRows;
static bool migrationPending=false;
static std::wstring FallbackPath(){return std::wstring(iniPath)+L".fallback";}
static bool SameFallback(const Config& a,const Config& b){
    return !_wcsicmp(a.monitor.c_str(),b.monitor.c_str())&&a.restoreWidth==b.restoreWidth&&
        a.restoreHeight==b.restoreHeight&&a.restoreHz==b.restoreHz;
}
static bool SaveFallbackRows(const std::vector<Config>& rows){
    const auto path=FallbackPath(),temp=path+L".tmp";
    FILE* file=_wfopen(temp.c_str(),L"wb");
    if(!file)return false;
    bool ok=true;
    for(const auto& mode:rows){
        const auto line=RestoreModeText(mode)+L"\t"+mode.monitor+L"\n";
        if(fwrite(line.data(),sizeof(wchar_t),line.size(),file)!=line.size()){ok=false;break;}
    }
    if(fflush(file)||_commit(_fileno(file)))ok=false;
    if(fclose(file))ok=false;
    if(!ok||!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        DeleteFileW(temp.c_str());return false;
    }
    fallbackRows=rows;migrationPending=false;
    return true;
}
static bool LoadFallbackRows(std::vector<Config>& rows){
    FILE* f=_wfopen(FallbackPath().c_str(),L"rb");
    if(!f)return false;
    std::wstring line;
    wchar_t ch;bool ok=true;
    while(fread(&ch,1,sizeof(ch),f)==sizeof(ch)){
        if(ch!=L'\n'){line+=ch;continue;}
        const auto split=line.find(L'\t');
        Config mode;
        if(split==std::wstring::npos||!ParseRestoreMode(line.substr(0,split),mode)||!mode.restoreHz){
            ok=false;break;
        }
        mode.monitor=line.substr(split+1);rows.push_back(std::move(mode));line.clear();
    }
    ok=ok&&line.empty()&&!ferror(f)&&ftell(f)%sizeof(wchar_t)==0;
    fclose(f);return ok;
}
static std::wstring ModesForMonitor(const std::wstring& monitor,const std::wstring& primaryId=L""){
    std::wstring text;
    for(const auto& row:fallbackRows){
        const auto& target=monitor.empty()?primaryId:monitor;
        const auto& source=row.monitor.empty()?primaryId:row.monitor;
        if(_wcsicmp(source.c_str(),target.c_str()))continue;
        if(!text.empty())text+=L";";
        text+=RestoreModeText(row);
    }
    return text;
}
static void ParseForegroundRule(const wchar_t* text,std::vector<Config>& rules,std::vector<Config>& legacy){
    std::vector<Config> modes;
    unsigned width=0,height=0,automatic=0;int end=0;
    if(swscanf(text,L"%u,%u,%u,%n",&width,&height,&automatic,&end)!=3||
       end<=0||!text[end]||width<320||width>16384||height<200||height>16384||automatic>1)return;
    Config rule;rule.platform=4;rule.enabled=true;rule.path=text+end;
    if(rule.path.rfind(L"@dual:1,",0)==0){rule.dualMode=true;rule.path.erase(0,8);}
    if(rule.path.rfind(L"@modes:",0)==0){
        const auto end=rule.path.find(L',',7);
        if(end==std::wstring::npos)return;
        if(!rule.dualMode||!ParseFallbackModes(rule.path.substr(7,end-7),modes))return;
        rule.path.erase(0,end+1);
    }
    if(rule.path.rfind(L"@restore:",0)==0){
        const auto end=rule.path.find(L',',9);
        if(end==std::wstring::npos||!ParseRestoreMode(rule.path.substr(9,end-9),rule))return;
        rule.path.erase(0,end+1);
    }
    if(rule.path.rfind(L"@monitor:",0)==0){
        const auto end=rule.path.find(L',',9);
        if(end==std::wstring::npos||end==9||end+1==rule.path.size())return;
        rule.monitor=rule.path.substr(9,end-9);
        rule.path.erase(0,end+1);
    }
    if(rule.path.rfind(L"@hz:",0)==0){
        wchar_t* end=nullptr;
        unsigned long hz=wcstoul(rule.path.c_str()+4,&end,10);
        if(end==rule.path.c_str()+4||*end!=L','||!end[1]||hz<20||hz>1000)return;
        rule.refreshHz=(int)hz;
        rule.path=std::wstring(end+1);
    }
    if(rule.path.size()==8&&rule.path.rfind(L"@delta:",0)==0&&rule.path[7]>=L'0'&&rule.path[7]<=L'2'){
        rule.platform=rule.path[7]-L'0';
        rule.path.clear();
    }
    rule.width=(int)width;rule.height=(int)height;rule.automatic=automatic!=0;
    for(auto& m:modes){
        m.monitor=rule.monitor;
        if(std::none_of(legacy.begin(),legacy.end(),[&](const Config& other){return SameFallback(m,other);}))
            legacy.push_back(std::move(m));
    }
    rules.push_back(std::move(rule));
}
static void ReadForegroundRules(){
    std::vector<Config> loaded,legacy;
    const auto path=RulesPath();
    FILE* file=_wfopen(path.c_str(),L"rb");
    if(file){
        // UTF-16LE code units on Windows, one rule per line.
        std::wstring line;
        wchar_t buffer[1024];
        size_t count;
        while((count=fread(buffer,sizeof(wchar_t),1024,file))!=0){
            for(size_t i=0;i<count;++i){
                if(buffer[i]==L'\n'){ParseForegroundRule(line.c_str(),loaded,legacy);line.clear();}
                else line+=buffer[i];
            }
        }
        const bool ok=!ferror(file)&&line.empty();
        fclose(file);
        if(!ok){Log(L"Resolution: could not read the rule file.");return;}
    }else{
        DWORD attributes=GetFileAttributesW(path.c_str());
        if(attributes!=INVALID_FILE_ATTRIBUTES||GetLastError()!=ERROR_FILE_NOT_FOUND){
            Log(L"Resolution: could not open the rule file.");return;
        }
        // Existing installations used at most 24 numbered INI slots.
        for(size_t i=0;i<24;++i){
            const auto key=std::to_wstring(i);
            wchar_t text[1200]={};
            GetPrivateProfileStringW(L"ForegroundResolution",key.c_str(),L"",text,1200,iniPath);
            ParseForegroundRule(text,loaded,legacy);
        }
    }
    std::vector<Config> rows;
    migrationPending=false;
    if(LoadFallbackRows(rows))fallbackRows.swap(rows);
    else if(GetFileAttributesW(FallbackPath().c_str())==INVALID_FILE_ATTRIBUTES&&GetLastError()==ERROR_FILE_NOT_FOUND){
        fallbackRows.swap(legacy);
        if(!fallbackRows.empty()&&!SaveFallbackRows(fallbackRows)){
            migrationPending=true;Log(L"Resolution: could not migrate fallback modes; keeping original rules.");
        }
    }else{
        migrationPending=true;Log(L"Resolution: cannot read fallback table; file retained.");
    }
    foregroundRules.swap(loaded);++ruleRevision;
}
static bool SaveForegroundRules(const std::vector<Config>& rules){
    if(migrationPending)return false;
    const auto path=RulesPath(),temp=path+L".tmp";
    FILE* file=_wfopen(temp.c_str(),L"wb");
    if(!file)return false;
    bool ok=true;
    for(const auto& rule:rules){
        const auto target=rule.platform<3?L"@delta:"+std::to_wstring(rule.platform):rule.path;
        const auto line=std::to_wstring(rule.width)+L","+std::to_wstring(rule.height)+L","+
            std::to_wstring(rule.automatic)+L","+(rule.dualMode?L"@dual:1,":L"")+(rule.restoreWidth?L"@restore:"+RestoreModeText(rule)+L",":L"")+(rule.monitor.empty()?L"":L"@monitor:"+rule.monitor+L",")+(rule.refreshHz?L"@hz:"+std::to_wstring(rule.refreshHz)+L",":L"")+target+L"\n";
        if(fwrite(line.data(),sizeof(wchar_t),line.size(),file)!=line.size()){ok=false;break;}
    }
    if(fflush(file)||_commit(_fileno(file)))ok=false;
    if(fclose(file))ok=false;
    if(ok)ok=MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
    if(!ok){DeleteFileW(temp.c_str());return false;}
    foregroundRules=rules;++ruleRevision;
    nextPoll=retryAt=nextDeltaScan=0;
    return true;
}
static const Config* MatchForegroundRule(const std::wstring& path){
    if(path.empty())return nullptr;
    for(const auto& rule:foregroundRules)if(!_wcsicmp(rule.path.c_str(),path.c_str()))return &rule;
    return nullptr;
}
static std::wstring ForegroundExecutable(){
    static HWND previousWindow=nullptr;
    static DWORD previousPid=0;
    static ULONGLONG checkedAt=0;
    static std::wstring cachedPath;
    const HWND window=GetForegroundWindow();
    DWORD pid=0;GetWindowThreadProcessId(window,&pid);
    if(!pid||pid==GetCurrentProcessId())return L"";
    const auto now=GetTickCount64();
    if(window==previousWindow&&pid==previousPid&&now-checkedAt<2000)return cachedPath;
    previousWindow=window;previousPid=pid;checkedAt=now;cachedPath.clear();
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process)return L"";
    wchar_t path[1024];DWORD size=1024;
    if(QueryFullProcessImageNameW(process,0,path,&size))cachedPath.assign(path,size);
    CloseHandle(process);
    return cachedPath;
}
static void Fields(DEVMODEW& m){m.dmSize=sizeof(m);m.dmDriverExtra=0;m.dmFields=DM_BITSPERPEL|DM_PELSWIDTH|DM_PELSHEIGHT|DM_DISPLAYFLAGS|DM_DISPLAYFREQUENCY;}
static void Note(const std::wstring& text){status=text;Log((L"Resolution: "+text).c_str());}
struct MonitorChoice {std::wstring id,device,label;};
static std::vector<MonitorChoice> Monitors(){
    std::vector<MonitorChoice> result;
    for(DWORD i=0;;++i){
        DISPLAY_DEVICEW adapter={};adapter.cb=sizeof(adapter);
        if(!EnumDisplayDevicesW(NULL,i,&adapter,0))break;
        if(!(adapter.StateFlags&DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))continue;
        DISPLAY_DEVICEW monitor={};monitor.cb=sizeof(monitor);
        for(DWORD j=0;EnumDisplayDevicesW(adapter.DeviceName,j,&monitor,EDD_GET_DEVICE_INTERFACE_NAME);++j){
            if((monitor.StateFlags&DISPLAY_DEVICE_ACTIVE)&&monitor.DeviceID[0]){
                std::wstring label=monitor.DeviceString;
                label+=L" ("+std::wstring(adapter.DeviceName+4)+L")";
                if(adapter.StateFlags&DISPLAY_DEVICE_PRIMARY_DEVICE)label+=L" · 主屏";
                result.push_back({monitor.DeviceID,adapter.DeviceName,std::move(label)});
                break;
            }
            monitor={};monitor.cb=sizeof(monitor);
        }
    }
    return result;
}
static bool CurrentDevice(const wchar_t* device,SavedMode& saved){
    if(!device||!*device||wcslen(device)>=32)return false;
    saved={};wcscpy(saved.device,device);
    saved.mode.dmSize=sizeof(saved.mode);
    return EnumDisplaySettingsExW(saved.device,ENUM_CURRENT_SETTINGS,&saved.mode,0)!=FALSE;
}
static bool Current(SavedMode& saved){
    for(DWORD i=0;;++i){
        DISPLAY_DEVICEW adapter={};adapter.cb=sizeof(adapter);
        if(!EnumDisplayDevicesW(NULL,i,&adapter,0))return false;
        if(adapter.StateFlags&DISPLAY_DEVICE_PRIMARY_DEVICE)return CurrentDevice(adapter.DeviceName,saved);
    }
}
struct DisplayBackend {
    bool (*current)(SavedMode&)=Current;
    decltype(&EnumDisplaySettingsExW) enumerate=EnumDisplaySettingsExW;
    decltype(&ChangeDisplaySettingsExW) change=ChangeDisplaySettingsExW;
};
static DisplayBackend display;
static bool CurrentFor(const Config& cfg,SavedMode& saved){
    if(cfg.monitor.empty())return display.current(saved);
    for(const auto& monitor:Monitors())
        if(!_wcsicmp(cfg.monitor.c_str(),monitor.id.c_str()))return CurrentDevice(monitor.device.c_str(),saved);
    return false;
}
#include "DisplayICC.h"
static bool LoadRecovery(SavedMode& saved,std::wstring* fallback=nullptr){
    FILE* f=_wfopen(recoveryFile.c_str(),L"rb");if(!f)return false;
    bool ok=fread(&saved,1,sizeof(saved),f)==sizeof(saved);
    std::wstring modes;
    wchar_t extra[512];size_t bytes;
    while((bytes=fread(extra,1,sizeof(extra),f))!=0){
        if(bytes%sizeof(wchar_t)){ok=false;break;}
        modes.append(extra,bytes/sizeof(wchar_t));
    }
    ok=ok&&!ferror(f);
    fclose(f);
    std::vector<Config> validated;
    ok=ok&&ParseFallbackModes(modes,validated);
    if(ok&&fallback)*fallback=std::move(modes);
    return ok&&saved.magic==0x44535532&&saved.version==1&&saved.device[0]&&saved.device[31]==0&&
        saved.mode.dmSize==sizeof(DEVMODEW)&&saved.mode.dmPelsWidth>=320&&saved.mode.dmPelsWidth<=16384&&
        saved.mode.dmPelsHeight>=200&&saved.mode.dmPelsHeight<=16384&&saved.mode.dmBitsPerPel>=16;
}
static bool SaveRecovery(const SavedMode& saved,const std::wstring& fallback=L""){
    std::wstring temp=recoveryFile+L".tmp";FILE* f=_wfopen(temp.c_str(),L"wb");if(!f)return false;
    bool ok=fwrite(&saved,1,sizeof(saved),f)==sizeof(saved)&&
        fwrite(fallback.data(),sizeof(wchar_t),fallback.size(),f)==fallback.size();
    if(fflush(f)||_commit(_fileno(f)))ok=false;if(fclose(f))ok=false;
    if(ok)ok=MoveFileExW(temp.c_str(),recoveryFile.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
    if(!ok)DeleteFileW(temp.c_str());return ok;
}
static void ReadConfig(){
    config.enabled=GetPrivateProfileIntW(L"Resolution",L"Enabled",0,iniPath)!=0;
    config.automatic=GetPrivateProfileIntW(L"Resolution",L"Auto4x3",1,iniPath)!=0;
    config.platform=Clamp(GetPrivateProfileIntW(L"Resolution",L"Platform",2,iniPath),0,4);
    config.width=GetPrivateProfileIntW(L"Resolution",L"Width",2880,iniPath);
    config.height=GetPrivateProfileIntW(L"Resolution",L"Height",2160,iniPath);
    config.refreshHz=GetPrivateProfileIntW(L"Resolution",L"RefreshHz",0,iniPath);
    if(config.refreshHz<20||config.refreshHz>1000)config.refreshHz=0;
    wchar_t path[1024];GetPrivateProfileStringW(L"Resolution",L"Program",L"",path,1024,iniPath);config.path=path;GetPrivateProfileStringW(L"Resolution",L"Monitor",L"",path,1024,iniPath);config.monitor=path;
}
static bool SaveConfig(const Config& value){
    if(value.platform<0||value.platform>4||value.width<320||value.width>16384||value.height<200||value.height>16384)return false;
    auto put=[&](const wchar_t* k,const std::wstring& v){return WritePrivateProfileStringW(L"Resolution",k,v.c_str(),iniPath)!=FALSE;};
    if(!put(L"Monitor",value.monitor)||!put(L"Program",value.path)||!put(L"Platform",std::to_wstring(value.platform))||
        !put(L"RefreshHz",std::to_wstring(value.refreshHz))||!put(L"Auto4x3",std::to_wstring(value.automatic))||!put(L"Width",std::to_wstring(value.width))||
        !put(L"Height",std::to_wstring(value.height)))return false;
    if(!put(L"Enabled",std::to_wstring(value.enabled)))return false;
    config=value;nextPoll=0;retryAt=0;
    Note(policy.active&&session.platform!=4?L"设置已保存，本次目标退出并恢复后使用新配置":config.enabled?L"自动切换已启用，等待目标程序":L"自动切换已关闭");return true;
}
static bool Calculate4x3(DWORD desktopHeight,int& width,int& height){
    if(desktopHeight<200||desktopHeight>12288||desktopHeight%3)return false;
    height=(int)desktopHeight;
    width=height/3*4;
    return width>=320;
}
static bool FindMode(const Config& cfg,SavedMode& before,DEVMODEW& target,LONG& code,const SavedMode* baseline=nullptr){
    code=DISP_CHANGE_BADMODE;
    if(baseline)before=*baseline;
    else if(!CurrentFor(cfg,before)){code=DISP_CHANGE_FAILED;return false;}
    int width=cfg.width,height=cfg.height;
    if(cfg.automatic&&!Calculate4x3(before.mode.dmPelsHeight,width,height)){code=-100;return false;}
    if(width<320||width>16384||height<200||height>16384){code=-101;return false;}
    bool found=false;long diff=LONG_MAX;DEVMODEW mode={};
    for(DWORD i=0;;++i){mode={};mode.dmSize=sizeof(mode);if(!display.enumerate(before.device,i,&mode,0))break;
        if(mode.dmPelsWidth!=(DWORD)width||mode.dmPelsHeight!=(DWORD)height||mode.dmBitsPerPel!=before.mode.dmBitsPerPel)continue;
        if(cfg.refreshHz&&mode.dmDisplayFrequency!=(DWORD)cfg.refreshHz)continue;
        long delta=labs((long)mode.dmDisplayFrequency-(long)before.mode.dmDisplayFrequency);
        if(!found||delta<diff){target=mode;diff=delta;found=true;}
    }
    if(!found){target=before.mode;target.dmPelsWidth=width;target.dmPelsHeight=height;if(cfg.refreshHz)target.dmDisplayFrequency=(DWORD)cfg.refreshHz;}
    Fields(target);code=display.change(before.device,&target,NULL,CDS_TEST,NULL);return code==DISP_CHANGE_SUCCESSFUL;
}
static std::wstring DescribeMode(const DEVMODEW& mode){
    return std::to_wstring(mode.dmPelsWidth)+L"x"+std::to_wstring(mode.dmPelsHeight)+
        L" @ "+std::to_wstring(mode.dmDisplayFrequency)+L" Hz / "+
        std::to_wstring(mode.dmBitsPerPel)+L" bpp, flags="+std::to_wstring(mode.dmDisplayFlags);
}
static const wchar_t* DisplayResult(LONG code){
    switch(code){
    case DISP_CHANGE_SUCCESSFUL:return L"DISP_CHANGE_SUCCESSFUL";
    case DISP_CHANGE_RESTART:return L"DISP_CHANGE_RESTART";
    case DISP_CHANGE_FAILED:return L"DISP_CHANGE_FAILED";
    case DISP_CHANGE_BADMODE:return L"DISP_CHANGE_BADMODE";
    case DISP_CHANGE_NOTUPDATED:return L"DISP_CHANGE_NOTUPDATED";
    case DISP_CHANGE_BADFLAGS:return L"DISP_CHANGE_BADFLAGS";
    case DISP_CHANGE_BADPARAM:return L"DISP_CHANGE_BADPARAM";
    case DISP_CHANGE_BADDUALVIEW:return L"DISP_CHANGE_BADDUALVIEW";
    default:return L"Unknown";
    }
}
static void LogRestoreDetails(const SavedMode& saved,LONG code){
    static std::wstring previousFailure;
    static ULONGLONG lastFailureAt=0;
    static unsigned suppressed=0;
    DEVMODEW actual={};actual.dmSize=sizeof(actual);
    const bool available=display.enumerate(saved.device,ENUM_CURRENT_SETTINGS,&actual,0)!=FALSE;
    auto line=L"Resolution restore: device="+std::wstring(saved.device)+
        L"; target="+DescribeMode(saved.mode)+L"; readback="+
        (available?DescribeMode(actual):L"unavailable")+L"; result="+DisplayResult(code)+
        L" ("+std::to_wstring(code)+L")";
    const auto now=GetTickCount64();
    if(code!=DISP_CHANGE_SUCCESSFUL&&line==previousFailure&&now-lastFailureAt<60000){
        ++suppressed;return;
    }
    if(suppressed){line+=L"; repeated failures suppressed="+std::to_wstring(suppressed);suppressed=0;}
    if(code==DISP_CHANGE_SUCCESSFUL){
        previousFailure.clear();
        if(available&&(saved.mode.dmPelsWidth!=actual.dmPelsWidth||
           saved.mode.dmPelsHeight!=actual.dmPelsHeight||
           saved.mode.dmDisplayFrequency!=actual.dmDisplayFrequency))
            line+=L"; warning=driver accepted, readback differs";
    }else{
        previousFailure=L"Resolution restore: device="+std::wstring(saved.device)+
            L"; target="+DescribeMode(saved.mode)+L"; readback="+
            (available?DescribeMode(actual):L"unavailable")+L"; result="+DisplayResult(code)+
            L" ("+std::to_wstring(code)+L")";
        lastFailureAt=now;
        std::vector<DWORD> rates;
        for(DWORD i=0;i<4096;++i){
            DEVMODEW mode={};mode.dmSize=sizeof(mode);
            if(!display.enumerate(saved.device,i,&mode,0))break;
            if(mode.dmPelsWidth==saved.mode.dmPelsWidth&&mode.dmPelsHeight==saved.mode.dmPelsHeight&&
               mode.dmBitsPerPel==saved.mode.dmBitsPerPel)rates.push_back(mode.dmDisplayFrequency);
        }
        std::sort(rates.begin(),rates.end());rates.erase(std::unique(rates.begin(),rates.end()),rates.end());
        line+=L"; supported Hz at target size/depth=";
        if(rates.empty())line+=L"none reported";
        else for(size_t i=0;i<rates.size();++i){if(i)line+=L",";line+=std::to_wstring(rates[i]);}
    }
    Log(line.c_str());
}
static bool Restore(){
    SavedMode saved;std::wstring fallback;if(!LoadRecovery(saved,&fallback)){Note(L"恢复记录缺失或损坏；保持当前显示模式");return false;}
    Fields(saved.mode);LONG code=display.change(saved.device,&saved.mode,NULL,0,NULL);
    LogRestoreDetails(saved,code);
    if(code!=DISP_CHANGE_SUCCESSFUL&&!fallback.empty()){
        std::vector<Config> modes;
        ParseFallbackModes(fallback,modes);
        for(const auto& mode:modes){
            SavedMode candidate=saved;
            candidate.mode.dmPelsWidth=mode.restoreWidth;
            candidate.mode.dmPelsHeight=mode.restoreHeight;
            candidate.mode.dmDisplayFrequency=mode.restoreHz;
            Fields(candidate.mode);
            const LONG test=display.change(candidate.device,&candidate.mode,NULL,CDS_TEST,NULL);
            if(test!=DISP_CHANGE_SUCCESSFUL){LogRestoreDetails(candidate,test);continue;}
            code=display.change(candidate.device,&candidate.mode,NULL,0,NULL);
            LogRestoreDetails(candidate,code);
            if(code==DISP_CHANGE_SUCCESSFUL){saved=candidate;break;}
        }
    }
    if(code!=DISP_CHANGE_SUCCESSFUL){status=L"恢复失败，记录已保留，代码 "+std::to_wstring(code);return false;}
    if(!DeleteFileW(recoveryFile.c_str())){Note(L"模式已恢复，但恢复记录无法清除；自动切换暂停");pendingRecovery=true;return false;}
    preview=false;previewUntil=0;pendingRecovery=false;policy.active=false;ReleaseActiveGameProcess();
    Note(L"已恢复为 "+std::to_wstring(saved.mode.dmPelsWidth)+L" × "+std::to_wstring(saved.mode.dmPelsHeight)+L" @ "+std::to_wstring(saved.mode.dmDisplayFrequency)+L" Hz");return true;
}
// Keep the original recovery file intact if a launcher or game resets the desktop.
static DEVMODEW activeTarget{};
static ULONGLONG verifyAt=0,fastUntil=0;
static unsigned repairs=0;
static bool SameTarget(const DEVMODEW& a,const DEVMODEW& b){
    return a.dmPelsWidth==b.dmPelsWidth&&a.dmPelsHeight==b.dmPelsHeight&&
           a.dmDisplayFrequency==b.dmDisplayFrequency&&a.dmBitsPerPel==b.dmBitsPerPel;
}
static void ArmVerification(const DEVMODEW& mode){
    activeTarget=mode;repairs=0;verifyAt=GetTickCount64()+1500;fastUntil=verifyAt+30000;
    SavedMode current;
    if(CurrentFor(session,current)&&!_wcsicmp(current.device,original.device)){
        Log((L"Resolution apply: target="+DescribeMode(mode)+L"; readback="+DescribeMode(current.mode)+L"; exe="+session.path).c_str());
        Note(SameTarget(mode,current.mode)?L"已切换为 "+DescribeMode(mode):L"显示模式未生效，等待复查");
    }else Note(L"已提交显示模式，等待复查");
}
static void VerifyActiveMode(ULONGLONG now){
    if(!verifyAt||now<verifyAt||!policy.active||!config.enabled)return;
    verifyAt=now+(now<fastUntil?3000:30000);
    SavedMode actual;
    if(!CurrentFor(session,actual)||_wcsicmp(actual.device,original.device))return;
    if(SameTarget(actual.mode,activeTarget))return;
    if(repairs>=3){
        verifyAt=0;Note(L"显示模式反复被重置，已停止重试，退出时仍将恢复");return;
    }
    if(!Exists(recoveryFile))return;
    auto mode=activeTarget;
    ++repairs;verifyAt=now+5000;
    LONG code=display.change(actual.device,&mode,NULL,CDS_TEST,NULL);
    if(code==DISP_CHANGE_SUCCESSFUL)code=display.change(actual.device,&mode,NULL,0,NULL);
    SavedMode after;
    bool read=CurrentFor(session,after)&&!_wcsicmp(actual.device,after.device);
    Log((L"Resolution retry "+std::to_wstring(repairs)+L": exe="+session.path+L"; previous="+DescribeMode(actual.mode)+
        L"; target="+DescribeMode(activeTarget)+L"; result="+DisplayResult(code)+L"; readback="+
        (read?DescribeMode(after.mode):L"unavailable")).c_str());
    Note(read&&SameTarget(after.mode,activeTarget)?L"已重新应用 "+DescribeMode(activeTarget):L"显示模式重试未生效");
}
static bool Apply(const Config& value,bool isPreview){
    if(Exists(recoveryFile)){pendingRecovery=true;Note(L"存在恢复记录，请先恢复原显示模式");return false;}
    SavedMode before;DEVMODEW target;LONG code;
    if(!FindMode(value,before,target,code)){Note(L"目标显示模式未通过验证，代码 "+std::to_wstring(code));return false;}
    std::wstring fallback;
    if(!isPreview&&!fallbackRows.empty()){
        // A named primary display and the default-primary alias share the same queue.
        std::wstring primaryId;
        SavedMode primary;
        if(value.monitor.empty()){
            for(const auto& choice:Monitors())
                if(!_wcsicmp(choice.device.c_str(),before.device)){primaryId=choice.id;break;}
        }else if(display.current(primary)&&!_wcsicmp(primary.device,before.device)){
            primaryId=value.monitor;
        }
        fallback=ModesForMonitor(value.monitor,primaryId);
    }
    const bool explicitRestore=value.restoreWidth&&!isPreview;
    SavedMode recovery=before;
    if(explicitRestore){
        Config desired=value;desired.automatic=false;
        desired.width=value.restoreWidth;desired.height=value.restoreHeight;desired.refreshHz=value.restoreHz;
        if(!FindMode(desired,recovery,recovery.mode,code,&before)){
            if(fallback.empty()){
                Note(L"指定的恢复模式未通过驱动验证，未切换游戏分辨率，代码 "+std::to_wstring(code));return false;
            }
            recovery=before;
            recovery.mode.dmPelsWidth=desired.width;recovery.mode.dmPelsHeight=desired.height;
            if(desired.refreshHz)recovery.mode.dmDisplayFrequency=desired.refreshHz;
        }
    }
    if(!explicitRestore&&target.dmPelsWidth==before.mode.dmPelsWidth&&target.dmPelsHeight==before.mode.dmPelsHeight&&target.dmDisplayFrequency==before.mode.dmDisplayFrequency){Note(L"当前模式已是目标模式，无需切换");return false;}
    if(!SaveRecovery(before,fallback)){Note(L"无法保存恢复记录，已取消切换");return false;}
    original=before;session=value;
    code=display.change(before.device,&target,NULL,0,NULL);
    if(code!=DISP_CHANGE_SUCCESSFUL){pendingRecovery=true;Note(L"切换失败，尝试恢复，代码 "+std::to_wstring(code));Restore();return false;}
    if(explicitRestore&&!SaveRecovery(recovery,fallback)){
        pendingRecovery=true;
        Note(L"无法保存指定的恢复模式，尝试恢复切换前的模式");
        Restore();return false;
    }
    preview=isPreview;previewUntil=isPreview?GetTickCount64()+15000:0;
    if(isPreview)Note(L"试用中，15 秒后自动恢复");
    else ArmVerification(target);
    return true;
}
// Retain the original recovery record while moving between active rules.
static bool SwitchActiveRule(const Config& value){
    SavedMode baseline,current;
    if(!LoadRecovery(baseline)){
        pendingRecovery=true;
        Note(L"恢复记录缺失或损坏，已暂停自动切换");
        return false;
    }
    if(!CurrentFor(value,current)){
        Note(L"目标显示器不可用，尝试恢复原显示模式");
        Restore();return false;
    }
    if(_wcsicmp(current.device,baseline.device)||session.restoreWidth||value.restoreWidth||_wcsicmp(session.monitor.c_str(),value.monitor.c_str())){
        if(!Restore()||!Apply(value,false))return false;
        policy.active=true;
        return true;
    }
    DEVMODEW target={};LONG code;
    if(!FindMode(value,baseline,target,code,&baseline)){
        Note(L"新规则未通过模式验证，代码 "+std::to_wstring(code));
        Restore();
        return false;
    }
    const auto& actual=current.mode;
    const bool sameMode=target.dmPelsWidth==actual.dmPelsWidth&&target.dmPelsHeight==actual.dmPelsHeight&&
        target.dmDisplayFrequency==actual.dmDisplayFrequency&&target.dmBitsPerPel==actual.dmBitsPerPel;
    if(!sameMode){
        code=display.change(baseline.device,&target,NULL,0,NULL);
        if(code!=DISP_CHANGE_SUCCESSFUL){
            Note(L"切换新规则失败，代码 "+std::to_wstring(code));
            Restore();
            return false;
        }
    }
    session=value;
    ArmVerification(target);
    return true;
}
struct ProcessInfo {std::wstring name,path;DWORD session=0;bool identifiable=false;DWORD pid=0;};
static Presence MatchPath(const Config& cfg,const std::vector<ProcessInfo>& entries,DWORD ownSession){
    size_t slash=cfg.path.find_last_of(L"\\/");const wchar_t* name=cfg.path.c_str()+(slash==std::wstring::npos?0:slash+1);
    if(!*name)return Presence::Unknown;bool unknown=false;
    for(const auto& p:entries){if(_wcsicmp(name,p.name.c_str()))continue;
        if(!p.identifiable){unknown=true;continue;}if(p.session!=ownSession)continue;
        if(!_wcsicmp(cfg.path.c_str(),p.path.c_str()))return Presence::Present;
    }return unknown?Presence::Unknown:Presence::Absent;
}
static bool Scan(const Config& cfg,Presence& game,Presence& launcher){
    DWORD ownSession;if(!ProcessIdToSessionId(GetCurrentProcessId(),&ownSession))return false;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W item={};item.dwSize=sizeof(item);bool ok=Process32FirstW(snapshot,&item)!=FALSE;
    game=launcher=Presence::Absent;std::vector<ProcessInfo> entries;
    size_t slash=cfg.path.find_last_of(L"\\/");std::wstring base=cfg.path.substr(slash==std::wstring::npos?0:slash+1);
    if(ok)do{
        bool isGame=!_wcsicmp(item.szExeFile,L"DeltaForceClient-Win64-Shipping.exe");
        bool isLauncher=(cfg.platform==0||cfg.platform==1)&&(!_wcsicmp(item.szExeFile,L"df_launcher.exe")||(cfg.platform==1&&!_wcsicmp(item.szExeFile,L"delta_force_launcher.exe")));
        bool isCustom=cfg.platform==3&&!_wcsicmp(item.szExeFile,base.c_str());
        if(!isGame&&!isLauncher&&!isCustom)continue;
        DWORD sid=0;bool knownSession=ProcessIdToSessionId(item.th32ProcessID,&sid)!=FALSE;
        if(knownSession&&sid!=ownSession)continue;
        if(cfg.platform!=3){if(isGame)game=knownSession?Presence::Present:Presence::Unknown;if(isLauncher)launcher=knownSession?Presence::Present:Presence::Unknown;continue;}
        if(isCustom){ProcessInfo info;info.name=item.szExeFile;info.session=sid;
            HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,item.th32ProcessID);
            if(process){wchar_t path[1024];DWORD length=1024;
                if(knownSession&&QueryFullProcessImageNameW(process,0,path,&length)){info.path=path;info.identifiable=true;}CloseHandle(process);}
            else if(GetLastError()==ERROR_INVALID_PARAMETER)continue;
            entries.push_back(info);
        }
    }while(Process32NextW(snapshot,&item));
    DWORD end=GetLastError();CloseHandle(snapshot);if(!ok||end!=ERROR_NO_MORE_FILES)return false;
    if(cfg.platform==3){game=MatchPath(cfg,entries,ownSession);launcher=Presence::Absent;}return true;
}
static std::wstring (*foregroundExecutable)()=ForegroundExecutable;
static bool (*scanProcesses)(const Config&,Presence&,Presence&)=Scan;
static bool ScanRuleProcesses(std::vector<ProcessInfo>& entries,DWORD& ownSession){
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&ownSession))return false;
    struct IgnoreCase {
        using is_transparent=void;
        bool operator()(const std::wstring& a,const std::wstring& b)const{return (*this)(a.c_str(),b.c_str());}
        bool operator()(const std::wstring& a,const wchar_t* b)const{return (*this)(a.c_str(),b);}
        bool operator()(const wchar_t* a,const std::wstring& b)const{return (*this)(a,b.c_str());}
        bool operator()(const wchar_t* a,const wchar_t* b)const{return _wcsicmp(a,b)<0;}
    };
    static std::set<std::wstring,IgnoreCase> names;
    static unsigned indexedRevision=UINT_MAX;
    auto basename=[](const Config& rule){
        const auto slash=rule.path.find_last_of(L"\\/");
        return rule.path.c_str()+(slash==std::wstring::npos?0:slash+1);
    };
    if(indexedRevision!=ruleRevision){
        names.clear();
        for(const auto& rule:foregroundRules)if(!rule.path.empty())names.emplace(basename(rule));
        indexedRevision=ruleRevision;
    }
    const wchar_t* activeName=policy.active?basename(session):L"";
    if((!config.enabled||names.empty())&&!*activeName)return true;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W item={sizeof(item)};
    bool ok=Process32FirstW(snapshot,&item)!=FALSE;
    if(ok)do{
        if((!config.enabled||!names.count(item.szExeFile))&&_wcsicmp(activeName,item.szExeFile))continue;
        ProcessInfo info;info.name=item.szExeFile;info.pid=item.th32ProcessID;
        const bool known=ProcessIdToSessionId(item.th32ProcessID,&info.session)!=FALSE;
        if(known&&info.session!=ownSession)continue;
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,item.th32ProcessID);
        if(process){
            wchar_t path[1024];DWORD size=1024;
            if(known&&QueryFullProcessImageNameW(process,0,path,&size)){info.path.assign(path,size);info.identifiable=true;}
            CloseHandle(process);
        }else if(GetLastError()==ERROR_INVALID_PARAMETER)continue;
        entries.push_back(std::move(info));
    }while(Process32NextW(snapshot,&item));
    const DWORD end=GetLastError();CloseHandle(snapshot);
    return ok&&end==ERROR_NO_MORE_FILES;
}
static bool (*scanRuleProcesses)(std::vector<ProcessInfo>&,DWORD&)=ScanRuleProcesses;
static void WatchActiveGame(const std::vector<ProcessInfo>& entries,DWORD ownSession){
    for(const auto& entry:entries){
        if(!entry.pid||!entry.identifiable||entry.session!=ownSession||
           _wcsicmp(entry.path.c_str(),session.path.c_str()))continue;
        HANDLE process=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.pid);
        if(!process)continue;
        wchar_t path[1024];DWORD length=1024;
        if(QueryFullProcessImageNameW(process,0,path,&length)&&!_wcsicmp(path,session.path.c_str())&&
           WaitForSingleObject(process,0)==WAIT_TIMEOUT){
            activeGameProcess=process;return;
        }
        CloseHandle(process);
    }
}
static void Tick(){
    ULONGLONG now=GetTickCount64();
    if((!config.enabled||icc::active.empty())&&!icc::pending.empty())icc::sync(nullptr);
    if(preview){if(now>=previewUntil&&now>=retryAt){if(!Restore())retryAt=now+3000;}return;}
    if(pendingRecovery)return;
    if((policy.active&&session.platform==4)||(!policy.active&&config.platform==4)){
        if((!config.enabled&&!policy.active)||now<nextPoll)return;
        nextPoll=now+1000;
        if(now<retryAt)return;
        if(activeGameProcess){
            if(policy.active&&config.enabled&&WaitForSingleObject(activeGameProcess,0)==WAIT_TIMEOUT){VerifyActiveMode(now);if(icc::retry)icc::sync(&session);return;}
            ReleaseActiveGameProcess();
        }
        static std::vector<ProcessInfo> entries;entries.clear();DWORD ownSession=0;
        if(!scanRuleProcesses(entries,ownSession))return;
        if(policy.active&&config.enabled){
            const auto state=MatchPath(session,entries,ownSession);
            if(state==Presence::Present){WatchActiveGame(entries,ownSession);VerifyActiveMode(now);if(icc::retry)icc::sync(&session);}
            if(state!=Presence::Absent)return;
        }
        const Config* match=nullptr;
        if(config.enabled&&!entries.empty()){
            for(const auto& rule:foregroundRules){
                if(rule.path.empty()||MatchPath(rule,entries,ownSession)!=Presence::Present)continue;
                if(!match){match=&rule;continue;}
                const auto* foreground=MatchForegroundRule(foregroundExecutable());
                if(foreground&&MatchPath(*foreground,entries,ownSession)==Presence::Present)match=foreground;
                break;
            }
        }
        if(policy.active){
            if(match){if(!SwitchActiveRule(*match))retryAt=now+3000;}
            else if(!Restore())retryAt=now+5000;
        }else if(match){
            if(Apply(*match,false))policy.active=true;
            else retryAt=now+3000;
        }
        icc::sync(match);
        return;
    }
    if(pendingRecovery||(!config.enabled&&!policy.active)||now<nextPoll||now<retryAt)return;
    ++pollCount;nextPoll=now+(policy.active?1000:2000);
    const Config& cfg=policy.active?session:config;Presence game,launcher;
    if(!scanProcesses(cfg,game,launcher)){retryAt=now+5000;Note(L"进程枚举失败，保持当前显示模式");return;}
    if(config.platform==4&&cfg.platform<3){
        ruleDeltaGame=game;ruleDeltaLauncher=launcher;nextDeltaScan=now+1000;
    }
    Action action=policy.Decide(config.enabled,cfg.platform,game,launcher);
    if(game==Presence::Unknown&&action==Action::None){status=L"无法确认同名进程路径，保持当前显示模式";return;}
    if(action==Action::Apply){if(Apply(cfg,false))policy.Applied(game);else retryAt=now+30000;}
    if(action==Action::Restore){if(Restore())policy.Restored(launcher);else retryAt=now+5000;}
}
static void MigrateSingleRule(){
    if(config.platform==4)return;
    if(GetPrivateProfileIntW(L"Resolution",L"Platform",UINT(-1),iniPath)!=UINT(-1)&&
       (config.platform<3||!config.path.empty())){
        Config legacy=config;
        if(legacy.platform==3)legacy.platform=4;
        else legacy.path.clear();
        const auto existing=std::find_if(foregroundRules.begin(),foregroundRules.end(),[&](const Config& rule){
            return legacy.platform<3?rule.platform<3:
                rule.platform==4&&!_wcsicmp(rule.path.c_str(),legacy.path.c_str());
        });
        if(existing==foregroundRules.end())foregroundRules.push_back(std::move(legacy));
        else if(config.enabled)*existing=std::move(legacy);
        if(SaveForegroundRules(foregroundRules))
            WritePrivateProfileStringW(L"Resolution",L"Platform",L"4",iniPath);
    }
    config.platform=4;
}
static void Init(){
    icc::pending=icc::read(L"Recovery");if(!icc::pending.empty())icc::restore();
    recoveryFile=std::wstring(folder)+L"\\display-recovery.bin";ReadConfig();ReadForegroundRules();MigrateSingleRule();pendingRecovery=Exists(recoveryFile);
    if(pendingRecovery){Note(L"发现未恢复记录，请打开分辨率板块恢复");return;}
    HANDLE legacy=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\DeltaResolutionWatcher");
    if(legacy){CloseHandle(legacy);config.enabled=false;Note(L"旧版分辨率工具正在运行，请先退出旧版");return;}
    status=config.enabled?L"自动切换已启用，等待目标程序":L"自动切换已关闭";
}
static void Shutdown(){if(policy.active||preview)Restore();icc::restore();ReleaseActiveGameProcess();if(icc::module){FreeLibrary(icc::module);icc::module=nullptr;}}
}
