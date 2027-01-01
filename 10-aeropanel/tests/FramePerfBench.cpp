// Standalone synthetic replay benchmark. Compile with the same Zig target and
// libraries as SuiteTests.cpp. Arguments: stream count (1..128), rounds.
// Run each variant in a fresh process, alternating order across repetitions.
// Private bytes are commit deltas from immediately before the first frame;
// CPU time covers only the replay, not process startup or the initial fill.
// This does not measure PresentMon, the hardware helper, or real game overhead.
#define AERO_EMBED_TEST_ENGINE
#define wWinMain BenchEntryNotUsed
#include "../src/AeroPanel.cpp"
#undef wWinMain
static double cpuMs(){FILETIME c,e,k,u;GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&u);ULARGE_INTEGER a,b;a.LowPart=k.dwLowDateTime;a.HighPart=k.dwHighDateTime;b.LowPart=u.dwLowDateTime;b.HighPart=u.dwHighDateTime;return double(a.QuadPart+b.QuadPart)/10000.;}
static size_t privateBytes(){PROCESS_MEMORY_COUNTERS_EX c={};c.cb=sizeof(c);GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&c,sizeof(c));return c.PrivateUsage;}
int wmain(int argc,wchar_t**argv){
    const int count=argc>1?_wtoi(argv[1]):128;const int rounds=argc>2?_wtoi(argv[2]):10000;
    if(count<1||count>128||rounds<1)return 2;
    std::vector<std::string> rows;for(int i=0;i<count;++i)rows.push_back("game.exe,"+std::to_string(30000+i)+",0xabc,DXGI,4.166667,4.166667,0");
    activeStream={30000,"0xabc"};fpsProcess=GetCurrentProcess();
    ParseFrameLine("Application,ProcessID,SwapChainAddress,PresentRuntime,msBetweenPresents,msBetweenDisplayChange,Dropped");
    auto initial=privateBytes();for(auto& row:rows)ParseFrameLine(row);auto sparse=privateBytes();
    for(int r=0;r<512;r++)for(auto& row:rows)ParseFrameLine(row);auto filled=privateBytes();
    auto start=cpuMs();for(int r=0;r<rounds;r++)for(auto& row:rows)ParseFrameLine(row);auto end=cpuMs();
    printf("streams=%zu rows=%d sparse_delta=%lld full_delta=%lld final_delta=%lld cpu_ms=%.3f frame_count=%llu fps=%.6f display_ms=%.6f\n",streams.size(),count*rounds,(long long)sparse-initial,(long long)filled-initial,(long long)privateBytes()-initial,end-start,totalFrames,FrameValue(0x50),FrameValue(0x51));
    return streams.size()==(size_t)count&&totalFrames==(unsigned long long)(rounds+513)?0:1;
}