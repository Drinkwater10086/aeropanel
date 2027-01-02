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

static HWND panel, picker, sensorList;
static int settingsSection=0;
static bool settingsFullscreen=false;
static bool settingsDragging=false, settingsLayoutQueued=false;
static constexpr UINT_PTR settingsLayoutTimer=2;
static constexpr UINT settingsLayoutDelayMs=32;
static WINDOWPLACEMENT settingsPlacement={sizeof(WINDOWPLACEMENT)};
static LONG_PTR settingsWindowStyle=0;
static HFONT fontHandle;
static HFONT settingsFont=NULL,settingsPreviewFont=NULL;
static int settingsFontPixels=0;
static HFONT osdFont, graphValueFont;
static HBRUSH settingsBrush;
static HINSTANCE appInstance;
static wchar_t iniPath[MAX_PATH], logPath[MAX_PATH], folder[MAX_PATH];
static int xPos=0,yPos=0,panelWidth=700,panelHeight=420,interval=1000,scrollRow=0;
static bool drawGraphs=true;
static bool transparentBackground=true,compactStyle=true,panelVisible=true,clickThrough=true;
static int fontSize=26;
static HDC layerDC=NULL;
static HBITMAP layerBitmap=NULL,previousBitmap=NULL;
static int layerWidth=0,layerHeight=0;
static HICON trayIcon=NULL;
static NOTIFYICONDATAW trayData={};
static bool trayAdded=false;
static UINT taskbarCreated=0;
static const UINT TRAY_MESSAGE=WM_APP+10;
static const COLORREF TRANSPARENT_KEY=RGB(1,2,3);
static void RefreshPanel();
static void ShowMenu();
static ULONGLONG quitAt=0;
static std::wstring statusText;
static std::wstring hardwareCaption=L"Source: LibreHardwareMonitor";
struct Sensor {
    std::wstring name,units;
    std::wstring key;
    DWORD source,gpu,flags;
    float value;
    bool valid,selected;
};
static std::vector<Sensor> sensors, pickerSnapshot;
static std::map<std::wstring,std::vector<float>> history;
static DWORD updateCount=0;
static int Setting(const wchar_t* name,int fallback) {
    return (int)GetPrivateProfileIntW(L"Window",name,fallback,iniPath);
}
static int Clamp(int v,int low,int high) {return v<low?low:(v>high?high:v);}
static std::wstring Wide(const char* p,size_t cap) {
    size_t n=0;while(n<cap && p[n])++n;
    int len=MultiByteToWideChar(CP_ACP,0,p,(int)n,NULL,0);
    std::wstring text(len,L' ');
    if(len)MultiByteToWideChar(CP_ACP,0,p,(int)n,&text[0],len);
    return text;
}
static void Log(const wchar_t* text) {
    FILE* f=_wfopen(logPath,L"a, ccs=UTF-8");if(f){fwprintf(f,L"%ls\n",text);fclose(f);}
}
#include "CaptureRuntime.h"
#include "ApiRuntime.h"
#include "FrameCapture.h"
#ifdef AERO_EMBED_TEST_ENGINE
#include "ResolutionEngine.h"
static constexpr bool switcher=true;
static bool SwitcherInstalled(){return true;}
#else
#include "Startup.h"
#include "SwitcherHost.h"
#endif

static std::wstring SensorKey(DWORD source,DWORD gpu,const char* name) {
    DWORD hash=2166136261u;
    for(int i=0;i<260 && name[i];++i)hash=(hash^(unsigned char)name[i])*16777619u;
    wchar_t text[80];swprintf(text,80,L"%08lX_%08lX_%08lX",(unsigned long)source,(unsigned long)gpu,(unsigned long)hash);
    return text;
}
static std::map<std::wstring,bool> sensorSelection;
static bool SensorSelected(const std::wstring& key,bool fallback){
    auto found=sensorSelection.find(key);
    if(found!=sensorSelection.end())return found->second;
    const bool selected=GetPrivateProfileIntW(L"Sensors",key.c_str(),fallback,iniPath)!=0;
    sensorSelection.emplace(key,selected);
    return selected;
}
static int graphStyle=0,graphScope=0;
static bool IsTimingSource(DWORD source){
    return source>=latency::first&&source<latency::first+latency::Count;
}
static bool HasMonitorGraph(const Sensor& sensor){
    return drawGraphs&&(!compactStyle||graphScope==1||sensor.source==0x50||
        sensor.source==0x51||IsTimingSource(sensor.source));
}
static std::vector<Sensor> latencyMenu;
static int requestedHeight=420;
static bool needSharedSensors=true;
static void ConfigureTiming(){
    unsigned selected=0;latencyMenu.clear();
    for(int i=0;i<latency::Count;i++){
        Sensor s{};s.source=latency::first+i;s.gpu=0xffffffff;
        s.name=latency::labels[i];s.units=i==latency::Outstanding?L"frames":L"ms";
        s.key=L"Timing_"+std::to_wstring(i);
        s.selected=SensorSelected(s.key,false);
        if(s.selected)selected|=latency::bit(i);
        latencyMenu.push_back(std::move(s));
    }
    latency::configure(selected);
    latency::wantFrames=(selected&~latency::raw)!=0;
    for(int i=80;i<=86;i++)if(SensorSelected(L"IndependentFrame_"+std::to_wstring(i),i==80||i==81||i==85))latency::wantFrames=true;
    for(auto it=history.begin();it!=history.end();)
        if(it->first.find(L"Timing_")==0||!SensorSelected(it->first,false))it=history.erase(it);else ++it;
}
static void RestorePosition();
static void PublishSensors(std::vector<Sensor>& next){
    const wchar_t* names[]={L"FPS",L"Display Frametime",L"Min FPS",L"Avg FPS",L"Max FPS",L"1% Low",L"0.1% Low"};

    for(DWORD id=0x50;id<=0x56;++id){
        bool found=false;for(const auto& sensor:next)if(sensor.source==id){found=true;break;}
        if(found)continue;
        Sensor sensor; sensor.source=id;sensor.gpu=0xFFFFFFFF; sensor.flags=0;
        sensor.name=names[id-0x50];sensor.units=id==0x51?L"ms":L"FPS";
        sensor.key=L"IndependentFrame_"+std::to_wstring(id);
        sensor.selected=SensorSelected(sensor.key,id==0x50||id==0x51||id==0x55);
        sensor.value=NAN;
        if(sensor.selected){
            sensor.value=(float)FrameValue(id);
        }
        sensor.valid=isfinite(sensor.value);next.push_back(std::move(sensor));
    }
    if(latency::mask&&panelVisible){
        auto now=GetTickCount64();
        for(auto& row:latencyMenu)if(row.selected){
            row.value=captureEnabled?latency::value(row.source-latency::first,now):NAN;
            row.valid=isfinite(row.value);next.push_back(row);
        }
    }
    sensors.swap(next);
    if(panelVisible&&latency::mask){
        int rows=0,graphs=0;
        for(auto& row:sensors)if(row.selected){
            if(compactStyle&&HasMonitorGraph(row))++graphs;
            else if(IsTimingSource(row.source)||!compactStyle)++rows;
        }
        int height=compactStyle?(rows+6)*(fontSize+5)+graphs*(fontSize+5+std::max(44,fontSize*2)):120+27*rows;
        int target=std::min(GetSystemMetrics(SM_CYSCREEN),std::max(requestedHeight,height));
        if(target!=panelHeight){panelHeight=target;if(panel)RestorePosition();}
    }
    next.clear();
    for(const Sensor& sensor:sensors)if(sensor.selected){
        if(!panelVisible||!HasMonitorGraph(sensor))continue;
        auto& values=history[sensor.key];
        if(values.empty())values.reserve(60);
        if(values.size()==60)values.erase(values.begin());
        values.push_back(sensor.valid?sensor.value:NAN);
    }
    ++updateCount;
}
static void TryStartAfterburner(){
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return;
    PROCESSENTRY32W process={sizeof(process)};
    bool running=false;
    if(Process32FirstW(snapshot,&process))do{
        if(!_wcsicmp(process.szExeFile,L"MSIAfterburner.exe")){running=true;break;}
    }while(Process32NextW(snapshot,&process));
    CloseHandle(snapshot);
    if(running)return;
    wchar_t root[MAX_PATH];
    DWORD length=GetEnvironmentVariableW(L"ProgramFiles(x86)",root,MAX_PATH);
    if(!length)length=GetEnvironmentVariableW(L"ProgramFiles",root,MAX_PATH);
    if(!length||length>=MAX_PATH)return;
    const std::wstring directory=std::wstring(root)+L"\\MSI Afterburner";
    const std::wstring executable=directory+L"\\MSIAfterburner.exe";
    if(GetFileAttributesW(executable.c_str())==INVALID_FILE_ATTRIBUTES)return;
    const INT_PTR result=(INT_PTR)ShellExecuteW(panel,L"open",executable.c_str(),NULL,directory.c_str(),SW_SHOWMINNOACTIVE);
    Log(result>32?L"Requested MSI Afterburner startup.":L"MSI Afterburner startup unavailable.");
}

static unsigned ReadAfterburner(float (&values)[13],const DWORD (&sources)[13],int& gpuGroup){
    HANDLE map=OpenFileMappingW(FILE_MAP_READ,FALSE,L"MAHMSharedMemory");
    if(!map)return 0;
    const auto* view=(const BYTE*)MapViewOfFile(map,FILE_MAP_READ,0,0,0);
    if(!view){CloseHandle(map);return 0;}
    MEMORY_BASIC_INFORMATION region={};
    unsigned found=0;
    auto word=[](const BYTE* bytes){DWORD value;memcpy(&value,bytes,sizeof(value));return value;};
    if(VirtualQuery(view,&region,sizeof(region))&&region.RegionSize>=32&&
       word(view)==0x4D41484D&&word(view+4)==0x20000){
        const DWORD header=word(view+8),count=word(view+12),stride=word(view+16),stamp=word(view+20);
        const auto now=(ULONGLONG)time(NULL);
        if(header>=32&&count<=4096&&stride>=1324&&header+(ULONGLONG)count*stride<=region.RegionSize&&
           stamp&&stamp<=now+2&&now<=stamp+10ULL){
            for(DWORD i=0;i<count;++i){
                const BYTE* row=view+header+(size_t)i*stride;
                DWORD source=word(row+1320),index=word(row+1316);
                float value;memcpy(&value,row+1300,sizeof(value));
                if(!isfinite(value)||fabs(value)>FLT_MAX/2)continue;
                for(unsigned j=0;j<13;++j){
                    if(source!=sources[j])continue;
                    if(j<8){
                        if(index>=64)break;
                        // Preserve GPU2 preference without mixing devices.
                        if(gpuGroup<0||(index==1&&gpuGroup!=1)){
                            gpuGroup=(int)index;
                            found&=~255u;
                            std::fill_n(values,8,NAN);
                        }
                        if(index!=(DWORD)gpuGroup)break;
                    }else if(j<12&&index!=0xffffffffu)break;
                    values[j]=value;found|=1u<<j;break;
                }
            }
        }
    }
    UnmapViewOfFile(view);CloseHandle(map);
    return found;
}

static bool sharedVoltage=false;
static bool ReadSensors() {
    struct Field {DWORD source,gpu;const char* legacyName;const wchar_t* label;const wchar_t* unit;bool defaultSelected;};
    static const Field fields[]={
        {0x00,1,"GPU2 temperature",L"GPU Temp",L"°C",true},
        {0x30,1,"GPU2 usage",L"GPU Load",L"%",true},
        {0x33,1,"GPU2 VID usage",L"GPU Video Load",L"%",false},
        {0x31,1,"GPU2 memory usage",L"VRAM Used",L"MB",true},
        {0x20,1,"GPU2 core clock",L"GPU Clock",L"MHz",true},
        {0x22,1,"GPU2 memory clock",L"VRAM Clock",L"MHz",true},
        {0x61,1,"GPU2 power",L"GPU Power",L"W",true},
        {0x40,1,"GPU2 voltage",L"GPU Voltage",L"V",true},
        {0x80,0xFFFFFFFF,"CPU temperature",L"CPU Temp",L"°C",true},
        {0x90,0xFFFFFFFF,"CPU usage",L"CPU Load",L"%",true},
        {0xA0,0xFFFFFFFF,"CPU clock",L"CPU Avg Clock",L"MHz",true},
        {0x100,0xFFFFFFFF,"CPU power",L"CPU Package Power",L"W",true},
        {0x91,0,"RAM usage",L"RAM Used",L"MB",true},
        {0xA001,0xFFFFFFFF,nullptr,L"CPU Voltage",L"V",false},
    };
    static_assert(sizeof(fields)/sizeof(fields[0])==hardwareFieldCount);
    static std::vector<Sensor> next;
    static float lastAfterburner[13];
    static ULONGLONG lastCompleteAfterburner=0;
    float afterburner[13];
    std::fill_n(afterburner,13,NAN);
    DWORD sources[13];
    for(size_t i=0;i<13;++i)sources[i]=fields[i].source;
    const auto now=GetTickCount64();
    int gpuGroup=-1;
    unsigned available=(panelVisible&&needSharedSensors)||sourceScan?ReadAfterburner(afterburner,sources,gpuGroup):0;
    needSharedSensors=false;voltageSelected=false;
    static int previousGroup=-1;
    static unsigned cachedMask=0;
    if(gpuGroup>=0&&gpuGroup!=previousGroup){cachedMask&=~255u;previousGroup=gpuGroup;}
    if((cachedMask&~available)&&now-lastCompleteAfterburner<=3000){
        for(unsigned i=0;i<13;++i)if((cachedMask&~available)&(1u<<i))afterburner[i]=lastAfterburner[i];
        available|=cachedMask;
    }else{
        cachedMask=available;
        memcpy(lastAfterburner,afterburner,sizeof(afterburner));
        lastCompleteAfterburner=now;
    }
    if(!choices[0].empty())available&=~255u;
    if(!choices[2].empty())available&=~(1u<<7);
    sharedVoltage=(available&(1u<<7))!=0;
    unsigned missing=0;
    const bool fresh=voltageReceived&&GetTickCount64()-voltageReceived<=4500;
    for(size_t i=0;i<hardwareFieldCount;++i){
        const auto& field=fields[i];
        if(i==hardwareFieldCount-1&&!cpuVoltageEnabled)continue;
        Sensor s{};
        s.source=field.source;s.gpu=field.gpu;s.name=field.label;s.units=field.unit;
        s.key=field.legacyName?SensorKey(field.source,field.gpu,field.legacyName):L"CpuVcore";
        s.selected=SensorSelected(s.key,field.defaultSelected||!field.legacyName);
        if(i<13&&s.selected)needSharedSensors=true;
        if(i==13)voltageSelected=s.selected;
        const bool useShared=(available&(1u<<i))!=0;
        if(i==12&&s.selected&&!useShared){
            MEMORYSTATUSEX memory={sizeof(memory)};
            if(GlobalMemoryStatusEx(&memory)&&memory.ullTotalPhys>=memory.ullAvailPhys){
                s.value=(float)((memory.ullTotalPhys-memory.ullAvailPhys)/1048576.0);
                s.valid=true;next.push_back(std::move(s));continue;
            }
        }
        if(i<13&&s.selected&&!useShared)missing|=1u<<i;
        if(i==13&&!cpuRail.empty())s.name+=L" · "+cpuRail;
        if(i==7&&!useShared&&!gpuRail.empty())s.name+=L" · "+gpuRail;
        if(useShared&&i==10)s.name=L"CPU Reported Clock";
        s.value=useShared?afterburner[i]:hardwareValues[i];s.valid=(useShared||fresh)&&isfinite(s.value);
        next.push_back(std::move(s));
    }
    const unsigned missingGpu=missing&255u;
    const bool pauseGpu=gpuProbe.pause(available&&!sourceScan?missingGpu:0,now);
    pendingHardware=pauseGpu?(missing&~255u):missing;
    afterburnerReady=!pendingHardware;
    static bool wasPaused=false;
    static unsigned previous=~0u,previousMissing=~0u;
    if(previous!=available||previousMissing!=missing||wasPaused!=pauseGpu){
        wasPaused=pauseGpu;
        previous=available;previousMissing=missing;
        hardwareCaption=L"Source: ";
        hardwareCaption+=!available&&!pendingHardware?L"Windows":pauseGpu&&pendingHardware?L"MSI Afterburner + LHM · GPU 重试":pauseGpu?L"MSI Afterburner · 缺项重试":!available?L"LibreHardwareMonitor":missing?L"MSI Afterburner + LHM":L"MSI Afterburner";
        std::wstring msg=L"Hardware source: "+hardwareCaption+L" | LHM requested:";
        for(unsigned i=0;i<13;++i)if(missing&(1u<<i))msg+=L" "+std::wstring(fields[i].label);
        Log(msg.c_str());
        if(picker&&GetDlgItem(picker,15))SetDlgItemTextW(picker,15,hardwareCaption.c_str());
    }
    statusText=afterburnerReady||fresh||!panelVisible?L"":L"LHM · 等待读数";
    PublishSensors(next);return fresh;
}
static void SourceMenu(HWND h){
    HMENU root=CreatePopupMenu();
    const wchar_t* labels[]={L"GPU",L"CPU Voltage",L"GPU Voltage"};
    auto options=std::vector<SourceList>(sourcesUI,sourcesUI+3);
    for(int i=0;i<3;i++){
        auto sub=CreatePopupMenu();
        UINT base=1000+i*200;
        AppendMenuW(sub,MF_STRING|(choices[i].empty()?MF_CHECKED:0),base,L"自动");
        bool matched=choices[i].empty();
        for(size_t j=0;j<options[i].size();j++){
            auto& opt=options[i][j];
            bool current=opt.first==choices[i];matched|=current;
            AppendMenuW(sub,MF_STRING|(current?MF_CHECKED:0),base+j+1,opt.second.c_str());
        }
        if(!matched)AppendMenuW(sub,MF_GRAYED,0,(L"未找到已选项 "+choices[i]).c_str());
        if(i==1)AppendMenuW(sub,MF_STRING|(!cpuVoltageEnabled?MF_CHECKED:0),1900,L"关闭 CPU 电压");
        AppendMenuW(root,MF_POPUP,(UINT_PTR)sub,labels[i]);
    }
    AppendMenuW(root,MF_GRAYED,0,(L"CPU： "+(cpuVoltageEnabled?(cpuRail.empty()?L"N/A":cpuRail):L"已关闭")).c_str());
    AppendMenuW(root,MF_GRAYED,0,(L"GPU： "+(sharedVoltage?std::wstring(L"MSI Afterburner"):gpuRail.empty()?std::wstring(L"N/A"):gpuRail)).c_str());
    AppendMenuW(root,MF_GRAYED,0,L"自动保存 · VID 为请求电压");
    RECT r{};GetWindowRect(GetDlgItem(h,54),&r);
    int id=TrackPopupMenu(root,TPM_RETURNCMD|TPM_NONOTIFY,r.left,r.bottom,0,h,NULL);
    DestroyMenu(root);
    if(!id)return;
    auto save=[&](int i,std::wstring value){
        if(!WritePrivateProfileStringW(L"Sources",sourceKeys[i].c_str(),value.c_str(),iniPath)){
            MessageBoxW(h,L"保存来源失败",L"AeroPanel",MB_ICONWARNING);return false;}
        choices[i]=value;return true;
    };
    if(id!=1900){
        int i=(id-1000)/200,j=(id-1000)%200;
        if(!save(i,j?options[i][j-1].first:L""))return;
        if(i==0)save(2,L"");
    }
    if(id==1900||(id>=1200&&id<1400)){
        cpuVoltageEnabled=id!=1900;
        if(cpuVoltageEnabled){
            WritePrivateProfileStringW(L"Sensors",L"CpuVcore",L"1",iniPath);
            sensorSelection[L"CpuVcore"]=true;
            for(size_t n=0;n<pickerSnapshot.size();++n)if(pickerSnapshot[n].source==0xA001)SendMessageW(sensorList,LB_SETSEL,TRUE,n);
        }
        WritePrivateProfileStringW(L"Capture",L"BoardVoltage",cpuVoltageEnabled?L"1":L"0",iniPath);
    }
    gpuProbe.reset();
    hardwareModeSent=-1;voltageReceived=0;sourceReady=false;
    ReadSensors();ReadApi();
}
static POINT overlayPosition{};
static POINT FitOverlay(POINT desired,RECT area,int width,int height){
    return {std::clamp(desired.x,area.left,std::max(area.left,area.right-width)),
            std::clamp(desired.y,area.top,std::max(area.top,area.bottom-height))};
}
static void RestorePosition() {
    if(!panelVisible)return;
    // Keep saved coordinates intact across temporary game resolutions.
    POINT desired={xPos,yPos};
    MONITORINFO info={sizeof(info)};
    overlayPosition=GetMonitorInfoW(MonitorFromPoint(desired,MONITOR_DEFAULTTONEAREST),&info)
        ?FitOverlay(desired,info.rcWork,panelWidth,panelHeight):POINT{0,0};
    if(IsIconic(panel))ShowWindow(panel,SW_SHOWNOACTIVATE);
    SetWindowPos(panel,HWND_TOPMOST,overlayPosition.x,overlayPosition.y,panelWidth,panelHeight,SWP_NOACTIVATE|SWP_SHOWWINDOW);
}

static void LoadSettings() {
    for(int i=0;i<3;i++){wchar_t id[512]={};GetPrivateProfileStringW(L"Sources",sourceKeys[i].c_str(),L"",id,512,iniPath);choices[i]=id;}
    gpuProbe.reset();
    sensorSelection.clear();needSharedSensors=true;ConfigureTiming();
    xPos=Setting(L"X",0);yPos=Setting(L"Y",0);panelWidth=Clamp(Setting(L"Width",700),320,3000);
    panelHeight=Clamp(Setting(L"Height",420),160,2000);interval=Clamp(Setting(L"RefreshMs",1000),250,5000);
    requestedHeight=panelHeight;
    drawGraphs=Setting(L"Graphs",1)!=0;
    graphStyle=Setting(L"GraphStyle",0);
    graphScope=Setting(L"GraphScope",0);
    transparentBackground=Setting(L"Transparent",1)!=0;
    compactStyle=Setting(L"CompactStyle",1)!=0;
    clickThrough=Setting(L"ClickThrough",1)!=0;
    fontSize=Clamp(Setting(L"FontSize",26),12,36);
    captureEnabled=GetPrivateProfileIntW(L"Capture",L"Enabled",1,iniPath)!=0;
    apiAdmin=GetPrivateProfileIntW(L"Capture",L"APIAdmin",1,iniPath)!=0;
    cpuVoltageEnabled=GetPrivateProfileIntW(L"Capture",L"BoardVoltage",GetPrivateProfileIntW(L"Capture",L"AMDVoltage",0,iniPath),iniPath)!=0;
    configuredTarget=GetPrivateProfileIntW(L"Capture",L"TargetPID",0,iniPath);
}
static void ApplyAppearance() {
    LONG_PTR style=GetWindowLongPtrW(panel,GWL_EXSTYLE);
    style=transparentBackground?style|WS_EX_LAYERED:style&~WS_EX_LAYERED;
    style=transparentBackground&&clickThrough?style|WS_EX_TRANSPARENT:style&~WS_EX_TRANSPARENT;
    SetWindowLongPtrW(panel,GWL_EXSTYLE,style);
    if(osdFont)DeleteObject(osdFont);
    osdFont=CreateFontW(-fontSize,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,FIXED_PITCH,L"Consolas");
    if(graphValueFont)DeleteObject(graphValueFont);
    graphValueFont=CreateFontW(-(fontSize+(fontSize+2)/4),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,FIXED_PITCH,L"Consolas");
}
static void ReleaseLayer() {
    if(layerDC&&previousBitmap)SelectObject(layerDC,previousBitmap);
    if(layerBitmap)DeleteObject(layerBitmap);if(layerDC)DeleteDC(layerDC);
    layerDC=NULL;layerBitmap=NULL;previousBitmap=NULL;layerWidth=layerHeight=0;
}
static void OutlinedText(HDC dc,int x,int y,const std::wstring& text,COLORREF color) {
    SetTextColor(dc,RGB(0,0,0));
    for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)if(dx||dy)TextOutW(dc,x+dx,y+dy,text.c_str(),(int)text.size());
    SetTextColor(dc,color);TextOutW(dc,x,y,text.c_str(),(int)text.size());
}
static std::wstring ValueText(const Sensor& s) {
    if(!s.valid&&s.source==0xA001)return L"N/A";
    if(!s.valid)return L"N/A"+(s.units.empty()?std::wstring():L" "+s.units);
    wchar_t value[90];int precision=0;
    if(s.source>=latency::first&&s.source<latency::first+latency::Count&&s.units==L"ms")precision=2;
    else if(s.units==L"V")precision=3;
    else if(s.units==L"W"||s.units==L"ms"||s.units==L"FPS")precision=1;
    swprintf(value,90,L"%.*f",precision,s.value);
    std::wstring prefix;
    if(s.units==L"V"&&(s.name.find(L"VID")!=std::wstring::npos||s.name.find(L"Vid")!=std::wstring::npos))prefix=L"VID ";
    return prefix+std::wstring(value)+(s.units.empty()?L"":L" "+s.units);
}
static bool ShouldSuggestFrameIssue(){
    if(!latency::wantFrames||!captureEnabled||isfinite(FrameValue(0x50)))return false;
    return !fpsProcess||(captureStarted&&GetTickCount64()-captureStarted>=8000);
}
static std::wstring FrameSettingsStatus(){
    return fpsStatus+(ShouldSuggestFrameIssue()?L"\n持续 N/A 可从托盘反馈。":L"");
}
static void DrawCurve(HDC dc,const Sensor& sensor,int x,int y,int width,int height,COLORREF color,int styleOverride=-1) {
    auto it=history.find(sensor.key);size_t valid=0;
    double low=HUGE_VAL,high=-HUGE_VAL;
    if(it!=history.end())for(float v:it->second)if(isfinite(v)){low=std::min(low,(double)v);high=std::max(high,(double)v);++valid;}
    const bool suggestIssue=sensor.source==0x50&&!sensor.valid&&ShouldSuggestFrameIssue();
    if(!valid||suggestIssue){
        HFONT f=(HFONT)SelectObject(dc,fontHandle);
        OutlinedText(dc,x+5,y+5,suggestIssue?L"N/A · 托盘反馈":L"N/A",RGB(165,165,165));
        SelectObject(dc,f);
        return;
    }
    if(high==low){double pad=std::max(1.0,fabs(low)*0.05);low-=pad;high+=pad;}
    else {double pad=(high-low)*0.08;low-=pad;high+=pad;}
    int mode=styleOverride>=0?styleOverride:graphStyle;
    HPEN pen=CreatePen(PS_SOLID,2,color);HGDIOBJ oldPen=SelectObject(dc,pen);
    POINT points[120];
    int used=0,index=0,count=(int)it->second.size();
    const double yScale=(height-5)/(high-low);
    auto flush=[&](){
        if(used>1)Polyline(dc,points,used);
        if(used)SetPixelV(dc,points[used-1].x,points[used-1].y,color);
        used=0;
    };
    for(float v:it->second){
        const int px=x+2+(60-count+index++)*(width-5)/59;
        if(!isfinite(v)){flush();continue;}
        const int py=y+height-3-(int)((v-low)*yScale);
        if(mode==1){
            const POINT bar[]={{px,y+height-3},{px,py}};
            Polyline(dc,bar,2);
            SetPixelV(dc,px,py,color);
            continue;
        }
        if(mode==2&&used){points[used]={px,points[used-1].y};++used;}
        points[used++]={px,py};
    }
    flush();
    SelectObject(dc,oldPen);DeleteObject(pen);
}
static void PaintCompact(HDC dc,RECT rect) {
    HFONT old=(HFONT)SelectObject(dc,osdFont);SetBkMode(dc,TRANSPARENT);
    std::map<int,std::vector<const Sensor*>> groups;
    int extra=11000,plots=0;
    for(const Sensor& s:sensors)if(s.selected){
        if(HasMonitorGraph(s)){++plots;continue;}
        int group=extra++;
        DWORD gpu=s.gpu==0xFFFFFFFF?0:s.gpu;
        if(gpu<64){
            if(s.source==0||s.source==0x30||s.source==0x33||s.source==0x20||s.source==0x61||s.source==0x40)group=(int)gpu*2;
            else if(s.source==0x31||s.source==0x22)group=(int)gpu*2+1;
        }
        if(s.source==0x80||s.source==0x90||s.source==0xA0||s.source==0x100||s.source==0xA001)group=10000;
        if(s.source==0x91||s.source==0x92)group=10001;
        if(IsFrameSource(s.source))group=10002;
        groups[group].push_back(&s);
    }
    int row=0,y=0,line=fontSize+5;
    scrollRow=Clamp(scrollRow,0,std::max(0,(int)groups.size()+plots-1));
    if(latency::mask&&!groups.empty()){
        int available=rect.bottom-plots*std::max(44,fontSize*5/4+10);
        int lines=(int)groups.size()+plots+!statusText.empty();
        line=Clamp(available/lines,fontSize,fontSize+5);
    }
    for(const auto& group:groups){if(row++<scrollRow)continue;if(y+line>rect.bottom)break;
        std::wstring label;COLORREF color=RGB(0,180,245);
        if(group.first<128){wchar_t number[20];swprintf(number,20,L"%d",group.first/2+1);
            label=(group.first%2?L"MEM":L"GPU")+std::wstring(number);color=RGB(0,180,90);}
        else if(group.first==10000)label=L"CPU";
        else if(group.first==10001)label=L"RAM";
        else if(group.first==10002){label=FrameApiLabel();color=RGB(195,125,150);}
        else label=group.second.front()->name;
        OutlinedText(dc,0,y,label,color);SIZE size;
        GetTextExtentPoint32W(dc,label.c_str(),(int)label.size(),&size);
        int startX=std::max(78,(int)size.cx+17),x=startX;
        for(const Sensor* sensor:group.second){std::wstring text=ValueText(*sensor);
            if(sensor->source>=0x52&&sensor->source<=0x56){
                const wchar_t* names[]={L"min ",L"avg ",L"max ",L"1% ",L"0.1% "};text=names[sensor->source-0x52]+text;
            }else if(group.first==10000&&sensor->name.size()>3&&sensor->name[3]>=L'0'&&sensor->name[3]<=L'9'){
                size_t end=3;while(end<sensor->name.size()&&sensor->name[end]>=L'0'&&sensor->name[end]<=L'9')++end;
                text=L"C"+sensor->name.substr(3,end-3)+L" "+text;
            }
            GetTextExtentPoint32W(dc,text.c_str(),(int)text.size(),&size);
            if(x>startX && x+size.cx>rect.right-5){x=startX;y+=line;}
            if(y+line>rect.bottom)break;
            OutlinedText(dc,x,y,text,sensor->valid?RGB(255,145,0):RGB(165,165,165));x+=size.cx+14;
        }y+=line;
    }
    if(!statusText.empty()){OutlinedText(dc,0,y,statusText,RGB(255,145,0));y+=line;}
    if(groups.empty()&&statusText.empty()&&!drawGraphs)OutlinedText(dc,0,y,L"右键选传感器",RGB(255,145,0));
    if(drawGraphs)for(const Sensor& s:sensors)if(s.selected&&HasMonitorGraph(s)){
        if(row++<scrollRow)continue;
        if(y+line+std::max(44,fontSize+(fontSize+2)/4+8)>rect.bottom)break;
        std::wstring graphTitle=s.source==0x50?L"FPS":s.source==0x51?L"Display Frametime":s.name;
        if(s.source==0x50){auto api=FrameApiLabel();if(api!=L"FPS")graphTitle+=L" · "+api;}
        OutlinedText(dc,0,y,graphTitle,RGB(195,125,150));
        y+=line;
        std::wstring graphValue=ValueText(s);SIZE valueSize={};
        HGDIOBJ previousFont=graphValueFont?SelectObject(dc,graphValueFont):NULL;
        GetTextExtentPoint32W(dc,graphValue.c_str(),(int)graphValue.size(),&valueSize);
        int curveWidth=std::min(330,std::max(0,(int)rect.right-(int)valueSize.cx-14));
        if(curveWidth>=12)DrawCurve(dc,s,0,y,curveWidth,36,RGB(195,125,150));
        OutlinedText(dc,curveWidth+10,y+std::max(0,(36-(int)valueSize.cy)/2),graphValue,
            s.valid?RGB(255,145,0):RGB(165,165,165));
        if(previousFont)SelectObject(dc,previousFont);
        y+=std::max(44,(int)valueSize.cy+8);}
    SelectObject(dc,old);
}
static void PaintPanel(HDC dc,RECT rect) {
    HBRUSH bg=CreateSolidBrush(transparentBackground?TRANSPARENT_KEY:RGB(18,20,24));FillRect(dc,&rect,bg);DeleteObject(bg);
    if(compactStyle){PaintCompact(dc,rect);return;}
    HFONT old=(HFONT)SelectObject(dc,fontHandle);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(210,225,230));
    TextOutW(dc,10,8,L"硬件监控",4);
    std::wstring caption=fpsStatus;if(fpsProcess && !fpsTargetName.empty())caption+=L" · "+fpsTargetName;
    TextOutW(dc,10,32,caption.c_str(),(int)caption.size());
    if(!statusText.empty()){SetTextColor(dc,RGB(255,190,100));TextOutW(dc,10,58,statusText.c_str(),(int)statusText.size());}
    int row=0,shown=0,y=statusText.empty()?58:85;
    for(const Sensor& s:sensors)if(s.selected){
        if(row++<scrollRow)continue;
        if(y+26>rect.bottom-18)break;
        SetTextColor(dc,s.valid?RGB(130,235,190):RGB(160,160,160));
        RECT nameRect={10,y,panelWidth-245,y+25};DrawTextW(dc,s.name.c_str(),(int)s.name.size(),&nameRect,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        wchar_t number[100];if(s.source==0xA001)wcscpy(number,ValueText(s).c_str());else if(s.valid)swprintf(number,100,L"%.2f %ls",s.value,s.units.c_str());else wcscpy(number,L"N/A");
        TextOutW(dc,panelWidth-235,y,number,(int)wcslen(number));
        if(HasMonitorGraph(s))DrawCurve(dc,s,panelWidth-100,y,90,23,RGB(80,180,240));y+=27;++shown;
    }
    if(!shown&&statusText.empty()){const wchar_t* msg=L"右键选传感器";TextOutW(dc,10,70,msg,(int)wcslen(msg));}
    SetTextColor(dc,RGB(140,150,160));const wchar_t* hint=L"右键设置 · 滚轮浏览";TextOutW(dc,10,rect.bottom-19,hint,(int)wcslen(hint));
    SelectObject(dc,old);
}
static void RefreshPanel() {
    if(!panelVisible)return;
    if(!transparentBackground){ReleaseLayer();InvalidateRect(panel,NULL,FALSE);return;}
    if(!layerDC||layerWidth!=panelWidth||layerHeight!=panelHeight){
        ReleaseLayer();HDC screen=GetDC(NULL);layerDC=CreateCompatibleDC(screen);
        BITMAPINFO bitmap={};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth=panelWidth;bitmap.bmiHeader.biHeight=-panelHeight;
        bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
        void* pixels=NULL;layerBitmap=CreateDIBSection(screen,&bitmap,DIB_RGB_COLORS,&pixels,NULL,0);ReleaseDC(NULL,screen);
        if(!layerDC||!layerBitmap){ReleaseLayer();Log(L"Transparent surface allocation failed.");return;}
        previousBitmap=(HBITMAP)SelectObject(layerDC,layerBitmap);layerWidth=panelWidth;layerHeight=panelHeight;
    }
    RECT rect={0,0,panelWidth,panelHeight};PaintPanel(layerDC,rect);
    POINT position=overlayPosition,source={0,0};SIZE size={panelWidth,panelHeight};
    if(!UpdateLayeredWindow(panel,NULL,&position,&size,layerDC,&source,TRANSPARENT_KEY,NULL,ULW_COLORKEY))Log(L"UpdateLayeredWindow failed.");
}
static void SaveRenderDiagnostics(){
    if(!layerDC||!layerBitmap)return;
    RefreshPanel();
    BITMAPINFO info={};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=layerWidth;
    info.bmiHeader.biHeight=-layerHeight;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    std::vector<BYTE> bits((size_t)layerWidth*layerHeight*4);
    SelectObject(layerDC,previousBitmap);
    int copied=GetDIBits(layerDC,layerBitmap,0,layerHeight,bits.data(),&info,DIB_RGB_COLORS);
    SelectObject(layerDC,layerBitmap);
    if(copied){BITMAPFILEHEADER header={};header.bfType=0x4D42;header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);header.bfSize=header.bfOffBits+(DWORD)bits.size();
        std::wstring path=std::wstring(folder)+L"\\render-check.bmp";FILE* file=_wfopen(path.c_str(),L"wb");
        if(file){fwrite(&header,sizeof(header),1,file);fwrite(&info.bmiHeader,sizeof(info.bmiHeader),1,file);fwrite(bits.data(),bits.size(),1,file);fclose(file);}}
    for(const Sensor& sensor:sensors)if(sensor.selected){size_t valid=0;for(float v:history[sensor.key])if(isfinite(v))++valid;
        std::wstring report=L"GRAPH CHECK: "+sensor.name+L" samples="+std::to_wstring(history[sensor.key].size())+L" valid="+std::to_wstring(valid)+L" latest="+ValueText(sensor);Log(report.c_str());}
    Log(fpsStatus.c_str());
}
static bool VerifyCurveRendering(){
    HDC dc=CreateCompatibleDC(NULL);BITMAPINFO info={};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=180;info.bmiHeader.biHeight=-50;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    void* pixels=NULL;HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,NULL,0);
    if(!dc||!bitmap){if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);return false;}
    HGDIOBJ old=SelectObject(dc,bitmap);Sensor sensor={};sensor.key=L"__curve_validation__";
    bool ok=true;COLORREF color=RGB(210,110,155);
    for(int style=0;style<3;++style)for(int pattern=0;pattern<3;++pattern){
        auto& data=history[sensor.key];data.clear();
        for(int i=0;i<60;++i)data.push_back(pattern==0?60.f:pattern==2&&i>=20&&i<30?NAN:(float)(40+i%17));
        PatBlt(dc,0,0,180,50,BLACKNESS);DrawCurve(dc,sensor,0,0,180,50,color,style);
        unsigned count=0;int minY=50,maxY=-1;
        for(int y=0;y<50;++y)for(int x=0;x<180;++x)if(GetPixel(dc,x,y)==color){++count;minY=std::min(minY,y);maxY=std::max(maxY,y);}
        bool pass=count>30&&minY>0&&maxY<49;
        if(pattern==0&&style!=1)pass=pass&&maxY-minY<=2&&minY>15&&maxY<35;
        ok=ok&&pass;
        std::wstring report=L"CURVE RENDER "+std::wstring(pass?L"PASS":L"FAIL")+L": style="+std::to_wstring(style)+L" pattern="+std::to_wstring(pattern)+L" coloredPixels="+std::to_wstring(count);Log(report.c_str());
    }
    history.erase(sensor.key);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);return ok;
}
#include "Theme.h"
#include "GameTuning.h"
static HICON CreateTrayIcon() {
    HICON artwork=(HICON)LoadImageW(appInstance,MAKEINTRESOURCEW(101),IMAGE_ICON,32,32,0);
    if(artwork)return artwork;
    HDC screen=GetDC(NULL),dc=CreateCompatibleDC(screen);BITMAPINFO info={};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=32;info.bmiHeader.biHeight=-32;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* pixels=NULL;
    HBITMAP image=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,NULL,0);ReleaseDC(NULL,screen);
    if(!dc||!image){if(dc)DeleteDC(dc);if(image)DeleteObject(image);return NULL;}
    HGDIOBJ old=SelectObject(dc,image);RECT r={0,0,32,32};HBRUSH bg=CreateSolidBrush(RGB(18,30,44));FillRect(dc,&r,bg);DeleteObject(bg);
    HBRUSH bars=CreateSolidBrush(RGB(0,190,245));RECT a={5,18,10,27},b={13,11,18,27},c={21,5,26,27};
    FillRect(dc,&a,bars);FillRect(dc,&b,bars);FillRect(dc,&c,bars);DeleteObject(bars);
    GdiFlush();for(int i=0;i<32*32;++i)((DWORD*)pixels)[i]|=0xFF000000;
    SelectObject(dc,old);DeleteDC(dc);BYTE maskBits[128]={};HBITMAP mask=CreateBitmap(32,32,1,1,maskBits);
    ICONINFO icon={};icon.fIcon=TRUE;icon.hbmColor=image;icon.hbmMask=mask;HICON result=CreateIconIndirect(&icon);
    DeleteObject(image);DeleteObject(mask);return result;
}
static constexpr UINT_PTR trayPreferenceTimer=3;
static unsigned trayPreferenceAttempts=0;
static bool EnsureTrayPreference(){
    wchar_t executable[MAX_PATH];
    const DWORD length=GetModuleFileNameW(NULL,executable,MAX_PATH);
    if(!length||length>=MAX_PATH)return false;
    HKEY root=NULL;
    if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Control Panel\\NotifyIconSettings",0,KEY_ENUMERATE_SUB_KEYS,&root)!=ERROR_SUCCESS)
        return false;
    bool found=false,ok=true;
    for(DWORD index=0;;++index){
        wchar_t name[256];DWORD count=256;
        const LSTATUS result=RegEnumKeyExW(root,index,name,&count,NULL,NULL,NULL,NULL);
        if(result==ERROR_NO_MORE_ITEMS)break;
        if(result!=ERROR_SUCCESS)continue;
        HKEY entry=NULL;
        if(RegOpenKeyExW(root,name,0,KEY_QUERY_VALUE|KEY_SET_VALUE,&entry)!=ERROR_SUCCESS)continue;
        wchar_t path[MAX_PATH]={};DWORD size=sizeof(path);
        if(RegGetValueW(entry,NULL,L"ExecutablePath",RRF_RT_REG_SZ,NULL,path,&size)==ERROR_SUCCESS&&
           !_wcsicmp(path,executable)){
            found=true;
            DWORD promoted=0;size=sizeof(promoted);
            if(RegGetValueW(entry,NULL,L"IsPromoted",RRF_RT_REG_DWORD,NULL,&promoted,&size)!=ERROR_SUCCESS||promoted!=1){
                promoted=1;
                if(RegSetValueExW(entry,L"IsPromoted",0,REG_DWORD,(const BYTE*)&promoted,sizeof(promoted))!=ERROR_SUCCESS)ok=false;
            }
        }
        RegCloseKey(entry);
    }
    RegCloseKey(root);
    return found&&ok;
}
static void AddTray() {
    if(!trayIcon)trayIcon=CreateTrayIcon();
    ZeroMemory(&trayData,sizeof(trayData));trayData.cbSize=sizeof(trayData);trayData.hWnd=panel;trayData.uID=1;
    trayData.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP|NIF_SHOWTIP;trayData.uCallbackMessage=TRAY_MESSAGE;trayData.hIcon=trayIcon;
    wcscpy(trayData.szTip,L"AeroPanel · 左键设置 / 右键菜单");
    trayAdded=Shell_NotifyIconW(NIM_ADD,&trayData)!=FALSE;
    if(trayAdded){trayData.uVersion=NOTIFYICON_VERSION_4;Shell_NotifyIconW(NIM_SETVERSION,&trayData);Log(L"Tray icon added.");
        trayPreferenceAttempts=0;SetTimer(panel,trayPreferenceTimer,1000,NULL);
    }
    else Log(L"Tray icon add failed; will retry.");
}
static void DeleteTray() {if(trayAdded)Shell_NotifyIconW(NIM_DELETE,&trayData);trayAdded=false;}
static void SetLocal(const wchar_t* key,int value){wchar_t text[40];swprintf(text,40,L"%d",value);WritePrivateProfileStringW(L"Window",key,text,iniPath);}
static HWND SettingControl(HWND h,const wchar_t* cls,const wchar_t* text,int id,int x,int y,int width,int height,DWORD style=0){
    HWND c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,x,y,width,height,h,(HMENU)(INT_PTR)id,appInstance,NULL);
    SendMessageW(c,WM_SETFONT,(WPARAM)fontHandle,TRUE);return c;
}
#ifdef AERO_EMBED_TEST_ENGINE
#include "ResolutionUI.h"
#endif

static constexpr int overlayHotkeyId=101;
static constexpr UINT overlayModifiers=MOD_ALT|MOD_CONTROL|MOD_SHIFT|MOD_WIN;
static UINT registeredKey=0,registeredModifiers=0;
static UINT editedKey=VK_F10,editedModifiers=MOD_CONTROL|MOD_ALT;
static bool hotkeyEdited=false;

static bool SetOverlayHotkey(UINT key,UINT modifiers){
    if(key&&(key>254||!modifiers||(modifiers&~overlayModifiers)))return false;
    if(key==registeredKey&&(!key||modifiers==registeredModifiers))return true;
    const UINT oldKey=registeredKey,oldModifiers=registeredModifiers;
    if(oldKey)UnregisterHotKey(panel,overlayHotkeyId);
    registeredKey=registeredModifiers=0;
    if(key&&!RegisterHotKey(panel,overlayHotkeyId,modifiers|MOD_NOREPEAT,key)){
        if(oldKey&&RegisterHotKey(panel,overlayHotkeyId,oldModifiers|MOD_NOREPEAT,oldKey)){
            registeredKey=oldKey;registeredModifiers=oldModifiers;
        }
        return false;
    }
    registeredKey=key;registeredModifiers=modifiers;
    return true;
}
static void RegisterOverlayHotkey(){
    const UINT key=GetPrivateProfileIntW(L"Hotkey",L"Key",VK_F10,iniPath);
    const UINT modifiers=GetPrivateProfileIntW(L"Hotkey",L"Modifiers",MOD_CONTROL|MOD_ALT,iniPath);
    Log(SetOverlayHotkey(key,modifiers)?L"Overlay hotkey configuration applied.":
        L"Overlay hotkey unavailable: invalid or already registered.");
}
static void ShowHotkeyEdit(HWND h){
    std::wstring name;
    if(!editedKey)name=L"未设置";
    else{
        if(editedModifiers&MOD_CONTROL)name+=L"Ctrl + ";
        if(editedModifiers&MOD_ALT)name+=L"Alt + ";
        if(editedModifiers&MOD_SHIFT)name+=L"Shift + ";
        if(editedModifiers&MOD_WIN)name+=L"Win + ";
        wchar_t keyName[64]={};
        const UINT scan=MapVirtualKeyW(editedKey,MAPVK_VK_TO_VSC_EX);
        const LONG keyData=(LONG)((scan&255)<<16)|((scan&0xff00)?(1L<<24):0);
        if(GetKeyNameTextW(keyData,keyName,64))name+=keyName;
        else name+=std::to_wstring(editedKey);
    }
    SetDlgItemTextW(h,49,name.c_str());
}
static bool CaptureOverlayHotkey(const MSG& msg){
    if(!picker||msg.hwnd!=GetDlgItem(picker,49)||
       (msg.message!=WM_KEYDOWN&&msg.message!=WM_SYSKEYDOWN))return false;
    const UINT key=(UINT)msg.wParam;
    if(key==VK_CONTROL||key==VK_SHIFT||key==VK_MENU||key==VK_LWIN||key==VK_RWIN)return true;
    UINT mods=0;
    if(GetKeyState(VK_CONTROL)<0)mods|=MOD_CONTROL;
    if(GetKeyState(VK_MENU)<0)mods|=MOD_ALT;
    if(GetKeyState(VK_SHIFT)<0)mods|=MOD_SHIFT;
    if(GetKeyState(VK_LWIN)<0||GetKeyState(VK_RWIN)<0)mods|=MOD_WIN;
    if(key==VK_ESCAPE&&!mods){SetFocus(GetDlgItem(picker,13));return true;}
    if(!mods||key>254)return true;
    editedKey=key;editedModifiers=mods;hotkeyEdited=true;
    ShowHotkeyEdit(picker);return true;
}
static bool SaveHotkeyEdit(HWND h){
    if(!hotkeyEdited)return true;
    const UINT oldKey=GetPrivateProfileIntW(L"Hotkey",L"Key",VK_F10,iniPath);
    const UINT oldMods=GetPrivateProfileIntW(L"Hotkey",L"Modifiers",MOD_CONTROL|MOD_ALT,iniPath);
    if(!SetOverlayHotkey(editedKey,editedModifiers)){
        MessageBoxW(h,L"这个快捷键无法注册，可能已被系统或其他程序占用。请选择其他组合。",L"浮窗快捷键",MB_ICONWARNING);
        return false;
    }
    auto write=[](UINT key,UINT mods){
        return WritePrivateProfileStringW(L"Hotkey",L"Key",std::to_wstring(key).c_str(),iniPath)&&
            WritePrivateProfileStringW(L"Hotkey",L"Modifiers",std::to_wstring(mods).c_str(),iniPath);
    };
    if(!write(editedKey,editedModifiers)){
        write(oldKey,oldMods);SetOverlayHotkey(oldKey,oldMods);
        MessageBoxW(h,L"无法保存快捷键，请检查 AeroPanel.ini 是否可写。",L"浮窗快捷键",MB_ICONERROR);
        return false;
    }
    hotkeyEdited=false;return true;
}
static HANDLE processWorker=nullptr;
static ULONGLONG nextWorkerCheck=0;
static void ProcessWorkerTick(){
 auto now=GetTickCount64();if(now<nextWorkerCheck)return;nextWorkerCheck=now+5000;
 if(processWorker){if(WaitForSingleObject(processWorker,0)==WAIT_TIMEOUT)return;CloseHandle(processWorker);processWorker=nullptr;}
 auto exe=std::wstring(folder)+L"\\Plugins\\AeroProcessManager.exe";
 if(GetFileAttributesW(exe.c_str())==INVALID_FILE_ATTRIBUTES)return;
 HWND existing=FindWindowW(L"AeroProcessPreview",nullptr);
 if(existing){
  DWORD pid=0;GetWindowThreadProcessId(existing,&pid);
  HANDLE h=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
  if(h){
   wchar_t actual[32768];DWORD length=32768;
   if(QueryFullProcessImageNameW(h,0,actual,&length)&&!_wcsicmp(actual,exe.c_str())&&
      PostMessageW(existing,WM_APP+42,GetCurrentProcessId(),0)){
    processWorker=h;Log(L"Process manager existing listener adopted.");return;
   }
   CloseHandle(h);
  }
  return;
 }
 auto config=std::wstring(folder)+L"\\Plugins\\ProcessRules.ini";
 unsigned n=GetPrivateProfileIntW(L"Rules",L"Count",0,config.c_str());bool enabled=false;
 for(unsigned i=0;i<n&&!enabled;i++){auto k=L"Rule"+std::to_wstring(i);enabled=GetPrivateProfileIntW(k.c_str(),L"Enabled",0,config.c_str())!=0;}
 if(!enabled)return;
 auto command=L"\""+exe+L"\" --background --parent="+std::to_wstring(GetCurrentProcessId());
 STARTUPINFOW si={sizeof(si)};si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;PROCESS_INFORMATION pi={};
 if(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,folder,&si,&pi)){processWorker=pi.hProcess;CloseHandle(pi.hThread);Log(L"Process manager background listener started.");}
 else Log(L"Process manager background listener failed to start.");
}
static const wchar_t* components[]={L"AeroResolutionSwitcher",L"AeroFrame",L"AeroSystemOptimize",L"AeroFrameLimiter",L"AeroProcessManager"};
static int SelectedPlugin(HWND h){
    int i=(int)SendDlgItemMessageW(h,60,CB_GETCURSEL,0,0);
    return i>=0&&i<5?i:0;
}
static bool HasPlugin(int i){
    auto path=std::wstring(folder)+L"\\Plugins\\"+components[i]+(i==4?L".exe":L".dll");
    return GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES;
}
static void SyncPluginControls(HWND h,int selected){
    bool installed=HasPlugin(selected);
    auto needed=[&](int id){
        if(!installed)return false;
        if(id==64)return true;
        if(id==76)return selected==0||selected==3;
        if(id==77)return selected==4;
        if(id==66||id==67||id==68||id==75)return selected==1||selected==2;
        if(id==69||id==72)return selected==1;
        if(id==70||id==71||id==73||id==74)return selected==2;
        return false;
    };
    for(int id=64;id<=77;id++){
        if(id==65)continue;
        if(HWND c=GetDlgItem(h,id))if(!needed(id))DestroyWindow(c);
    }
    auto make=[&](const wchar_t* type,const wchar_t* title,int id,DWORD style){
        if(needed(id)&&!GetDlgItem(h,id))SettingControl(h,type,title,id,0,0,1,1,style);
    };
    make(L"BUTTON",L"卸载插件",64,BS_OWNERDRAW|WS_TABSTOP);
    make(L"BUTTON",L"配置…",76,BS_OWNERDRAW|WS_TABSTOP);
    make(L"BUTTON",L"进程规则…",77,BS_OWNERDRAW|WS_TABSTOP);
    make(L"STATIC",L"",66,0);
    make(L"BUTTON",L"选择游戏…",67,BS_OWNERDRAW|WS_TABSTOP);
    make(L"STATIC",L"",68,SS_PATHELLIPSIS|SS_NOPREFIX);
    for(int n=0;n<3;n++){
        make(L"BUTTON",tuning::items[n].label,69+n,BS_AUTOCHECKBOX|WS_TABSTOP);
        make(L"STATIC",L"",72+n,0);
    }
    make(L"STATIC",L"勾选即保存，切出游戏后恢复。关闭节流可能增加耗电。\n鼠标选项影响整个桌面。",75,0);
    for(int id=64;id<=77;id++)if(HWND c=GetDlgItem(h,id))if(settingsFont)SendMessageW(c,WM_SETFONT,(WPARAM)settingsFont,FALSE);
    tuning::UpdateLabels();
}
static void LayoutPicker(HWND h);
static void RefreshPlugin(HWND h){
    int i=SelectedPlugin(h);
    SyncPluginControls(h,i);
    const wchar_t* desc[]={L"分辨率 / 刷新率",L"前台 CPU 优先级",L"节流 / 指针加速",L"NVIDIA / RTSS 限帧",L"优先级 / 核心分配"};
    const wchar_t* help[]={
        L"按 EXE 匹配，退出后恢复。支持指定显示器及备用模式。\n先恢复桌面模式再更新或卸载，规则保留。",
        L"仅将前台游戏的普通优先级提升至高于正常。\n切至后台恢复，受保护进程可能拒绝。",
        L"前台游戏可关闭进程节流、系统鼠标加速。\n可能增加耗电；强制退出后检查鼠标设置。",
        L"驱动限帧无需 RTSS；RTSS 模式需运行 RTSS。\n请勿叠加。解除上限请在卸载前保存 0。",L"启用 EXE 规则后自动监听。关闭窗口仅隐藏；退出 AeroPanel 恢复。\n卸载保留 ProcessRules.ini。"};
    SetDlgItemTextW(h,65,help[i]);
    bool found=HasPlugin(i);
    std::wstring label=found?L"已安装":L"未安装";
    if(found){
        auto file=std::wstring(folder)+L"\\Plugins\\"+(i?std::wstring(components[i])+L".json":L"plugin.json");
        if(FILE* fp=_wfopen(file.c_str(),L"rb")){
            char buf[512]={};fread(buf,1,sizeof(buf)-1,fp);fclose(fp);
            std::string raw(buf);auto pos=raw.find("-v");
            if(pos!=std::string::npos){
                auto version=raw.substr(pos+1,raw.find('"',pos)-pos-1);
                if(version.size()<32)label+=L" "+std::wstring(version.begin(),version.end());
            }
        }
    }
    std::wstring state;
    if(!found)state=L"尚未安装";
    else if(i==0)state=switcher?L"已加载":L"加载失败";
    else if(i==1||i==2){
        bool enabled=false;for(int n=0;n<3;n++)if((i==1?n==0:n>0)&&tuning::items[n].enabled)enabled=true;
        state=enabled?L"等待游戏前台":L"未启用";
        for(int n=0;n<3;n++)if((i==1?n==0:n>0)&&tuning::items[n].result==1)state=L"正在应用";
    }else if(i==3)state=L"驱动 / RTSS 限帧";
    else state=processWorker&&WaitForSingleObject(processWorker,0)==WAIT_TIMEOUT?L"后台监听中":L"未启动 · 启用后监听";
    SetDlgItemTextW(h,61,(label+L"  |  "+state+L"\n"+desc[i]).c_str());
    for(int id=66;id<=77;id++)ShowWindow(GetDlgItem(h,id),SW_HIDE);
    if(settingsSection==2){
        if(i==1||i==2){
            for(int id:{66,67,68,75})ShowWindow(GetDlgItem(h,id),SW_SHOW);
            for(int n=0;n<3;n++)if(i==1?n==0:n>0){ShowWindow(GetDlgItem(h,69+n),SW_SHOW);ShowWindow(GetDlgItem(h,72+n),SW_SHOW);}
        }
        if(found&&(i==0||i==3))ShowWindow(GetDlgItem(h,76),SW_SHOW);
        if(found&&i==4)ShowWindow(GetDlgItem(h,77),SW_SHOW);
    }
    SetDlgItemTextW(h,76,i==0?L"分辨率规则…":L"锁帧设置…");
    SetDlgItemTextW(h,66,i==1?L"帧格 · 前台生效":L"系统优化");
    SetDlgItemTextW(h,63,found?L"检查更新":L"下载并安装");
    
    EnableWindow(GetDlgItem(h,64),found);
    EnableWindow(GetDlgItem(h,76),HasPlugin(i==0?0:3));
    EnableWindow(GetDlgItem(h,77),HasPlugin(4));
    for(int n=0;n<3;++n)EnableWindow(GetDlgItem(h,69+n),HasPlugin(n?2:1));
}
static void SelectSettingsSection(int section){
    if(section==1&&!switcher)section=2;
    settingsSection=section;
    for(int id=60;id<=77;++id)ShowWindow(GetDlgItem(picker,id),section==2?SW_SHOW:SW_HIDE);
    for(int id=10;id<=54;++id){HWND item=GetDlgItem(picker,id);if(item)ShowWindow(item,section==0?SW_SHOW:SW_HIDE);}
    if(section==2)RefreshPlugin(picker);
    resolutionui::Show(section==1);
    resolutionui::Status();
    RedrawWindow(picker,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
static BOOL CALLBACK ApplySettingsFont(HWND control,LPARAM){
    HFONT font=GetDlgCtrlID(control)==45?settingsPreviewFont:settingsFont;
    if(font)SendMessageW(control,WM_SETFONT,(WPARAM)font,FALSE);
    return TRUE;
}
static void ScaleSettingsFonts(HWND h,double scale){
    int pixels=std::max(12,(int)lround(16*scale));
    HFONT oldFont=NULL,oldPreview=NULL;
    if(pixels!=settingsFontPixels||!settingsFont||!settingsPreviewFont){
        HFONT font=CreateFontW(-pixels,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        HFONT preview=CreateFontW(-MulDiv(fontSize,pixels,16),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,FIXED_PITCH,L"Consolas");
        if(!font||!preview){if(font)DeleteObject(font);if(preview)DeleteObject(preview);return;}
        oldFont=settingsFont;oldPreview=settingsPreviewFont;
        settingsFont=font;settingsPreviewFont=preview;settingsFontPixels=pixels;
    }
    EnumChildWindows(h,ApplySettingsFont,0);
    if(oldFont)DeleteObject(oldFont);if(oldPreview)DeleteObject(oldPreview);
}
static void LayoutPicker(HWND h){
    RECT r;GetClientRect(h,&r);int width=r.right,height=r.bottom;
    if(width<=0||height<=0)return;
    double scale=std::max(0.85,std::min(3.0,std::min(width/720.0,height/640.0)));
    auto px=[&](int value){return (int)lround(value*scale);};
    ScaleSettingsFonts(h,scale);
    int tabHeight=px(40);
    int buttons=height-tabHeight-px(44),left=Clamp(width*43/100,px(300),std::max(px(300),width-px(390)));
    int right=left+px(34),rightWidth=std::max(px(240),width-right-px(12)),field=right+px(124);
    HDWP batch=BeginDeferWindowPos(30);
    auto place=[&](int id,int x,int y,int w,int ht){HWND control=GetDlgItem(h,id);if(!control)return;
        y+=tabHeight;
        if(batch)batch=DeferWindowPos(batch,control,NULL,x,y,w,ht,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
        else SetWindowPos(control,NULL,x,y,w,ht,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
    };
    place(15,px(12),px(10),width-px(24),px(24));place(16,px(12),px(44),left,px(24));place(17,right,px(44),rightWidth,px(24));
    place(10,px(12),px(72),left,std::max(px(80),buttons-px(84)));
    place(11,px(12),buttons,px(90),px(30));place(12,px(112),buttons,px(90),px(30));
    place(51,px(212),buttons,px(100),px(30));place(52,px(322),buttons,px(100),px(30));
    place(53,px(432),buttons,px(80),px(30));
    place(60,px(24),px(35),width-px(48),px(175));
    place(61,px(24),px(80),width-px(48),px(54));
    place(62,px(24),px(150),px(130),px(110));
    place(63,px(170),px(148),px(170),px(32));
    place(64,px(355),px(148),px(120),px(32));
    place(77,px(24),px(290),px(230),px(34));
    place(76,px(24),px(290),px(230),px(34));
    place(66,px(24),px(270),width-px(48),px(28));
    place(67,px(24),px(305),px(135),px(30));place(68,px(170),px(309),width-px(194),px(26));
    for(int i=0;i<3;i++){
        place(69+i,px(24),px(350+40*i),px(410),px(30));
        place(72+i,px(440),px(353+40*i),width-px(464),px(28));
    }
    place(75,px(24),px(485),width-px(48),px(62));
    place(65,px(24),px(194),width-px(48),px(75));
    place(13,width-px(202),buttons,px(90),px(30));place(14,width-px(102),buttons,px(90),px(30));
    place(36,right,px(78),rightWidth,px(25));
    place(40,right,px(112),px(110),px(24));place(30,field,px(108),rightWidth-px(124),px(180));
    place(41,right,px(148),px(110),px(24));place(31,field,px(144),rightWidth-px(124),px(180));
    place(42,right,px(186),px(110),px(24));place(32,field,px(182),px(85),px(26));
    int inputWidth=std::min(px(160),std::max(px(85),(rightWidth-px(136))/2));
    place(43,right,px(224),px(110),px(24));place(33,field,px(220),inputWidth,px(26));place(34,field+inputWidth+px(12),px(220),inputWidth,px(26));
    place(37,right,px(262),rightWidth/2,px(25));place(38,right+rightWidth/2,px(262),rightWidth/2,px(25));
    place(35,right,px(304),rightWidth,px(25));
    place(44,right,px(346),px(180),px(24));place(39,right+px(196),px(342),rightWidth-px(196),px(26));
    place(46,right,px(388),rightWidth,px(52));
    place(48,right,px(448),px(109),px(28));place(49,right+px(112),px(445),rightWidth-px(181),px(29));place(50,right+rightWidth-px(63),px(445),px(63),px(29));
    place(45,right,px(480),px(80),px(43));place(54,right+px(90),px(486),rightWidth-px(90),px(30));place(47,right,px(527),rightWidth,px(24));
    if(batch)EndDeferWindowPos(batch);
    SetWindowPos(GetDlgItem(h,80),NULL,px(12),px(5),px(150),px(30),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
    SetWindowPos(GetDlgItem(h,81),NULL,px(174),px(5),px(170),px(30),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
    SetWindowPos(GetDlgItem(h,82),NULL,width-px(124),px(5),px(112),px(30),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
    SetWindowPos(GetDlgItem(h,84),NULL,px(352),px(5),px(82),px(30),SWP_NOZORDER|SWP_NOACTIVATE);
    resolutionui::Layout(h,scale,width,height);
    RedrawWindow(h,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}
static void ToggleSettingsFullscreen(){
    if(!picker)return;
    if(!settingsFullscreen){
        MONITORINFO monitor={sizeof(monitor)};
        if(!GetMonitorInfoW(MonitorFromWindow(picker,MONITOR_DEFAULTTONEAREST),&monitor))return;
        settingsPlacement.length=sizeof(settingsPlacement);
        if(!GetWindowPlacement(picker,&settingsPlacement))return;
        settingsWindowStyle=GetWindowLongPtrW(picker,GWL_STYLE);
        if(IsZoomed(picker))ShowWindow(picker,SW_RESTORE);
        settingsFullscreen=true;
        SetWindowLongPtrW(picker,GWL_STYLE,settingsWindowStyle&~(WS_OVERLAPPEDWINDOW|WS_MAXIMIZE|WS_MINIMIZE));
        SetWindowPos(picker,HWND_TOPMOST,monitor.rcMonitor.left,monitor.rcMonitor.top,
            monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_FRAMECHANGED);
    }else{
        settingsFullscreen=false;
        SetWindowLongPtrW(picker,GWL_STYLE,settingsWindowStyle);
        SetWindowPlacement(picker,&settingsPlacement);
        SetWindowPos(picker,NULL,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
    }
}
static LRESULT CALLBACK PickerProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_TIMER&&(w==540||w==541)){
        if(sourceReady||w==541){
            KillTimer(h,540);KillTimer(h,541);
            SetDlgItemTextW(h,54,L"GPU / 电压来源…");EnableWindow(GetDlgItem(h,54),TRUE);
            if(sourceReady)SourceMenu(h);else MessageBoxW(h,L"未收到传感器列表，请检查采集器和 PawnIO。",L"AeroPanel",MB_ICONWARNING);
            sourceScan=false;
        }
        return 0;
    }    if(m==WM_CREATE){
        picker=h;
        CreateSettingsTheme(h);
        BOOL dark=TRUE;DwmSetWindowAttribute(h,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
        HWND label=CreateWindowW(L"STATIC",hardwareCaption.c_str(),WS_CHILD|WS_VISIBLE,12,10,600,24,h,(HMENU)15,appInstance,NULL);
        SendMessageW(label,WM_SETFONT,(WPARAM)fontHandle,TRUE);
        SettingControl(h,L"STATIC",L"监控项目",16,12,44,310,24);
        SettingControl(h,L"STATIC",L"显示设置",17,344,44,400,24);
        sensorList=CreateWindowExW(WS_EX_CLIENTEDGE,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|LBS_MULTIPLESEL|LBS_NOINTEGRALHEIGHT,12,40,610,380,h,(HMENU)10,appInstance,NULL);
        SendMessageW(sensorList,WM_SETFONT,(WPARAM)fontHandle,TRUE);
        pickerSnapshot.clear();
        for(const auto& row:sensors)if(row.source<latency::first||row.source>=latency::first+latency::Count)pickerSnapshot.push_back(row);
        pickerSnapshot.insert(pickerSnapshot.end(),latencyMenu.begin(),latencyMenu.end());
        for(size_t i=0;i<pickerSnapshot.size();++i){std::wstring label=pickerSnapshot[i].name; if(!pickerSnapshot[i].units.empty()&&!(pickerSnapshot[i].units==L"FPS"&&label.find(L"FPS")!=std::wstring::npos))label+=L" · "+pickerSnapshot[i].units; if(pickerSnapshot[i].source==latency::first+latency::PC)label+=L" · 需游戏支持";
            SendMessageW(sensorList,LB_ADDSTRING,0,(LPARAM)label.c_str());SendMessageW(sensorList,LB_SETSEL,pickerSnapshot[i].selected,(LPARAM)i);}
        HWND c=SettingControl(h,L"BUTTON",L"监控图表",36,344,78,230,25,BS_AUTOCHECKBOX);
        SendMessageW(c,BM_SETCHECK,drawGraphs?BST_CHECKED:BST_UNCHECKED,0);
        SettingControl(h,L"STATIC",L"图表形式",40,344,112,110,24);
        c=SettingControl(h,L"COMBOBOX",L"",30,468,108,238,180,CBS_DROPDOWNLIST|WS_VSCROLL);
        for(auto text:{L"折线",L"柱状图",L"阶梯线"})SendMessageW(c,CB_ADDSTRING,0,(LPARAM)text);
        SendMessageW(c,CB_SETCURSEL,Clamp(Setting(L"GraphStyle",0),0,2),0);
        SettingControl(h,L"STATIC",L"图表项目",41,344,148,110,24);
        c=SettingControl(h,L"COMBOBOX",L"",31,468,144,238,180,CBS_DROPDOWNLIST|WS_VSCROLL);
        SendMessageW(c,CB_ADDSTRING,0,(LPARAM)L"FPS / Frametime / Latency");SendMessageW(c,CB_ADDSTRING,0,(LPARAM)L"已选传感器");
        SendMessageW(c,CB_SETCURSEL,Clamp(Setting(L"GraphScope",0),0,1),0);
        SettingControl(h,L"STATIC",L"OSD 字号",42,344,186,110,24);
        c=SettingControl(h,L"EDIT",std::to_wstring(fontSize).c_str(),32,468,182,85,26,WS_BORDER|ES_NUMBER);
        SettingControl(h,L"STATIC",L"X / Y",43,344,224,110,24);
        SettingControl(h,L"EDIT",std::to_wstring(xPos).c_str(),33,468,220,85,26,WS_BORDER);
        SettingControl(h,L"EDIT",std::to_wstring(yPos).c_str(),34,568,220,85,26,WS_BORDER);
        c=SettingControl(h,L"BUTTON",L"透明背景",37,344,262,150,25,BS_AUTOCHECKBOX);SendMessageW(c,BM_SETCHECK,transparentBackground,0);
        c=SettingControl(h,L"BUTTON",L"鼠标穿透",38,520,262,150,25,BS_AUTOCHECKBOX);SendMessageW(c,BM_SETCHECK,clickThrough,0);
        c=SettingControl(h,L"BUTTON",L"自动采集 FPS",35,344,304,350,25,BS_AUTOCHECKBOX);SendMessageW(c,BM_SETCHECK,captureEnabled,0);
        SettingControl(h,L"STATIC",L"PID · 0 自动",44,344,346,180,24);
        SettingControl(h,L"EDIT",std::to_wstring(configuredTarget).c_str(),39,540,342,166,26,WS_BORDER|ES_NUMBER);
        SettingControl(h,L"STATIC",FrameSettingsStatus().c_str(),46,344,388,366,60);
        SettingControl(h,L"STATIC",L"点击录入",48,0,0,1,1);
        HWND hotkey=SettingControl(h,L"EDIT",L"",49,0,0,1,1,WS_BORDER|ES_READONLY|WS_TABSTOP);
        SetWindowLongPtrW(hotkey,GWL_EXSTYLE,GetWindowLongPtrW(hotkey,GWL_EXSTYLE)|WS_EX_CLIENTEDGE);
        SetWindowPos(hotkey,NULL,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        SendMessageW(hotkey,EM_SETLIMITTEXT,128,0);
        SettingControl(h,L"BUTTON",L"默认",50,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        editedKey=GetPrivateProfileIntW(L"Hotkey",L"Key",VK_F10,iniPath);
        editedModifiers=GetPrivateProfileIntW(L"Hotkey",L"Modifiers",MOD_CONTROL|MOD_ALT,iniPath);
        hotkeyEdited=false;ShowHotkeyEdit(h);
        SettingControl(h,L"STATIC",L"60",45,344,462,230,50);
        SendMessageW(GetDlgItem(h,45),WM_SETFONT,(WPARAM)osdFont,TRUE);
        SettingControl(h,L"STATIC",L"F11 全屏 · Esc 返回 · 左上角原点",47,344,514,366,24);
        SetTimer(h,1,1000,NULL);
        CreateWindowW(L"BUTTON",L"全选",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,12,432,90,30,h,(HMENU)11,appInstance,NULL);
        CreateWindowW(L"BUTTON",L"清空",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,112,432,90,30,h,(HMENU)12,appInstance,NULL);
        CreateWindowW(L"BUTTON",L"保存",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,432,432,90,30,h,(HMENU)13,appInstance,NULL);
        CreateWindowW(L"BUTTON",L"取消",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,532,432,90,30,h,(HMENU)14,appInstance,NULL);
        SettingControl(h,L"BUTTON",L"GPU / 电压来源…",54,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        SettingControl(h,L"BUTTON",L"检查依赖",51,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        SettingControl(h,L"BUTTON",L"检查更新",52,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        SettingControl(h,L"BUTTON",L"硬件监控",80,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        if(SwitcherInstalled())SettingControl(h,L"BUTTON",L"分辨率切换",81,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        SettingControl(h,L"BUTTON",L"关于 / 许可",82,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        c=SettingControl(h,L"BUTTON",L"自启",53,0,0,1,1,BS_AUTOCHECKBOX|WS_TABSTOP);
        SendMessageW(c,BM_SETCHECK,resolution::StartupEnabled(),0);
        SettingControl(h,L"BUTTON",L"插件",84,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);
        const bool installed=SwitcherInstalled();
        c=SettingControl(h,L"COMBOBOX",L"",60,0,0,1,1,CBS_DROPDOWNLIST|WS_TABSTOP);
        for(auto name:{L"分辨率切换 · AeroResolutionSwitcher",L"帧格 · AeroFrame",L"系统优化 · AeroSystemOptimize",L"锁帧 · AeroFrameLimiter",L"进程管理 · AeroProcessManager"})
            SendMessageW(c,CB_ADDSTRING,0,(LPARAM)name);
        SendMessageW(c,CB_SETCURSEL,0,0);
        SettingControl(h,L"STATIC",switcher?L"已加载 · 分辨率 / 刷新率":installed?L"加载失败，请重装。":L"未安装 · 分辨率 / 刷新率",61,0,0,1,1);
        c=SettingControl(h,L"COMBOBOX",L"",62,0,0,1,1,CBS_DROPDOWNLIST|WS_TABSTOP);
        SendMessageW(c,CB_ADDSTRING,0,(LPARAM)L"稳定版");
        SendMessageW(c,CB_ADDSTRING,0,(LPARAM)L"预览版");
        SendMessageW(c,CB_SETCURSEL,GetPrivateProfileIntW(L"Plugins",L"Preview",0,iniPath)==1,0);
        SettingControl(h,L"BUTTON",installed?L"检查并更新":L"下载安装",63,0,0,1,1,BS_OWNERDRAW|WS_TABSTOP);

        SettingControl(h,L"STATIC",L"安装或卸载后重启，请先保存。\n离线卸载保留规则。",65,0,0,1,1);
        tuning::UpdateLabels();RefreshPlugin(h);
        resolutionui::Create(h);
#ifdef AERO_EMBED_TEST_ENGINE
        resolutionui::Refresh();resolutionui::CurrentMode();
#endif
        LayoutPicker(h);SelectSettingsSection(settingsSection);return 0;
    }
    if(m==WM_NOTIFY&&resolutionui::Notify(reinterpret_cast<NMHDR*>(l)))return 0;
    if(m==WM_TIMER){
        if(w==settingsLayoutTimer){
            KillTimer(h,settingsLayoutTimer);
            settingsLayoutQueued=false;
            LayoutPicker(h);
        }else if(w==1&&!settingsDragging){
            if(settingsSection==0)SetWindowTextW(GetDlgItem(h,46),FrameSettingsStatus().c_str());
            else if(settingsSection==1)resolutionui::Status();
        }
        return 0;
    }
    if(m==WM_ENTERSIZEMOVE){settingsDragging=true;return 0;}
    if(m==WM_EXITSIZEMOVE){
        settingsDragging=false;
        if(settingsLayoutQueued){
            KillTimer(h,settingsLayoutTimer);
            settingsLayoutQueued=false;
            LayoutPicker(h);
        }
        return 0;
    }
    if(m==WM_GETMINMAXINFO&&!settingsFullscreen){
        RECT minimum={0,0,720,640};
        AdjustWindowRectEx(&minimum,(DWORD)GetWindowLongPtrW(h,GWL_STYLE),FALSE,(DWORD)GetWindowLongPtrW(h,GWL_EXSTYLE));
        MINMAXINFO* limits=(MINMAXINFO*)l;
        limits->ptMinTrackSize.x=minimum.right-minimum.left;
        limits->ptMinTrackSize.y=minimum.bottom-minimum.top;
        return 0;
    }
    if(m==WM_SIZE){
        if(w==SIZE_MINIMIZED)return 0;
        if(!settingsDragging)LayoutPicker(h);
        else if(!settingsLayoutQueued){
            settingsLayoutQueued=SetTimer(h,settingsLayoutTimer,settingsLayoutDelayMs,NULL)!=0;
            if(!settingsLayoutQueued)LayoutPicker(h);
        }
        return 0;
    }
    if(m==WM_COMMAND){int id=LOWORD(w);
        if(id==60&&HIWORD(w)==CBN_SELCHANGE){RefreshPlugin(h);LayoutPicker(h);return 0;}
        if(id==77){
            auto file=std::wstring(folder)+L"\\Plugins\\AeroProcessManager.exe";
            if((INT_PTR)ShellExecuteW(h,L"open",file.c_str(),nullptr,folder,SW_SHOW)<=32)MessageBoxW(h,L"无法启动进程管理插件",L"AeroPanel",MB_ICONWARNING);
            return 0;
        }
        if(id==76&&SelectedPlugin(h)==0){SelectSettingsSection(1);return 0;}
        if(id==76){
            auto file=std::wstring(folder)+L"\\Plugins\\AeroFrameLimiter.dll";
            HMODULE dll=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            using Show=int(*)(HMODULE,HWND,const wchar_t*);
            auto show=dll?(Show)GetProcAddress(dll,"ShowLimiter"):nullptr;
            if(!show||show(dll,h,tuning::target)<0)MessageBoxW(h,L"无法打开锁帧插件，请检查安装。",L"AeroPanel",MB_ICONWARNING);
            if(dll)FreeLibrary(dll);
            return 0;
        }
        if(id==67||(id>=69&&id<=71)){tuning::Command(h,id);RefreshPlugin(h);return 0;}
        if(id==84){SelectSettingsSection(2);return 0;}
        if(id==54){
            gpuProbe.reset();
            if(sourceReady&&hardwareModeSent==1){SourceMenu(h);return 0;}
            sourceReady=false;sourceScan=true;SetDlgItemTextW(h,54,L"正在读取硬件…");
            EnableWindow(GetDlgItem(h,54),FALSE);SetTimer(h,540,200,NULL);SetTimer(h,541,15000,NULL);ReadApi();return 0;
        }
        if(id==53){
            bool on=IsDlgButtonChecked(h,53)==BST_CHECKED;
            if(!resolution::SetStartup(on)){
                CheckDlgButton(h,53,on?BST_UNCHECKED:BST_CHECKED);
                MessageBoxW(h,L"无法更改开机自启。",L"AeroPanel",MB_ICONWARNING);
            }
            return 0;
        }
        if(id==51||id==52||id==63||id==64){
            const bool plugin=id==63||id==64;
            if(id==64&&MessageBoxW(h,L"卸载所选插件并重启 AeroPanel？已保存的配置会保留。",components[SelectedPlugin(h)],MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return 0;
            const bool checkUpdate=id==52;
            const wchar_t* title=plugin?components[SelectedPlugin(h)]:checkUpdate?L"检查更新":L"检查依赖";
            const std::wstring script=std::wstring(folder)+((plugin||checkUpdate)?L"\\Start-AeroPanel.ps1":L"\\Check-Environment.ps1");
            if(GetFileAttributesW(script.c_str())==INVALID_FILE_ATTRIBUTES){
                MessageBoxW(h,L"缺少检查脚本。请解压完整的 AeroPanel 安装包。",title,MB_ICONWARNING);
                return 0;
            }
            wchar_t systemDirectory[MAX_PATH];
            const UINT length=GetSystemDirectoryW(systemDirectory,MAX_PATH);
            if(length&&length<MAX_PATH){
                const std::wstring powershell=std::wstring(systemDirectory)+L"\\WindowsPowerShell\\v1.0\\powershell.exe";
                std::wstring arguments=L"-NoProfile -NoExit -ExecutionPolicy Bypass -File \""+script+L"\"";
                if(plugin){
                    const bool preview=SendDlgItemMessageW(h,62,CB_GETCURSEL,0,0)==1;
                    if(id==63)WritePrivateProfileStringW(L"Plugins",L"Preview",preview?L"1":L"0",iniPath);
                    arguments+=std::wstring(L" -ComponentName ")+components[SelectedPlugin(h)];
                    arguments+=id==64?L" -Plugin Remove":L" -Plugin Install";
                    arguments+=L" -UpdateFromProcessId "+std::to_wstring(GetCurrentProcessId());
                    arguments+=preview?L" -Channel Preview":L" -Channel Stable";
                }else if(checkUpdate){
                    const int channel=MessageBoxW(h,L"更新渠道\n是：稳定版\n否：预览版\n取消：返回",title,MB_YESNOCANCEL|MB_ICONQUESTION);
                    if(channel!=IDYES&&channel!=IDNO)return 0;
                    arguments+=L" -UpdateFromProcessId "+std::to_wstring(GetCurrentProcessId())+
                        (channel==IDYES?L" -Channel Stable":L" -Channel Preview");
                }
                else arguments+=L" -DownloadMissing";
                if((INT_PTR)ShellExecuteW(h,L"open",powershell.c_str(),arguments.c_str(),folder,SW_SHOWNORMAL)>32)return 0;
            }
            MessageBoxW(h,L"无法启动 Windows PowerShell。",title,MB_ICONWARNING);
            return 0;
        }
        if(id==80||id==81){SelectSettingsSection(id-80);return 0;}
        if(id==82){std::wstring notice=L"AeroPanel v4.2.7\n性能监控 + 可选功能插件\n功能参考：github.com/Drinkwater10086/aeropanel\n分辨率模块独立原生实现。\n\n内嵌 PresentMon 2.3.1 / 2.6.1 许可证：\n"+Wide(CaptureLicense,sizeof(CaptureLicense)-1);MessageBoxW(h,notice.c_str(),L"关于与第三方许可",MB_ICONINFORMATION);return 0;}
        if(id>=100&&id<=156){if(id==108||id==110||id==132||id==134){if(HIWORD(w)==EN_KILLFOCUS)resolutionui::Command(id);}else if((id!=125&&id!=128&&id!=129&&id!=130&&id!=135)||HIWORD(w)==CBN_SELCHANGE)resolutionui::Command(id);return 0;}
        if(id==11||id==12){SendMessageW(sensorList,LB_SETSEL,id==11,-1);return 0;}
        if(id==50){editedKey=VK_F10;editedModifiers=MOD_CONTROL|MOD_ALT;hotkeyEdited=true;ShowHotkeyEdit(h);return 0;}
        if(id==13){
            if(!SaveHotkeyEdit(h))return 0;
            for(size_t i=0;i<pickerSnapshot.size();++i)WritePrivateProfileStringW(L"Sensors",pickerSnapshot[i].key.c_str(),SendMessageW(sensorList,LB_GETSEL,i,0)>0?L"1":L"0",iniPath);
            SetLocal(L"GraphStyle",(int)SendMessageW(GetDlgItem(h,30),CB_GETCURSEL,0,0));
            SetLocal(L"GraphScope",(int)SendMessageW(GetDlgItem(h,31),CB_GETCURSEL,0,0));
            BOOL ok=FALSE;int size=GetDlgItemInt(h,32,&ok,FALSE);if(ok)SetLocal(L"FontSize",Clamp(size,12,36));
            int pos=(int)GetDlgItemInt(h,33,&ok,TRUE);if(ok)SetLocal(L"X",pos);
            pos=(int)GetDlgItemInt(h,34,&ok,TRUE);if(ok)SetLocal(L"Y",pos);
            SetLocal(L"Graphs",SendMessageW(GetDlgItem(h,36),BM_GETCHECK,0,0)==BST_CHECKED);
            SetLocal(L"Transparent",SendMessageW(GetDlgItem(h,37),BM_GETCHECK,0,0)==BST_CHECKED);
            SetLocal(L"ClickThrough",SendMessageW(GetDlgItem(h,38),BM_GETCHECK,0,0)==BST_CHECKED);
            bool enabled=SendMessageW(GetDlgItem(h,35),BM_GETCHECK,0,0)==BST_CHECKED;
            WritePrivateProfileStringW(L"Capture",L"Enabled",enabled?L"1":L"0",iniPath);
            wchar_t pid[40];GetDlgItemTextW(h,39,pid,40);WritePrivateProfileStringW(L"Capture",L"TargetPID",pid,iniPath);
            LoadSettings();if(captureEnabled&&panelVisible)StartFrames();else StopFrames();
            scrollRow=0;ApplyAppearance();RestorePosition();ReadSensors();RefreshPanel();DestroyWindow(h);return 0;}
        if(id==14){DestroyWindow(h);return 0;}
    }
    if(m==WM_CTLCOLORSTATIC&&GetDlgCtrlID((HWND)l)==49){
        HDC dc=(HDC)w;SetBkMode(dc,OPAQUE);SetBkColor(dc,RGB(35,39,45));SetTextColor(dc,RGB(230,240,250));
        return (LRESULT)settingsBrush;
    }
    if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLORBTN){HDC dc=(HDC)w;
        PaintSettingsBackground(h,dc,(HWND)l);SetTextColor(dc,RGB(225,230,240));SetBkMode(dc,TRANSPARENT);
        return (LRESULT)GetStockObject(HOLLOW_BRUSH);}
    if(m==WM_CTLCOLORLISTBOX||m==WM_CTLCOLOREDIT){HDC dc=(HDC)w;
        SetTextColor(dc,RGB(210,225,235));SetBkColor(dc,RGB(35,39,45));return (LRESULT)settingsBrush;}
    if(m==WM_ERASEBKGND)return 1;
    if(m==WM_PAINT){
        PAINTSTRUCT paint;
        HDC dc=BeginPaint(h,&paint);
        PaintSettingsBackground(h,dc);
        EndPaint(h,&paint);
        return 0;
    }
    if(m==WM_PRINTCLIENT){PaintSettingsBackground(h,(HDC)w);return 0;}
    if(m==WM_DRAWITEM){DRAWITEMSTRUCT* item=(DRAWITEMSTRUCT*)l;if(item->CtlType==ODT_BUTTON){
        const bool disabled=(item->itemState&ODS_DISABLED)!=0;
        HBRUSH brush=CreateSolidBrush((item->itemState&ODS_SELECTED)||(item->CtlID==(settingsSection==2?84:80+settingsSection))?RGB(42,78,100):RGB(49,56,65));
        FillRect(item->hDC,&item->rcItem,brush);DeleteObject(brush);
        brush=CreateSolidBrush(disabled?RGB(82,88,98):RGB(0,150,210));FrameRect(item->hDC,&item->rcItem,brush);DeleteObject(brush);
        wchar_t text[80];GetWindowTextW(item->hwndItem,text,80);SetBkMode(item->hDC,TRANSPARENT);SetTextColor(item->hDC,disabled?RGB(144,151,162):RGB(225,235,240));
        HFONT old=(HFONT)SelectObject(item->hDC,settingsFont?settingsFont:fontHandle);DrawTextW(item->hDC,text,-1,&item->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);SelectObject(item->hDC,old);
        if(item->itemState&ODS_FOCUS){RECT r=item->rcItem;InflateRect(&r,-4,-4);DrawFocusRect(item->hDC,&r);}return TRUE;}}
    if(m==WM_DESTROY){
        sourceScan=false;KillTimer(h,540);KillTimer(h,541);
        KillTimer(h,settingsLayoutTimer);
        settingsDragging=settingsLayoutQueued=false;
        settingsFullscreen=false;
        picker=NULL;
        return 0;
    }
    if(m==WM_NCDESTROY){
        ReleaseSettingsTheme();
        resolutionui::ReleaseRuleUI();
        std::vector<Sensor>().swap(pickerSnapshot);
        if(settingsFont)DeleteObject(settingsFont);if(settingsPreviewFont)DeleteObject(settingsPreviewFont);
        settingsFont=settingsPreviewFont=NULL;settingsFontPixels=0;
    }
    return DefWindowProcW(h,m,w,l);
}
static void OpenPicker(bool activate=true){
    if(picker){if(IsIconic(picker))ShowWindow(picker,SW_RESTORE);SetForegroundWindow(picker);return;}
    picker=CreateWindowExW(WS_EX_TOPMOST|WS_EX_APPWINDOW,L"AeroPanelPicker",L"AeroPanel · 设置",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,200,100,750,700,panel,NULL,appInstance,NULL);
    ShowWindow(picker,activate?SW_SHOW:SW_SHOWNOACTIVATE);
    if(activate)SetForegroundWindow(picker);
}
static void SetApiAdmin(bool enabled){
    StopApi();apiAdmin=enabled;if(captureEnabled&&fpsProcess)StartApi();
    if(enabled&&!apiBroker.process){apiAdmin=false;if(captureEnabled&&fpsProcess)StartApi();}
    WritePrivateProfileStringW(L"Capture",L"APIAdmin",apiAdmin?L"1":L"0",iniPath);
}
static void ToggleOverlay(){
    panelVisible=!panelVisible;
    if(panelVisible){
        if(captureEnabled)StartFrames();
        ReadSensors();RestorePosition();RefreshPanel();
        Log(L"Overlay shown; frame capture restored according to settings.");
    }else{
        ShowWindow(panel,SW_HIDE);ReleaseLayer();
        StopFrames();
        for(const auto& sensor:sensors)if(IsFrameSource(sensor.source)||sensor.source>=latency::first)history.erase(sensor.key);
        Log(L"Overlay hidden; frame capture paused.");
    }
}
static void ShowMenu(){
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,6,panelVisible?L"隐藏 OSD":L"显示 OSD");
    AppendMenuW(menu,MF_STRING,1,L"监控设置…");
    AppendMenuW(menu,MF_STRING,3,fpsProcess?L"停止 FPS 采集":L"启用 FPS 采集");
    AppendMenuW(menu,MF_STRING|(apiAdmin?MF_CHECKED:0),14,L"增强 API · 管理员");
    AppendMenuW(menu,MF_STRING,15,L"帧率反馈 · GitHub");
    AppendMenuW(menu,MF_STRING|(cpuVoltageEnabled?MF_CHECKED:0),16,L"CPU Voltage");
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING|(transparentBackground?MF_CHECKED:0),7,L"透明背景");
    AppendMenuW(menu,MF_STRING|(clickThrough?MF_CHECKED:0),8,L"鼠标穿透");
    AppendMenuW(menu,MF_STRING|(compactStyle?MF_CHECKED:0),9,L"RTSS 紧凑模式");
    AppendMenuW(menu,MF_STRING|(drawGraphs?MF_CHECKED:0),12,L"显示曲线");
    AppendMenuW(menu,MF_STRING,10,L"放大字号");AppendMenuW(menu,MF_STRING,11,L"缩小字号");
    HMENU positions=CreatePopupMenu();
    AppendMenuW(positions,MF_STRING,20,L"左上角");AppendMenuW(positions,MF_STRING,21,L"右上角");
    AppendMenuW(positions,MF_STRING,22,L"左下角");AppendMenuW(positions,MF_STRING,23,L"右下角");
    AppendMenuW(menu,MF_POPUP,(UINT_PTR)positions,L"移至当前屏");
    AppendMenuW(menu,MF_STRING,4,L"重载设置");AppendMenuW(menu,MF_SEPARATOR,0,NULL);AppendMenuW(menu,MF_STRING,5,L"退出");
    POINT pt={};GetCursorPos(&pt);
    UINT flags=TPM_RETURNCMD|TPM_NONOTIFY|TPM_WORKAREA;
    MONITORINFO monitor={sizeof(monitor)};
    if(GetMonitorInfoW(MonitorFromPoint(pt,MONITOR_DEFAULTTONEAREST),&monitor)){
        const RECT& work=monitor.rcWork;
        if(pt.y>=work.bottom)flags|=TPM_BOTTOMALIGN;
        if(pt.x>=work.right)flags|=TPM_RIGHTALIGN;
        pt.x=Clamp(pt.x,work.left,work.right-1);
        pt.y=Clamp(pt.y,work.top,work.bottom-1);
    }
    SetForegroundWindow(panel);
    UINT id=TrackPopupMenu(menu,flags,pt.x,pt.y,0,panel,NULL);
    DestroyMenu(menu);PostMessageW(panel,WM_NULL,0,0);
    if(id==1)OpenPicker();
    if(id==3){captureEnabled=!captureEnabled;WritePrivateProfileStringW(L"Capture",L"Enabled",captureEnabled?L"1":L"0",iniPath);if(captureEnabled&&panelVisible)StartFrames();else StopFrames();}
    if(id==14)SetApiAdmin(!apiAdmin);
    if(id==16){
        cpuVoltageEnabled=!cpuVoltageEnabled;
        if(cpuVoltageEnabled){sensorSelection[L"CpuVcore"]=true;WritePrivateProfileStringW(L"Sensors",L"CpuVcore",L"1",iniPath);}
        WritePrivateProfileStringW(L"Capture",L"BoardVoltage",cpuVoltageEnabled?L"1":L"0",iniPath);
        ReadSensors();
    }
    if(id==15){
        const auto result=ShellExecuteW(panel,L"open",
            L"https://github.com/Drinkwater10086/aeropanel/issues/new?title=%5BFPS%5D%20",
            NULL,NULL,SW_SHOWNORMAL);
        if((INT_PTR)result<=32)MessageBoxW(panel,L"请访问 github.com/Drinkwater10086/aeropanel/issues",
            L"无法打开反馈页面",MB_OK|MB_ICONINFORMATION);
    }
    if(id==4){LoadSettings();RegisterOverlayHotkey();if(captureEnabled&&panelVisible)StartFrames();else StopFrames();ApplyAppearance();SetTimer(panel,1,interval,NULL);RestorePosition();ReadSensors();}
    if(id==6)ToggleOverlay();
    if(id==7){transparentBackground=!transparentBackground;SetLocal(L"Transparent",transparentBackground);ApplyAppearance();}
    if(id==8){clickThrough=!clickThrough;SetLocal(L"ClickThrough",clickThrough);ApplyAppearance();}
    if(id==9){compactStyle=!compactStyle;scrollRow=0;SetLocal(L"CompactStyle",compactStyle);}
    if(id==12){drawGraphs=!drawGraphs;if(!drawGraphs)history.clear();scrollRow=0;SetLocal(L"Graphs",drawGraphs);}
    if(id==10||id==11){fontSize=Clamp(fontSize+(id==10?2:-2),12,36);SetLocal(L"FontSize",fontSize);ApplyAppearance();}
    if(id>=20&&id<=23){MONITORINFO info={sizeof(info)};if(GetMonitorInfoW(MonitorFromPoint(pt,MONITOR_DEFAULTTONEAREST),&info)){
        xPos=id%2?std::max(info.rcWork.left,info.rcWork.right-panelWidth):info.rcWork.left;
        yPos=id>=22?std::max(info.rcWork.top,info.rcWork.bottom-panelHeight):info.rcWork.top;
        SetLocal(L"X",xPos);SetLocal(L"Y",yPos);RestorePosition();}}
    if(id==5){DestroyWindow(panel);return;}
    RefreshPanel();if(trayAdded&&!id)Shell_NotifyIconW(NIM_SETFOCUS,&trayData);
}
static LRESULT CALLBACK PanelProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_INPUT&&latency::registered)latency::event(l);
    if(m==WM_APP+17){SetApiAdmin(true);return 0;}
    if(m==taskbarCreated&&taskbarCreated){trayAdded=false;AddTray();return 0;}
    if(m==TRAY_MESSAGE){UINT event=LOWORD(l);
        if(event==WM_CONTEXTMENU||event==WM_RBUTTONUP)ShowMenu();
        else if(event==NIN_SELECT||event==NIN_KEYSELECT||event==WM_LBUTTONDBLCLK)OpenPicker();
        return 0;}
    switch(m){
    case WM_TIMER:
        if(w==713){
            KillTimer(h,713);
            if(panelVisible){RestorePosition();RefreshPanel();}
            return 0;
        }
        if(quitAt&&GetTickCount64()>=quitAt){DestroyWindow(h);return 0;}
        if(w==trayPreferenceTimer){
            if(EnsureTrayPreference()||++trayPreferenceAttempts>=10)KillTimer(h,trayPreferenceTimer);
            return 0;
        }
        if(w==1){if(panelVisible||picker)ReadSensors();if(panelVisible)RefreshPanel();if(!trayAdded)AddTray();}
        if(w==2){
            static ULONGLONG nextFramePoll=0;
            const DWORD previousForeground=lastForeground;
            if(fpsProcess)TrackForeground();
            if(previousForeground!=lastForeground && panelVisible && !picker)
                SetTimer(h,713,350,NULL);
            const auto now=GetTickCount64();
            if(now>=nextFramePoll||previousForeground!=lastForeground){
                ReadFrames();
                nextFramePoll=now+475;
            }
            resolution::Tick();tuning::Tick();ProcessWorkerTick();
        }return 0;
    case WM_HOTKEY:if(w==overlayHotkeyId&&(!picker||GetFocus()!=GetDlgItem(picker,49)))ToggleOverlay();return 0;
    case WM_APP+18:ToggleOverlay();return 0;
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_MOUSEWHEEL:{int delta=(short)HIWORD(w);int count=0;for(const Sensor& s:sensors)if(s.selected)++count;
        const int step=compactStyle&&drawGraphs?1:3;
        scrollRow=Clamp(scrollRow+(delta>0?-step:step),0,std::max(0,count-1));RefreshPanel();return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);if(!transparentBackground){RECT r;GetClientRect(h,&r);PaintPanel(dc,r);}EndPaint(h,&ps);if(transparentBackground)RefreshPanel();return 0;}
    case WM_DISPLAYCHANGE:
        if(panelVisible){RestorePosition();RefreshPanel();SetTimer(h,713,350,NULL);}
        resolutionui::DisplayChanged();return 0;
    case WM_SETTINGCHANGE:
        if(w==SPI_SETWORKAREA && panelVisible)SetTimer(h,713,350,NULL);
        break;
    case WM_CONTEXTMENU:ShowMenu();return 0;
    case WM_CLOSE:DestroyWindow(h);return 0;
    case WM_DESTROY:UnregisterHotKey(h,overlayHotkeyId);tuning::Stop();if(processWorker){CloseHandle(processWorker);processWorker=nullptr;}resolution::Shutdown();DeleteTray();KillTimer(h,1);KillTimer(h,2);if(picker)DestroyWindow(picker);PostQuitMessage(0);return 0;
    }return DefWindowProcW(h,m,w,l);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int){
    appInstance=instance;
    int checkExit=0;
    wchar_t path[MAX_PATH];if(!GetModuleFileNameW(NULL,path,MAX_PATH)||wcslen(path)>=MAX_PATH-5)return 1;
    if(!IsUserAnAdmin()){
        const INT_PTR result=(INT_PTR)ShellExecuteW(NULL,L"runas",path,command,NULL,SW_SHOWNORMAL);
        if(result<=32)MessageBoxW(NULL,L"AeroPanel 需要管理员权限才能启动。",L"AeroPanel",MB_ICONWARNING);
        return result>32?0:1;
    }
    wcscpy(folder,path);wchar_t* slash=wcsrchr(folder,L'\\');if(!slash)return 1;*slash=0;
    wcscpy(iniPath,path);wchar_t* dot=wcsrchr(iniPath,L'.');if(!dot)return 1;wcscpy(dot,L".ini");
    wcscpy(logPath,path);wcscpy(wcsrchr(logPath,L'.'),L".log");
    HANDLE mutex=CreateMutexW(NULL,FALSE,L"Local\\AeroPanel.Standalone.v1");
    if(!mutex||GetLastError()==ERROR_ALREADY_EXISTS){
        HWND existing=FindWindowW(L"AeroPanelStandalone",NULL);
        if(existing){if(wcsstr(command,L"--toggle-overlay"))PostMessageW(existing,WM_APP+18,0,0);else if(wcsstr(command,L"--quit"))PostMessageW(existing,WM_CLOSE,0,0);else if(wcsstr(command,L"--api-admin"))PostMessageW(existing,WM_APP+17,0,0);else PostMessageW(existing,TRAY_MESSAGE,0,NIN_SELECT);}
        if(mutex)CloseHandle(mutex);return 0;}
    if(wcsstr(command,L"--quit")||wcsstr(command,L"--toggle-overlay")){CloseHandle(mutex);return 0;}
    if(wcsstr(command,L"--smoke"))quitAt=GetTickCount64()+30000;
    const wchar_t* targetArg=wcsstr(command,L"--fps-pid=");
    if(targetArg){fpsTarget=wcstoul(targetArg+10,NULL,10);fixedFpsTarget=fpsTarget!=0;fpsTargetName=L"指定测试进程";}
    SetProcessDPIAware();LoadSettings();if(wcsstr(command,L"--plugins"))settingsSection=2;resolution::Init();tuning::Load();
    if(wcsstr(command,L"--api-admin")){apiAdmin=true;WritePrivateProfileStringW(L"Capture",L"APIAdmin",L"1",iniPath);}
    if(wcsstr(command,L"--enable-startup")){bool ok=resolution::SetStartup(true);CloseHandle(mutex);return ok?0:6;}
    fontHandle=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    settingsBrush=CreateSolidBrush(RGB(35,39,45));trayIcon=CreateTrayIcon();taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc={};wc.hInstance=instance;wc.lpfnWndProc=PanelProc;wc.lpszClassName=L"AeroPanelStandalone";wc.hCursor=LoadCursorW(NULL,IDC_ARROW);wc.hIcon=trayIcon;RegisterClassW(&wc);
    wc.lpfnWndProc=PickerProc;wc.lpszClassName=L"AeroPanelPicker";RegisterClassW(&wc);
    panel=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"AeroPanelStandalone",L"硬件监控 · AeroPanel",WS_POPUP,xPos,yPos,panelWidth,panelHeight,NULL,NULL,instance,NULL);
    if(!panel){DeleteObject(fontHandle);DeleteObject(settingsBrush);if(trayIcon)DestroyIcon(trayIcon);CloseHandle(mutex);return 2;}
    ApplyAppearance();
    ReadSensors();
    if(wcsstr(command,L"--verify-picker")){
        if(sensors.empty()){Log(L"PICKER CHECK FAIL: no sensor data.");checkExit=4;}
        else {
            picker=CreateWindowExW(0,L"AeroPanelPicker",L"Picker validation",WS_OVERLAPPED,0,0,650,510,panel,NULL,instance,NULL);
            if(!picker){Log(L"PICKER CHECK FAIL: window creation failed.");checkExit=4;}
            else {
                SendMessageW(sensorList,LB_SETSEL,FALSE,-1);SendMessageW(sensorList,LB_SETSEL,TRUE,0);
                bool listOk=SendMessageW(sensorList,LB_GETSELCOUNT,0,0)==1;
                SendMessageW(picker,WM_COMMAND,13,0);
                unsigned selected=0;for(const Sensor& s:sensors)if(s.selected)++selected;
                bool saved=listOk && selected==1 && sensors[0].selected;
                Log(saved?L"PICKER CHECK PASS: real listbox selection saved to local INI and re-read as exactly one sensor.":L"PICKER CHECK FAIL: selection persistence mismatch.");
                if(!saved)checkExit=4;
            }
        }
        DestroyWindow(panel);
    }else{
        TryStartAfterburner();
        StartHardware();
        RegisterOverlayHotkey();
        AddTray();RestorePosition();RefreshPanel();SetTimer(panel,1,interval,NULL);SetTimer(panel,2,250,NULL);
        if(wcsstr(command,L"--verify-tray")){
            bool first=trayAdded;DeleteTray();SendMessageW(panel,taskbarCreated,0,0);
            Log(first&&trayAdded?L"TRAY CHECK PASS: icon added, removed and restored through TaskbarCreated handler.":L"TRAY CHECK FAIL.");
            if(!first||!trayAdded)checkExit=4;
        }
        if(wcsstr(command,L"--ui-smoke")||!wcsstr(command,L"--background"))OpenPicker();
        if(captureEnabled||wcsstr(command,L"--fps-smoke"))StartFrames();
    }
    Log(L"AeroPanel started.");
    MSG msg;int result;while((result=GetMessageW(&msg,NULL,0,0))>0){
        if(CaptureOverlayHotkey(msg))continue;
        if(picker&&msg.message==WM_KEYDOWN&&(msg.hwnd==picker||IsChild(picker,msg.hwnd))&&
            (msg.wParam==VK_F11||(msg.wParam==VK_ESCAPE&&settingsFullscreen))){
            if(!(msg.lParam&(1L<<30)))ToggleSettingsFullscreen();continue;
        }
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    if(wcsstr(command,L"--render-check")){SaveRenderDiagnostics();if(!VerifyCurveRendering())checkExit=5;}
    StopApiChannel(apiBroker);
    StopFrames();
    PROCESS_MEMORY_COUNTERS_EX memory={};memory.cb=sizeof(memory);wchar_t stats[260];
    if(GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&memory,sizeof(memory))){
        swprintf(stats,260,L"Stopped: updates=%lu exportedSensors=%u fpsFrames=%llu workingSet=%.2fMiB privateCommit=%.2fMiB",
            (unsigned long)updateCount,(unsigned)sensors.size(),totalFrames,memory.WorkingSetSize/1048576.0,memory.PrivateUsage/1048576.0);Log(stats);}
    ReleaseLayer();if(osdFont)DeleteObject(osdFont);if(graphValueFont)DeleteObject(graphValueFont);DeleteObject(fontHandle);DeleteObject(settingsBrush);if(trayIcon)DestroyIcon(trayIcon);CloseHandle(mutex);return result==-1?3:checkExit;
}


