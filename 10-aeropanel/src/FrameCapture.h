#pragma once
#include <tlhelp32.h>
#include <evntrace.h>
#include <string_view>
#include <charconv>
// PresentMon 2.3.1 --output_stdout --v1_metrics, verified against actual CSV.
static HANDLE fpsProcess=NULL,fpsPipe=NULL,fpsErrorPipe=NULL,fpsJob=NULL;
static DWORD fpsTarget=0,lastForeground=0,configuredTarget=0;
static bool fixedFpsTarget=false,captureEnabled=true;
static std::wstring fpsTargetName,foregroundName;
static std::string csvPending,errorPending,lastCaptureError;
static int displayColumn=-1,droppedColumn=-1;
static int pidColumn=-1,msColumn=-1,appColumn=-1,chainColumn=-1,runtimeColumn=-1;
static std::deque<double> frameTimes;
static double totalMs=0;
static unsigned long long totalFrames=0;
static ULONGLONG lastFrameTick=0,captureStarted=0;
static bool captureSilenceLogged=false, presentSessionPending=false;
static std::wstring fpsStatus=L"FPS · 启动中";
struct RecentFrame{
    ULONGLONG tick=0;float ms=0,displayMs=0;
    RecentFrame()=default;
    RecentFrame(double v,ULONGLONG t,float d=0):tick(t),ms((float)v),displayMs(d){}
};
// Most candidate streams are sparse. Allocate only the history they need and
// reuse slots once they reach the existing 512-frame limit.
class RecentFrames {
    static constexpr size_t limit=512;
    std::vector<RecentFrame> entries;
    size_t head=0,count=0;
public:
    size_t size()const{return count;}
    bool empty()const{return count==0;}
    const RecentFrame& operator[](size_t i)const{return entries[(head+i)&(entries.size()-1)];}
    const RecentFrame& front()const{return (*this)[0];}
    void pop_front(){if(count){head=(head+1)&(entries.size()-1);--count;}}
    void push_back(const RecentFrame& frame){
        if(count==limit){entries[head]=frame;head=(head+1)&(limit-1);return;}
        if(count==entries.size()){
            std::vector<RecentFrame> grown(count?count*2:4);
            for(size_t i=0;i<count;++i)grown[i]=(*this)[i];
            entries.swap(grown);head=0;
        }
        entries[(head+count)&(entries.size()-1)]=frame;++count;
    }
};
#include "Latency.h"
static unsigned runningOptions=0;
static DWORD runningFilter=0;
struct FrameStream{std::wstring name,runtime;RecentFrames recent;ULONGLONG last=0;};
using FrameKey=std::pair<DWORD,std::string>;
static std::map<FrameKey,FrameStream> streams;
static FrameKey activeStream={0,""};

static std::vector<std::string> CsvRow(std::string_view line){
    std::vector<std::string> fields;std::string cell;bool quoted=false;
    for(size_t i=0;i<line.size();++i){char c=line[i];
        if(c=='"'){if(quoted&&i+1<line.size()&&line[i+1]=='"'){cell+='"';++i;}else quoted=!quoted;}
        else if(c==','&&!quoted){fields.push_back(cell);cell.clear();}else if(c!='\r')cell+=c;
    }fields.push_back(cell);return fields;
}
// Keep only the columns the overlay uses, including quoted CSV cells.
static bool ReadFrameColumns(std::string_view line,const int (&wanted)[7],std::string (&values)[7]){
    const int last=*std::max_element(wanted,wanted+7);
    std::string* output=nullptr;
    auto select=[&](int column){
        output=nullptr;
        for(size_t i=0;i<7;++i)if(wanted[i]==column){output=&values[i];break;}
    };
    for(auto& value:values)value.clear();
    int column=0;
    bool quoted=false;
    select(column);
    for(size_t i=0;i<line.size();++i){
        char c=line[i];
        if(c=='"'){
            if(quoted&&i+1<line.size()&&line[i+1]=='"'){
                if(output)*output+='"';
                ++i;
            }else quoted=!quoted;
        }else if(c==','&&!quoted){
            if(column==last)return true;
            select(++column);
        }else if(output&&c!='\r')*output+=c;
    }
    return column>=last&&!quoted;
}
static std::wstring ProcessName(DWORD pid){
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);wchar_t text[MAX_PATH]=L"";DWORD n=MAX_PATH;
    if(p){QueryFullProcessImageNameW(p,0,text,&n);CloseHandle(p);}
    if(!text[0]){
        HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if(snapshot!=INVALID_HANDLE_VALUE){PROCESSENTRY32W item={};item.dwSize=sizeof(item);
            if(Process32FirstW(snapshot,&item))do{if(item.th32ProcessID==pid){wcsncpy(text,item.szExeFile,MAX_PATH-1);break;}}while(Process32NextW(snapshot,&item));
            CloseHandle(snapshot);
        }
    }
    wchar_t* slash=wcsrchr(text,L'\\');return slash?slash+1:text;
}
static bool EligibleAutomaticName(const std::wstring& processName){
    const wchar_t* names[]={L"dwm.exe",L"DesktopOverlayHost.exe",L"DesktopOverlayHost64.exe",L"RTSS.exe",L"RTSSDeskLite.exe",L"SensorPanel.exe",L"AeroPanel.exe",L"PresentMon.exe",L"PresentMonLatency.exe"};
    for(auto name:names)if(!_wcsicmp(processName.c_str(),name))return false;
    return true;
}
static bool EligibleAutomatic(const FrameStream& stream){return EligibleAutomaticName(stream.name);}
static void TrackForeground(){
    DWORD pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    if(!pid||pid==GetCurrentProcessId()||pid==lastForeground)return;
    lastForeground=pid;foregroundName=ProcessName(pid);
}
static bool IsFrameSource(DWORD id){return id>=0x50&&id<=0x56;}
static bool DesktopForeground(){
    const wchar_t* names[]={L"explorer.exe",L"ShellExperienceHost.exe",L"StartMenuExperienceHost.exe",L"SearchHost.exe"};
    for(auto name:names)if(!_wcsicmp(foregroundName.c_str(),name))return true;
    return false;
}
static std::wstring FrameApiLabel(){
    auto found=streams.find(activeStream);
    if(found==streams.end()||GetTickCount64()-found->second.last>2500)return L"FPS";
    auto detected=DetectedApi(activeStream.first);if(!detected.empty())return detected;
    const auto& runtime=found->second.runtime;
    if(runtime==L"D3D9")return L"D3D9";
    if(runtime==L"DXGI")return L"DXGI";
    // Kernel-only presents cannot reliably identify a graphics API.
    return L"FPS";
}
static double FrameValue(DWORD id){
    if(!fpsProcess||frameTimes.empty()||GetTickCount64()-lastFrameTick>2500)return HUGE_VAL;
    if(id==0x50||id==0x51){ULONGLONG now=GetTickCount64();double recent=0;unsigned count=0;auto found=streams.find(activeStream);
        if(found!=streams.end())for(size_t i=0;i<found->second.recent.size();++i){
            const auto& f=found->second.recent[i];if(now-f.tick>1200)continue;
            const double interval=id==0x51?f.displayMs:f.ms;
            if(interval>0){recent+=interval;++count;}
        }
        if(!count&&id==0x51)return HUGE_VAL;
        if(!count){recent=frameTimes.back();count=1;}
        return id==0x50?1000.0*count/recent:recent/count;
    }
    if(id==0x53)return totalMs>0?1000.0*totalFrames/totalMs:HUGE_VAL;
    if(id==0x52)return 1000.0/ *std::max_element(frameTimes.begin(),frameTimes.end());
    if(id==0x54)return 1000.0/ *std::min_element(frameTimes.begin(),frameTimes.end());
    static std::vector<double> sorted;sorted.assign(frameTimes.begin(),frameTimes.end());
    size_t n=(size_t)ceil(sorted.size()*(id==0x55?0.01:0.001));if(!n)n=1;
    if(n<sorted.size())std::nth_element(sorted.begin(),sorted.begin()+n,sorted.end(),std::greater<double>());
    double sum=0;for(size_t i=0;i<n;++i)sum+=sorted[i];return 1000.0*n/sum;
}
static void SelectFrameStream(){
    ULONGLONG now=GetTickCount64();FrameKey best={0,""};int bestPriority=-1;size_t bestCount=0;
    DWORD pinned=fixedFpsTarget?fpsTarget:configuredTarget;
    const bool desktop=!pinned&&DesktopForeground();
    for(const auto& entry:streams){const auto& key=entry.first;const auto& value=entry.second;
        if(now-value.last>2500||value.recent.empty())continue;
        const bool raw=key.second.rfind("raw-present-",0)==0;
        if(raw&&key.first!=(pinned?pinned:lastForeground))continue;
        int priority=0;
        if(pinned){if(key.first!=pinned)continue;priority=10;}
        else if(desktop){
            if(key.first==lastForeground&&EligibleAutomatic(value))priority=5;
            else if(!_wcsicmp(value.name.c_str(),L"dwm.exe"))priority=4;
            else continue;
        }
        else {if(!EligibleAutomatic(value))continue;
            if(key.first==lastForeground)priority=5;
            else if(!foregroundName.empty()&&!_wcsicmp(foregroundName.c_str(),value.name.c_str()))priority=4;
            else if(key==activeStream)priority=2;
        }
        priority=priority*2+!raw;
        if(priority>bestPriority||(priority==bestPriority&&value.recent.size()>bestCount)){
            best=key;bestPriority=priority;bestCount=value.recent.size();
        }
    }
    if(!best.first){
        if(desktop||pinned){latency::reset();activeStream={};if(!fixedFpsTarget)fpsTarget=0;fpsTargetName.clear();frameTimes.clear();totalMs=0;totalFrames=0;lastFrameTick=0;}
        fpsStatus=pinned?L"FPS · 等待目标帧":L"FPS · 等待 3D 帧";return;
    }
    const auto& stream=streams[best];
    if(best!=activeStream){latency::reset();activeStream=best;fpsTarget=best.first;fpsTargetName=stream.name;
        frameTimes.clear();totalMs=0;totalFrames=0;
        for(size_t i=0;i<stream.recent.size();++i){const auto& f=stream.recent[i];frameTimes.push_back(f.ms);totalMs+=f.ms;++totalFrames;}
        lastFrameTick=stream.last;std::wstring log=L"FPS target selected: "+fpsTargetName+L" PID="+std::to_wstring(fpsTarget);Log(log.c_str());
    }
    fpsStatus=L"FPS: "+stream.name+L" · "+std::to_wstring(totalFrames)+L" frames";
}
static void StoreFrame(const FrameKey& key,FrameStream& stream,double ms,float displayMs=0){
    ULONGLONG tick=GetTickCount64();stream.last=tick;
    while(!stream.recent.empty()&&tick-stream.recent.front().tick>2000)stream.recent.pop_front();
    stream.recent.push_back({ms,tick,displayMs});
    if(key==activeStream){frameTimes.push_back(ms);if(frameTimes.size()>4096)frameTimes.pop_front();totalMs+=ms;++totalFrames;lastFrameTick=tick;}
}
static void ReadRawPresent(const std::string& line){
    constexpr std::string_view prefix="PRESENT,";
    if(std::string_view(line).substr(0,prefix.size())!=prefix)return;
    DWORD pid=0;
    const char* end=line.data()+line.size();
    const auto parsed=std::from_chars(line.data()+prefix.size(),end,pid);
    const DWORD pinned=fixedFpsTarget?fpsTarget:configuredTarget;
    if(parsed.ec!=std::errc{}||parsed.ptr==end||*parsed.ptr!=','||!pid||
        pid!=(pinned?pinned:lastForeground))return;
    if(!pinned&&(foregroundName.empty()||!EligibleAutomaticName(foregroundName)))return;

    unsigned event=0;unsigned long long chain=0;long long stamp=0;
    if(sscanf(parsed.ptr+1,"%u,%llu,%lld",&event,&chain,&stamp)!=3||
        !chain||stamp<=0||(event!=1&&event!=42&&event!=178))return;
    static std::map<FrameKey,long long> previous;
    if(previous.size()>=128)previous.clear();
    // Keep legacy and detailed events apart. Some runtimes emit both per call.
    FrameKey key={pid,"raw-present-"+std::to_string(event)+"-"+std::to_string(chain)};
    auto& last=previous[key];const auto delta=stamp-last;const auto old=last;last=stamp;
    static const long long frequency=[](){LARGE_INTEGER f={};QueryPerformanceFrequency(&f);return f.QuadPart;}();
    if(!old||!frequency||delta<=0||delta>=frequency*2)return;
    if(streams.size()>=128&&!streams.count(key))return;
    auto& stream=streams[key];
    if(stream.name.empty())stream.name=pid==lastForeground?foregroundName:ProcessName(pid);
    stream.runtime=event==1?L"D3D9":L"DXGI";
    StoreFrame(key,stream,1000.0*delta/frequency);
}
// Cache the column mapping once per PresentMon header.
static signed char frameSlots[64];
static int lastSlot=-1;
static void SetFrameSlots(){
    const int columns[]={pidColumn,msColumn,appColumn,chainColumn,runtimeColumn,displayColumn,droppedColumn};
    std::fill_n(frameSlots,64,-1);
    lastSlot=-1;
    for(int i=0;i<7;++i){
        if(columns[i]<0)continue;
        if(columns[i]>=64){lastSlot=-1;return;}
        frameSlots[columns[i]]=(signed char)i;
        lastSlot=std::max(lastSlot,columns[i]);
    }
}
static bool ReadPlainRow(std::string_view line,std::string_view (&fields)[7],const char*& tail){
    const char* p=line.data();
    const char* end=p+line.size();
    if(end>p&&end[-1]=='\r')--end;
    for(int i=0;i<=lastSlot;++i){
        const char* next=(const char*)memchr(p,',',end-p);
        if(!next){if(i!=lastSlot)return false;next=end;}
        int slot=frameSlots[i];
        if(slot>=0)fields[slot]=std::string_view(p,next-p);
        if(i==lastSlot){tail=next<end?next+1:end;return true;}
        p=next+1;
    }
    return false;
}
// Parse positive decimal milliseconds directly from the pipe. Six decimal
// places suffice for nanosecond resolution; still validate all trailing digits.
static double FrameNumber(std::string_view v){
    if(v.empty())return 0;
    const char* p=v.data();const char* end=p+v.size();
    unsigned whole=0,part=0,scale=1;
    while(p<end&&*p>='0'&&*p<='9'){
        whole=whole*10+(*p++-'0');if(whole>=10000)return 0;
    }
    if(p<end&&*p=='.'){
        ++p;
        while(p<end&&*p>='0'&&*p<='9'){
            if(scale<1000000){part=part*10+(*p-'0');scale*=10;}
            ++p;
        }
    }
    if(p==end)return whole+double(part)/scale;
    double x=0;auto r=std::from_chars(v.data(),end,x);
    return r.ec==std::errc{}&&r.ptr==end?x:0;
}
static void ParseFrameLine(std::string_view line){
    if(pidColumn<0){displayColumn=droppedColumn=-1;auto fields=CsvRow(line);for(size_t i=0;i<fields.size();++i){
        if(!_stricmp(fields[i].c_str(),"ProcessID"))pidColumn=(int)i;
        if(!_stricmp(fields[i].c_str(),"msBetweenPresents"))msColumn=(int)i;
        if(!_stricmp(fields[i].c_str(),"msBetweenDisplayChange"))displayColumn=(int)i;
        if(!_stricmp(fields[i].c_str(),"Dropped"))droppedColumn=(int)i;
        if(!_stricmp(fields[i].c_str(),"Application"))appColumn=(int)i;
        if(!_stricmp(fields[i].c_str(),"Runtime")||!_stricmp(fields[i].c_str(),"PresentRuntime"))runtimeColumn=(int)i;
        if(!_stricmp(fields[i].c_str(),"SwapChainAddress"))chainColumn=(int)i;
    }latency::schema(fields);SetFrameSlots();if(pidColumn>=0&&msColumn>=0)Log(L"PresentMon schema verified: ProcessID, msBetweenPresents, SwapChainAddress.");return;}
    if(msColumn<0)return;
    const int columns[]={pidColumn,msColumn,appColumn,chainColumn,runtimeColumn,displayColumn,droppedColumn};
    std::string_view fields[7];
    const char* tail=nullptr;
    if(lastSlot>=0&&line.find('"')==std::string_view::npos){
        if(!ReadPlainRow(line,fields,tail))return;


    }else{
        static std::string quoted[7];
        if(!ReadFrameColumns(line,columns,quoted))return;
        for(int i=0;i<7;i++)fields[i]=quoted[i];
    }
    if(fields[0].empty())return;
    DWORD pid=0;auto end=fields[0].data()+fields[0].size();
    auto parsed=std::from_chars(fields[0].data(),end,pid);
    if(parsed.ec!=std::errc{}||parsed.ptr!=end||!pid||pid==GetCurrentProcessId())return;
    const DWORD pinned=fixedFpsTarget?fpsTarget:configuredTarget;
    if(pinned&&pid!=pinned)return;
    double ms=FrameNumber(fields[1]);if(!(ms>0&&ms<10000&&isfinite(ms)))return;
    static FrameKey key;key.first=pid;if(key.second!=fields[3])key.second=fields[3];
    FrameStream* target=nullptr;
    if(streams.size()<128)target=&streams[key];
    else{
        auto found=streams.find(key);
        if(found==streams.end())return;
        target=&found->second;
    }
    auto& stream=*target;
    if(runtimeColumn>=0){
        const wchar_t* runtime=fields[4]=="DXGI"?L"DXGI":fields[4]=="D3D9"?L"D3D9":L"";
        if(stream.runtime!=runtime)stream.runtime=runtime;
    }
    if(stream.name.empty()){if(!fields[2].empty())stream.name=Wide(fields[2].data(),fields[2].size());
        if(stream.name.empty()||stream.name==L"<unknown>")stream.name=ProcessName(pid);
        size_t slash=stream.name.find_last_of(L"\\/");if(slash!=std::wstring::npos)stream.name.erase(0,slash+1);
        if(stream.name.empty())stream.name=L"PID "+std::to_wstring(pid);
    }
    float displayMs=0;
    if(displayColumn>=0&&(droppedColumn<0||fields[6]=="0")){
        const float value=(float)FrameNumber(fields[5]); if(value>0&&value<10000)displayMs=value;
    }
    StoreFrame(key,stream,ms,displayMs);
    if(latency::last>=0&&key==activeStream){
        // Only PC latency requested. Resume after the last frame column.
        if(tail && latency::mask==latency::bit(latency::PC) && latency::last>lastSlot){
            const char* limit=line.data()+line.size();
            if(limit>tail && limit[-1]=='\r')--limit;
            for(int i=lastSlot+1;i<latency::last;i++){
                tail=(const char*)memchr(tail,',',limit-tail);
                if(!tail)return;
                ++tail;
            }
            const char* stop=(const char*)memchr(tail,',',limit-tail);
            if(!stop)stop=limit;
            float value;
            auto result=std::from_chars(tail,stop,value);
            if(result.ec==std::errc{} && result.ptr==stop)latency::put(latency::PC,value,stream.last);
        }else latency::sample(line,stream.last,(float)ms,droppedColumn>=0&&fields[6]!="0");
    }
}
// Also release retained buffers after a failed collector, even when no process remains.
static void ReleaseFrameBuffers(){
    std::deque<double>().swap(frameTimes);streams.clear();activeStream={0,""};
    std::string().swap(csvPending);std::string().swap(errorPending);
}
static void ReadFrames(){
    ReadApi();
    if(!fpsProcess){if(!captureEnabled)fpsStatus=L"FPS · 已关闭";return;}
    DWORD available=0;char buffer[16384];
    for(int n=0;n<64&&PeekNamedPipe(fpsPipe,NULL,0,NULL,&available,NULL)&&available;++n){
        DWORD got=0;if(!ReadFile(fpsPipe,buffer,std::min<DWORD>(available,sizeof(buffer)),&got,NULL)||!got)break;
        std::string_view chunk(buffer,got);
        size_t end;
        while((end=chunk.find('\n'))!=std::string_view::npos){
            if(csvPending.empty())ParseFrameLine(chunk.substr(0,end));
            else{
                csvPending.append(chunk.data(),end);
                ParseFrameLine(csvPending);
                csvPending.clear();
            }
            chunk.remove_prefix(end+1);
        }
        csvPending.append(chunk.data(),chunk.size());
        if(csvPending.size()>65536)csvPending.clear();
    }
    if(fpsErrorPipe)for(int n=0;n<8&&PeekNamedPipe(fpsErrorPipe,NULL,0,NULL,&available,NULL)&&available;++n){
        DWORD got=0;if(!ReadFile(fpsErrorPipe,buffer,std::min<DWORD>(available,sizeof(buffer)),&got,NULL)||!got)break;
        errorPending.append(buffer,got);size_t end;
        while((end=errorPending.find('\n'))!=std::string::npos){std::string line=errorPending.substr(0,end);errorPending.erase(0,end+1);
            if(!line.empty()){lastCaptureError=line.substr(0,400);std::wstring message=L"PresentMon: "+Wide(line.c_str(),std::min<size_t>(line.size(),500));Log(message.c_str());}}
        if(errorPending.size()>4096)errorPending.clear();
    }
    ULONGLONG now=GetTickCount64();for(auto it=streams.begin();it!=streams.end();)if(now-it->second.last>10000)it=streams.erase(it);else ++it;
    SelectFrameStream();DWORD code=0;
    if(pidColumn<0&&now-lastFrameTick>2500&&now-captureStarted>8000){
        fpsStatus=L"FPS · 暂无帧数据";
        if(!captureSilenceLogged){
            captureSilenceLogged=true;
            Log((L"PresentMon running without a CSV header; foreground="+foregroundName+
                 L" PID="+std::to_wstring(lastForeground)).c_str());
        }
    }
    if(GetExitCodeProcess(fpsProcess,&code)&&code!=STILL_ACTIVE){
        CloseHandle(fpsProcess);fpsProcess=NULL;if(fpsPipe)CloseHandle(fpsPipe);fpsPipe=NULL;
        if(fpsErrorPipe)CloseHandle(fpsErrorPipe);fpsErrorPipe=NULL;if(fpsJob)CloseHandle(fpsJob);fpsJob=NULL;
        fpsStatus=L"FPS 采集器退出，代码 "+std::to_wstring(code);
        if(!lastCaptureError.empty())fpsStatus+=L"："+Wide(lastCaptureError.c_str(),lastCaptureError.size());Log(fpsStatus.c_str());
        ReleaseFrameBuffers();
    }
}
static std::wstring PresentMonPath(){return std::wstring(folder)+(runningOptions?L"\\runtime\\PresentMonLatency.exe":L"\\runtime\\PresentMon.exe");}
static std::wstring SessionName(){return L"AeroPanel-"+std::to_wstring(GetCurrentProcessId());}
static void StopFrames(){
    latency::rawMode(panel,0);latency::reset();
    StopApi();
    if(presentSessionPending){
        struct TraceStopBuffer {
            EVENT_TRACE_PROPERTIES properties;
            wchar_t loggerName[1024], logFileName[1024];
        } buffer={};
        buffer.properties.Wnode.BufferSize=sizeof(buffer);
        buffer.properties.LoggerNameOffset=offsetof(TraceStopBuffer,loggerName);
        buffer.properties.LogFileNameOffset=offsetof(TraceStopBuffer,logFileName);
        const auto session=SessionName();
        const ULONG result=ControlTraceW(0,session.c_str(),&buffer.properties,EVENT_TRACE_CONTROL_STOP);
        presentSessionPending=result!=ERROR_SUCCESS&&result!=ERROR_MORE_DATA&&result!=ERROR_WMI_INSTANCE_NOT_FOUND;
        if(presentSessionPending)Log((L"PresentMon ETW session stop failed: "+session+
            L" Windows error "+std::to_wstring(result)).c_str());
    }
    if(!fpsProcess){ReleaseFrameBuffers();return;}
    if(WaitForSingleObject(fpsProcess,3000)==WAIT_TIMEOUT)TerminateProcess(fpsProcess,0);
    CloseHandle(fpsProcess);fpsProcess=NULL;if(fpsPipe)CloseHandle(fpsPipe);fpsPipe=NULL;
    if(fpsErrorPipe)CloseHandle(fpsErrorPipe);fpsErrorPipe=NULL;if(fpsJob)CloseHandle(fpsJob);fpsJob=NULL;
    ReleaseFrameBuffers();fpsStatus=L"FPS · 已关闭";
}
static void StartFrames(){
    unsigned requested=latency::options();
    if(fpsProcess&&(runningFilter!=(fixedFpsTarget?fpsTarget:configuredTarget)||requested!=runningOptions||!latency::wantFrames))StopFrames();
    latency::rawMode(panel,latency::mask&latency::raw);
    if(fpsProcess||!latency::wantFrames)return;
    runningOptions=requested;
    if(!EnsureCaptureRuntime(requested!=0)){fpsStatus=L"FPS：内嵌采集器释放失败，请检查目录写权限";return;}
    if(GetFileAttributesW(PresentMonPath().c_str())==INVALID_FILE_ATTRIBUTES){fpsStatus=L"FPS：同目录缺少 PresentMon.exe";return;}
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};HANDLE writePipe=NULL,errorWrite=NULL;
    if(!CreatePipe(&fpsPipe,&writePipe,&sa,65536)){fpsStatus=L"FPS：无法创建采集管道";return;}
    if(!CreatePipe(&fpsErrorPipe,&errorWrite,&sa,8192)){CloseHandle(fpsPipe);CloseHandle(writePipe);fpsPipe=NULL;return;}
    SetHandleInformation(fpsPipe,HANDLE_FLAG_INHERIT,0);SetHandleInformation(fpsErrorPipe,HANDLE_FLAG_INHERIT,0);
    HANDLE input=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,NULL);
    // Keep display tracking: Delta Force emits Runtime=Other kernel presents,
    // which disappear with --no_track_display (verified with the actual game).
    std::wstring command=L"\""+PresentMonPath()+L"\" --output_stdout --no_console_stats --set_circular_buffer_size 1024"+latency::args()+L" --stop_existing_session --session_name "+SessionName();
    DWORD filter=fixedFpsTarget?fpsTarget:configuredTarget;
    runningFilter=filter;
    if(filter)command+=L" --process_id "+std::to_wstring(filter);
    STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi={};si.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
    si.hStdOutput=writePipe;si.hStdError=errorWrite;si.hStdInput=input;
    BOOL ok=CreateProcessW(PresentMonPath().c_str(),&command[0],NULL,NULL,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED,NULL,folder,&si,&pi);
    CloseHandle(writePipe);CloseHandle(errorWrite);if(input!=INVALID_HANDLE_VALUE)CloseHandle(input);
    if(!ok){CloseHandle(fpsPipe);CloseHandle(fpsErrorPipe);fpsPipe=fpsErrorPipe=NULL;fpsStatus=L"FPS：无法启动采集器";return;}
    fpsJob=CreateJobObjectW(NULL,NULL);if(fpsJob){JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit={};limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(fpsJob,JobObjectExtendedLimitInformation,&limit,sizeof(limit));AssignProcessToJobObject(fpsJob,pi.hProcess);}
    captureSilenceLogged=false;presentSessionPending=true;
    fpsProcess=pi.hProcess;ResumeThread(pi.hThread);CloseHandle(pi.hThread);
    csvPending.clear();errorPending.clear();lastCaptureError.clear();pidColumn=msColumn=appColumn=chainColumn=runtimeColumn=displayColumn=droppedColumn=-1;
    frameTimes.clear();streams.clear();activeStream={0,""};totalMs=0;totalFrames=0;lastFrameTick=0;captureStarted=GetTickCount64();fpsStatus=L"FPS · 等待帧";
    StartApi();
    Log(L"Independent PresentMon capture started.");
}
