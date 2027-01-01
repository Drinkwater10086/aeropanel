#pragma once
#include "ApiNames.h"
struct ApiChannel {HANDLE process=NULL,pipe=NULL,stop=NULL;DWORD childPid=0;std::string pending;};
static ApiChannel apiCollector,apiBroker;
static bool traceWanted=false,traceSent=false,traceFailed=false;
static void StartApiChannel(ApiChannel& channel,bool broker,bool elevate=true);
static bool apiAdmin=false,cpuVoltageEnabled=false;
static int hardwareModeSent=0;
static bool voltageSelected=true;
struct WorkerRetry {
    ULONGLONG until=0;
    unsigned delay=5;
    void fail(ULONGLONG now){
        until=now+delay*1000;
        delay=std::min(120u,delay*2);
    }
    bool ready(int mode,ULONGLONG now)const{return !mode||now>=until;}
};
static WorkerRetry workerRetry;
static bool sourceScan=false,sourceReady=false;
static std::wstring sourceKeys[]={L"Adapter",L"CpuVoltage",L"GpuVoltage"};
static std::wstring choices[3],cpuRail,gpuRail;
using SourceList=std::vector<std::pair<std::wstring,std::wstring>>;
static SourceList sourcesUI[3];
static void SourceLine(const std::string& line){
    auto a=line.find(',',4),b=line.find(',',a+1);
    if(a==std::string::npos||b==std::string::npos)return;
    auto kind=line.substr(4,a-4);
    if(kind=="BEGIN"){for(auto& items:sourcesUI)items.clear();sourceReady=false;cpuRail.clear();gpuRail.clear();return;}
    if(kind=="END"){sourceReady=line.substr(b+1)=="full";return;}
    int n=MultiByteToWideChar(CP_UTF8,0,line.data()+b+1,line.size()-b-1,NULL,0);
    std::wstring label(n,0);
    if(n)MultiByteToWideChar(CP_UTF8,0,line.data()+b+1,line.size()-b-1,label.data(),n);
    if(kind=="CPU"){cpuRail=label;return;}
    if(kind=="GPU"){gpuRail=label;return;}
    int i=kind=="A"?0:kind=="C"?1:kind=="G"?2:-1;
    if(i>=0&&sourcesUI[i].size()<128)sourcesUI[i].push_back({Wide(line.data()+a+1,b-a-1),label});
}
static bool afterburnerReady=false;
static unsigned pendingHardware=0;
static int HardwareMode(bool scan,bool visible,unsigned missing,bool voltage){
    if(scan)return 1;
    if(!visible)return 0;
    if(!missing)return voltage?2:0;
    if(!(missing&255u))return 4;
    if(!(missing&~255u)&&!voltage)return 3;
    return 1;
}
struct MissingGpuProbe {
    unsigned mask=0,empty=0;
    ULONGLONG retry=0;
    void reset(unsigned request=0){mask=request;empty=0;retry=0;}
    void observe(const float* values,ULONGLONG now){
        if(!mask||retry)return;
        for(unsigned i=0;i<8;i++)if((mask&(1u<<i))&&isfinite(values[i])){
            empty=0;return;
        }
        if(++empty>=6)retry=now+180000;
    }
    bool pause(unsigned request,ULONGLONG now){
        if(mask!=request||(retry&&now>=retry))reset(request);
        return retry!=0;
    }
};
static MissingGpuProbe gpuProbe;
static ULONGLONG voltageReceived=0;
static constexpr size_t hardwareFieldCount=14;
static float hardwareValues[hardwareFieldCount];
struct ApiEvidence {ULONGLONG created;unsigned mask;};
static std::map<DWORD,ApiEvidence> apiEvidence;
static void SaveApiEvidence(DWORD pid,const ApiEvidence& item){
 std::wstring value=std::to_wstring(item.created)+L","+std::to_wstring(item.mask);
 WritePrivateProfileStringW(L"APICache",std::to_wstring(pid).c_str(),value.c_str(),iniPath);
}
static void LoadApiEvidence(){
 wchar_t data[16384]={};GetPrivateProfileSectionW(L"APICache",data,16384,iniPath);
 apiEvidence.clear();
 for(const wchar_t* line=data;*line;line+=wcslen(line)+1){DWORD pid=0;unsigned long long created=0;unsigned mask=0;
  if(swscanf(line,L"%lu=%llu,%u",&pid,&created,&mask)==3&&pid&&created&&mask&&!(mask&~127u)&&
    apiidentity::ProcessIdentity(pid)==created&&apiEvidence.size()<256)apiEvidence[pid]={created,mask};
 }
 WritePrivateProfileStringW(L"APICache",NULL,NULL,iniPath);
 for(const auto& item:apiEvidence)SaveApiEvidence(item.first,item.second);
}
static bool EnsureApiRuntime(){
 HRSRC resource=FindResourceW(NULL,MAKEINTRESOURCEW(301),RT_RCDATA);if(!resource)return false;
 DWORD size=SizeofResource(NULL,resource);const BYTE* payload=(const BYTE*)LockResource(LoadResource(NULL,resource));if(!size||!payload)return false;
 std::wstring dir=std::wstring(folder)+L"\\runtime",path=dir+L"\\ApiProbe.exe";
 HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
 if(file!=INVALID_HANDLE_VALUE){LARGE_INTEGER length;bool ok=GetFileSizeEx(file,&length)&&length.QuadPart==size;
  BYTE buffer[16384];DWORD offset=0;while(ok&&offset<size){DWORD got=0,amount=std::min<DWORD>(sizeof(buffer),size-offset);
   ok=ReadFile(file,buffer,amount,&got,NULL)&&got==amount&&!memcmp(buffer,payload+offset,amount);offset+=got;}
  CloseHandle(file);if(ok)return true;}
 if(!CreateDirectoryW(dir.c_str(),NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
 std::wstring temp=path+L".tmp";file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,NULL,CREATE_ALWAYS,0,NULL);if(file==INVALID_HANDLE_VALUE)return false;
 DWORD written=0;bool ok=WriteFile(file,payload,size,&written,NULL)&&written==size&&FlushFileBuffers(file);CloseHandle(file);
 if(ok)ok=MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;if(!ok)DeleteFileW(temp.c_str());return ok;
}
static bool ConnectedApi(const ApiChannel& channel){
 DWORD client=0;return channel.pipe&&GetNamedPipeClientProcessId(channel.pipe,&client)&&client==channel.childPid;
}
static void ReadRawPresent(const std::string& line);
static void ReadApiChannel(ApiChannel& channel){
 if(!ConnectedApi(channel))return;DWORD available=0;char buffer[4096];
 std::string line;
 for(int i=0;i<8&&PeekNamedPipe(channel.pipe,NULL,0,NULL,&available,NULL)&&available;++i){DWORD got=0;
  if(!ReadFile(channel.pipe,buffer,std::min<DWORD>(available,sizeof(buffer)),&got,NULL)||!got)break;
  channel.pending.append(buffer,got);size_t start=0,end;
  while((end=channel.pending.find('\n',start))!=std::string::npos){
   line.assign(channel.pending,start,end-start);start=end+1;
   if(line.rfind("PRESENT,",0)==0){ReadRawPresent(line);continue;}
   DWORD pid=0;unsigned long long created=0;unsigned mask=0;
   if(sscanf(line.c_str(),"API,%lu,%llu,%u",&pid,&created,&mask)==3&&pid&&created&&mask&&!(mask&~127u)){
    if(apiidentity::ProcessIdentity(pid)!=created)continue;
    if(apiEvidence.size()>=256)for(auto it=apiEvidence.begin();it!=apiEvidence.end();) {if(apiidentity::ProcessIdentity(it->first)!=it->second.created)it=apiEvidence.erase(it);else ++it;}
    if(apiEvidence.size()<256||apiEvidence.count(pid)){auto& item=apiEvidence[pid];if(item.created!=created)item={created,0};
     unsigned previous=item.mask;item.mask|=mask;if(previous!=item.mask){SaveApiEvidence(pid,item);
      std::wstring message=L"Graphics API identified: "+apiidentity::Names(item.mask)+L" PID="+std::to_wstring(pid);Log(message.c_str());}}
   }else if(&channel==&apiCollector&&line.rfind("STACK,",0)==0&&line.size()<4096&&apiAdmin&&ConnectedApi(apiBroker)){
    line+='\n';DWORD written=0;WriteFile(apiBroker.pipe,line.data(),(DWORD)line.size(),&written,NULL);
   }else if(&channel==&apiBroker&&line.rfind("SRC,",0)==0){SourceLine(line);
   }else if(&channel==&apiBroker&&line.rfind("HW,",0)==0){
    float values[hardwareFieldCount];
    const char* field=line.c_str()+3;
    size_t count=0,valid=0;
    while(count<hardwareFieldCount){
     char* end=nullptr;
     const float value=strtof(field,&end);
     if(end==field||*end!=(count+1<hardwareFieldCount?',':'\0'))break;
     values[count++]=value;
     if(isfinite(value))++valid;
     if(!*end)break;
     field=end+1;
    }
    if(count==hardwareFieldCount){
     if(!voltageReceived)Log((L"LibreHardwareMonitor hardware fields received: "+std::to_wstring(valid)+L"/14").c_str());
     memcpy(hardwareValues,values,sizeof(values));
     voltageReceived=GetTickCount64();
     workerRetry={};
     if(!sourceScan&&(hardwareModeSent==1||hardwareModeSent==3))gpuProbe.observe(values,voltageReceived);
    }
   }else if(&channel==&apiBroker&&line=="HWERROR"){
     hardwareModeSent=0;
     voltageReceived=0;
     workerRetry.fail(GetTickCount64());
     Log(L"LibreHardwareMonitor hardware worker unavailable. Retry scheduled.");
   }
   else if(line=="ELEVATED,1")Log(L"Graphics API broker elevation verified.");
   else if(&channel==&apiBroker&&line=="TRACE_READY,0"){traceFailed=true;Log(L"Combined API trace unavailable; starting ordinary fallback.");}
   else if(line.rfind("PROVIDER,",0)==0){std::wstring message=L"API trace "+Wide(line.c_str(),line.size());Log(message.c_str());}
   else if(line=="READY,0")Log(L"Graphics API detection unavailable; retaining present-runtime fallback.");
  }
  if(start)channel.pending.erase(0,start);
  if(channel.pending.size()>8192)channel.pending.clear();
 }
}
static void ReadApi(){
 ReadApiChannel(apiCollector);ReadApiChannel(apiBroker);
 const bool combine=traceWanted&&apiAdmin&&apiBroker.process&&!traceFailed;
 if(combine!=traceSent&&ConnectedApi(apiBroker)){
    const char* trace=combine?"TRACE,1\n":"TRACE,0\n";
    DWORD written=0;
    if(WriteFile(apiBroker.pipe,trace,8,&written,NULL)&&written==8)traceSent=combine;
 }
 if(traceWanted&&!combine&&!apiCollector.process)StartApiChannel(apiCollector,false);
 const int mode=HardwareMode(sourceScan,panelVisible,pendingHardware,cpuVoltageEnabled&&voltageSelected);
 if(mode!=hardwareModeSent)voltageReceived=0;
 if(mode!=hardwareModeSent&&workerRetry.ready(mode,GetTickCount64())&&ConnectedApi(apiBroker)){
    const char* command=mode==4?"HARDWARE,4\n":mode==3?"HARDWARE,3\n":mode==2?"HARDWARE,2\n":mode==1?"HARDWARE,1\n":"HARDWARE,0\n";
    DWORD written=0;
    if(WriteFile(apiBroker.pipe,command,11,&written,NULL)&&written==11)
        hardwareModeSent=mode;
 }
}
static std::wstring DetectedApi(DWORD pid){
 auto found=apiEvidence.find(pid);if(found==apiEvidence.end())return L"";
 if(apiidentity::ProcessIdentity(pid)!=found->second.created){apiEvidence.erase(found);return L"";}
 return apiidentity::Names(found->second.mask);
}
static void StopApiChannel(ApiChannel& channel){
 if(channel.stop)SetEvent(channel.stop);
 if(channel.process){if(WaitForSingleObject(channel.process,5000)==WAIT_TIMEOUT)Log(L"API worker still completing cleanup.");CloseHandle(channel.process);}
 if(channel.stop)CloseHandle(channel.stop);if(channel.pipe)CloseHandle(channel.pipe);channel={};
}
static void StopApi(){traceWanted=false;StopApiChannel(apiCollector);apiEvidence.clear();}
static void StartApiChannel(ApiChannel& channel,bool broker,bool elevate){
 GUID guid;if(FAILED(CoCreateGuid(&guid)))return;wchar_t unique[48];StringFromGUID2(guid,unique,48);
 std::wstring pipeName=L"\\\\.\\pipe\\AeroPanel-API-"+std::wstring(unique),stopName=L"Local\\AeroPanel-API-Stop-"+std::wstring(unique);
 channel.pipe=CreateNamedPipeW(pipeName.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
  PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,1,16384,16384,0,NULL);
 if(channel.pipe==INVALID_HANDLE_VALUE){channel.pipe=NULL;return;}
 ConnectNamedPipe(channel.pipe,NULL);channel.stop=CreateEventW(NULL,TRUE,FALSE,stopName.c_str());if(!channel.stop){StopApiChannel(channel);return;}
 std::wstring path=std::wstring(folder)+L"\\runtime\\ApiProbe.exe";
 std::wstring parameters=(broker?L"--broker ":L"--pipe ")+std::to_wstring(GetCurrentProcessId())+L" \""+pipeName+L"\" \""+stopName+L"\"";
 if(broker&&elevate){SHELLEXECUTEINFOW info={sizeof(info)};info.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;info.lpVerb=L"runas";
  info.lpFile=path.c_str();info.lpParameters=parameters.c_str();info.lpDirectory=folder;info.nShow=SW_HIDE;
  if(ShellExecuteExW(&info)&&info.hProcess){channel.process=info.hProcess;channel.childPid=GetProcessId(channel.process);}
 }else{std::wstring command=L"\""+path+L"\" "+parameters;STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi={};
  if(CreateProcessW(path.c_str(),&command[0],NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,folder,&si,&pi)){
   channel.process=pi.hProcess;channel.childPid=pi.dwProcessId;CloseHandle(pi.hThread);}}
 if(!channel.process)StopApiChannel(channel);
}
static void StartHardware(){
 if(!apiBroker.process&&EnsureApiRuntime())StartApiChannel(apiBroker,true);
}
static void StartApi(){
 if(traceWanted||!EnsureApiRuntime())return;
 LoadApiEvidence();traceFailed=false;traceWanted=true;
 if(!apiAdmin||!apiBroker.process)StartApiChannel(apiCollector,false);
 Log(apiAdmin&&apiBroker.process?L"Graphics API collector uses the combined broker.":L"Graphics API collector started.");
}
