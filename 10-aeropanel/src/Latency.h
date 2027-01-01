#pragma once
// PresentMon 2.6.1 default schema. Only consume fields for checked metrics.
namespace latency {
enum Metric {SimInterval,Present,Render,Until,PC,CPUFrame,Busy,Wait,GpuStart,GpuTime,GpuBusy,GpuWait,
 Error,Flip,Input,Click,Instrumented,Display,DisplayWait,AfterPresent,Mean,P95,P99,Jitter,Mouse,Keyboard,Outstanding,Count};
constexpr DWORD first=0xB100;
constexpr unsigned bit(int n){return 1u<<n;}
constexpr unsigned stats=bit(Mean)|bit(P95)|bit(P99)|bit(Jitter);
constexpr unsigned gpu=bit(GpuStart)|bit(GpuTime)|bit(GpuBusy)|bit(GpuWait)|bit(AfterPresent);
constexpr unsigned raw=bit(Mouse)|bit(Keyboard);
constexpr unsigned input=bit(Input)|bit(Click);
constexpr unsigned app=bit(Instrumented)|bit(SimInterval);
static constexpr const char* names[]={
 "MsBetweenSimulationStart","MsInPresentAPI","MsRenderPresentLatency","MsUntilDisplayed","MsPCLatency",
 "MsBetweenAppStart","MsCPUBusy","MsCPUWait","MsGPULatency","MsGPUTime","MsGPUBusy","MsGPUWait",
 "MsAnimationError","MsFlipDelay","MsAllInputToPhotonLatency","MsClickToPhotonLatency","MsInstrumentedLatency"};
static constexpr const wchar_t* labels[]={
 L"Sim Interval",L"Present API",L"Present → Render",L"Present → Display",L"PC Latency",
 L"CPU Frame Time",L"CPU Busy",L"CPU Wait",L"GPU Start Latency",L"GPU Time",L"GPU Busy",L"GPU Wait",
 L"Animation Error",L"Flip Delay",L"Input → Display",L"Click → Display",L"Marker → Display",
 L"Display Latency Est.",L"Render → Display Est.",L"Present → GPU Est.",
 L"Display Est. Avg",L"Display Est. P95",L"Display Est. P99",L"Display Est. SD",
 L"Mouse Interval",L"Key Interval",L"Pending Frames Est."};
static_assert(sizeof(labels)/sizeof(*labels)==Count&&sizeof(names)/sizeof(*names)==Display);
static unsigned mask=0,needed=0;
static bool wantFrames=true;
static std::vector<std::string> cachedHeader;
static void schema(const std::vector<std::string>& fields);
static int slots[64];
static int last=-1;
static float latest[Count];
static ULONGLONG updated[Count];
static float window[256];
static unsigned pos=0,n=0;
static bool dirty=false;
static float remaining[32];
static unsigned pending=0;
static void reset(){
    pending=0;updated[Outstanding]=0;n=pos=0;dirty=false;std::fill_n(updated,Mouse,0);
}
static void configure(unsigned selected){
    mask=selected;needed=mask;
    if(mask&bit(Outstanding))needed|=bit(Until);
    if(mask&stats)needed|=bit(Display);
    if(needed&bit(Display))needed|=bit(Busy)|bit(Until);
    if(mask&bit(DisplayWait))needed|=bit(Render)|bit(Until);
    if(mask&bit(AfterPresent))needed|=bit(Busy)|bit(GpuStart);
    reset();schema(cachedHeader);
}
static void schema(const std::vector<std::string>& fields){
    if(&fields!=&cachedHeader)cachedHeader=fields;
    last=-1;std::fill_n(slots,64,-1);
    for(int i=0;i<Display;i++)if(needed&bit(i))
        for(int j=0;j<(int)fields.size()&&j<64;j++)if(!_stricmp(fields[j].c_str(),names[i])||
            (i==Render&&!_stricmp(fields[j].c_str(),"msUntilRenderComplete"))){
            slots[j]=i;last=std::max(last,j);break;
        }
}
static void put(int id,float value,ULONGLONG now){
    if(!isfinite(value)||fabs(value)>=10000||(value<0&&id!=Error))return;
    latest[id]=value;updated[id]=now;
}
static void sample(std::string_view line,ULONGLONG now,float interval=0,bool dropped=false){
    if(last<0)return;
    float f[Display];std::fill_n(f,Display,NAN);
    const char* p=line.data();const char* end=p+line.size();
    if(end>p&&end[-1]=='\r')--end;
    for(int i=0;i<=last;i++){
        const char* q=p;
        if(p<end&&*p=='"'){
            ++q;while(q<end){if(*q++=='"'){if(q<end&&*q=='"'){++q;continue;}break;}}
            if(q<end&&*q!=',')return;
        }else{q=(const char*)memchr(p,',',end-p);if(!q)q=end;}
        int k=slots[i];
        if(k>=0&&q>p){
            auto a=p,b=q;if(*a=='"'&&b-a>=2){++a;--b;}
            float v=0;auto r=std::from_chars(a,b,v);
            if(r.ec==std::errc{}&&r.ptr==b&&isfinite(v)&&fabs(v)<10000&&(v>=0||k==Error))f[k]=v;
        }
        if(q==end){if(i<last)return;break;}p=q+1;
    }
    if(dropped)f[Until]=NAN;
    for(int i=0;i<Display;i++)if(mask&bit(i))put(i,f[i],now);
    if((mask&bit(Outstanding))&&interval>0){
        unsigned count=0;
        for(unsigned j=0;j<pending;j++)if(remaining[j]>interval)remaining[count++]=remaining[j]-interval;
        pending=count;
        if(isfinite(f[Until])){
            if(pending<32){
                put(Outstanding,(float)pending,now);
                if(f[Until]>0)remaining[pending++]=f[Until];
            }else updated[Outstanding]=0;
        }
    }
    if(needed&bit(Display)){
        const float d=f[Busy]+f[Until];
        if(isfinite(d)&&d>0&&d<10000){
            if(updated[Display]&&now-updated[Display]>2500){n=pos=0;std::fill_n(updated+Mean,4,0);}
            put(Display,d,now);
            if(mask&stats){window[pos++%256]=d;n=std::min(n+1,256u);dirty=true;}
        }
    }
    if(mask&bit(DisplayWait))put(DisplayWait,f[Until]-f[Render],now);
    // Not driver queue depth. Work that began before Present has no post-Present wait.
    if(mask&bit(AfterPresent)&&isfinite(f[GpuStart])&&isfinite(f[Busy]))
        put(AfterPresent,std::max(0.f,f[GpuStart]-f[Busy]),now);
}
static float value(int i,ULONGLONG now){
    if((stats&bit(i))&&dirty&&n){
        double sum=0,sq=0;
        for(unsigned j=0;j<n;j++){double x=window[j];sum+=x;sq+=x*x;}
        const double avg=sum/n;auto t=updated[Display];
        put(Mean,(float)avg,t);if(n>=2)put(Jitter,(float)sqrt(std::max(0.,sq/n-avg*avg)),t);
        if(mask&(bit(P95)|bit(P99))){
            float copy[256];std::copy_n(window,n,copy);std::sort(copy,copy+n);
            if(n>=20)put(P95,copy[(95*n-1)/100],t);
            if(n>=100)put(P99,copy[(99*n-1)/100],t);
        }
        dirty=false;
    }
    return updated[i]&&now-updated[i]<=2500?latest[i]:NAN;
}
static unsigned options(){
    unsigned m=mask&~raw;
    if(!(m&~(bit(Present)|bit(Render)|bit(Until)|bit(DisplayWait)|bit(Outstanding))))return 0;
    return (m?1u:0u)|(m&gpu?2u:0u)|(m&input?4u:0u)|(m&app?8u:0u)|(m&bit(PC)?16u:0u);
}
static std::wstring args(){
    unsigned flags=options();
    std::wstring s=flags?L"":L" --v1_metrics";
    if(!(flags&2))s+=L" --no_track_gpu";
    if(!(flags&4))s+=L" --no_track_input";
    if(flags&8)s+=L" --track_app_timing";
    if(flags&16)s+=L" --track_pc_latency";
    return s;
}
struct Interval{LONGLONG start=0,prev=0;unsigned count=0;};
static Interval events[2];
static unsigned registered=0;
static void rawMode(HWND h,unsigned requested){
    for(int j=0;j<2;j++){
        unsigned b=bit(Mouse+j);if(!((registered^requested)&b))continue;
        bool on=(requested&b)!=0;
        RAWINPUTDEVICE d={1,(USHORT)(j?6:2),(DWORD)(on?RIDEV_INPUTSINK:RIDEV_REMOVE),on?h:nullptr};
        if(RegisterRawInputDevices(&d,1,sizeof(d)))registered^=b;
        else Log(L"Input interval registration failed");
        events[j]={};updated[Mouse+j]=0;
    }
}
static void event(LPARAM l){
    RAWINPUTHEADER header{};UINT size=sizeof(header);
    if(GetRawInputData((HRAWINPUT)l,RID_HEADER,&header,&size,sizeof(header))!=sizeof(header)||header.dwType>1)return;
    int j=header.dwType;
    if(!(registered&bit(Mouse+j)))return;
    static const LONGLONG hz=[](){LARGE_INTEGER v;QueryPerformanceFrequency(&v);return v.QuadPart;}();
    LARGE_INTEGER q;QueryPerformanceCounter(&q);auto& e=events[j];
    if(!e.prev||q.QuadPart-e.prev>hz*2)e={q.QuadPart,q.QuadPart,0};
    else{
        ++e.count;e.prev=q.QuadPart;
        if(j||e.prev-e.start>=hz/8){
            put(Mouse+j,float(1000.*(e.prev-e.start)/hz/e.count),GetTickCount64());
            e.start=e.prev;e.count=0;
        }
    }
}
}
