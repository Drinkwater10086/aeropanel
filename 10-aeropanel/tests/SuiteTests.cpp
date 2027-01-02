#define AERO_EMBED_TEST_ENGINE
#define wWinMain SuiteEntryNotUsed
#include "../src/AeroPanel.cpp"
namespace mouseTest {
static int values[3]={6,10,1};
static BOOL FakeMouse(UINT action,UINT,PVOID data,UINT){
    if(action==SPI_GETMOUSE)memcpy(data,values,sizeof(values));
    else if(action==SPI_SETMOUSE)memcpy(values,data,sizeof(values));
    else return FALSE;
    return TRUE;
}
#define TYPE 3
#define SystemParametersInfoW FakeMouse
#include "../src/TuningAction.inl"
#undef SystemParametersInfoW
#undef TYPE
}

#undef wWinMain
#include "../src/SwitcherApi.h"
#include <assert.h>
static unsigned passed=0,failed=0;
static FILE* results;
static void Check(bool ok,const char* name){fprintf(results,"%s %s\n",ok?"PASS":"FAIL",name);fflush(results);if(ok)++passed;else ++failed;}
static resolution::SavedMode fakeMode;
static unsigned changed=0,checked=0;
static bool rejectCheck=false,rejectChange=false,rejectRestore=false;
static bool FakeCurrent(resolution::SavedMode& m){m=fakeMode;return true;}
static BOOL WINAPI FakeEnum(LPCWSTR,DWORD i,DEVMODEW* mode,DWORD){
    if(i>2)return FALSE;*mode=fakeMode.mode;mode->dmPelsWidth=2880;mode->dmDisplayFrequency=i==0?120:i==1?144:240;return TRUE;
}
static LONG WINAPI FakeChange(LPCWSTR,DEVMODEW* mode,HWND,DWORD flags,LPVOID){
    if(flags==CDS_TEST){++checked;return rejectCheck?DISP_CHANGE_BADMODE:DISP_CHANGE_SUCCESSFUL;}
    ++changed;if((mode->dmPelsWidth==3840&&rejectRestore)||(mode->dmPelsWidth!=3840&&rejectChange))return DISP_CHANGE_FAILED;
    fakeMode.mode=*mode;return DISP_CHANGE_SUCCESSFUL;
}
static void ResetFake(){
    fakeMode={};wcscpy(fakeMode.device,L"\\\\.\\DISPLAY1");fakeMode.mode.dmSize=sizeof(DEVMODEW);
    fakeMode.mode.dmPelsWidth=3840;fakeMode.mode.dmPelsHeight=2160;fakeMode.mode.dmBitsPerPel=32;fakeMode.mode.dmDisplayFrequency=144;
    resolution::policy={};resolution::pendingRecovery=false;resolution::preview=false;resolution::retryAt=resolution::nextPoll=0;
    changed=checked=0;rejectChange=rejectCheck=rejectRestore=false;
    DeleteFileW(resolution::recoveryFile.c_str());
    resolution::display.current=FakeCurrent;resolution::display.enumerate=FakeEnum;resolution::display.change=FakeChange;
}
static void PolicyTests(){
    using namespace resolution;Policy p;
    Check(p.Decide(true,0,Presence::Absent,Presence::Present)==Action::Apply,"steam_launcher_early_switch");p.Applied(Presence::Absent);
    Check(p.Decide(true,0,Presence::Absent,Presence::Present)==Action::None,"launcher_waits_for_game");
    Check(p.Decide(true,0,Presence::Present,Presence::Present)==Action::None&&p.gameSeen,"game_seen_latched");
    Check(p.Decide(true,0,Presence::Absent,Presence::Present)==Action::Restore,"game_exit_restore_with_launcher_open");p.Restored(Presence::Present);
    Check(p.Decide(true,0,Presence::Absent,Presence::Present)==Action::None,"launcher_not_retriggered");
    p.Decide(true,0,Presence::Absent,Presence::Absent);
    Check(p.Decide(true,1,Presence::Absent,Presence::Present)==Action::Apply,"official_launcher_new_session");
    p={};Check(p.Decide(true,2,Presence::Absent,Presence::Present)==Action::None,"wegame_waits_for_game");
    Check(p.Decide(true,2,Presence::Present,Presence::Absent)==Action::Apply,"wegame_game_switch");p.Applied(Presence::Present);
    Check(p.Decide(true,2,Presence::Unknown,Presence::Absent)==Action::None,"unknown_presence_keeps_active_mode");
    Check(p.Decide(false,2,Presence::Unknown,Presence::Absent)==Action::Restore,"disable_restores_even_when_access_denied");
    p={};Check(p.Decide(false,3,Presence::Present,Presence::Absent)==Action::None,"disabled_never_switches");
    Check(p.Decide(true,3,Presence::Present,Presence::Absent)==Action::Apply,"custom_target_switch");p.Applied(Presence::Present);
    Check(p.Decide(true,3,Presence::Absent,Presence::Absent)==Action::Restore,"custom_last_instance_exit_restore");
    Config c;c.platform=3;c.path=L"C:\\测试甲\\游戏.exe";
    std::vector<ProcessInfo> entries={{L"游戏.exe",L"C:\\测试乙\\游戏.exe",7,true}};
    Check(MatchPath(c,entries,7)==Presence::Absent,"same_basename_different_path_ignored");
    entries.push_back({L"游戏.exe",c.path,7,true});Check(MatchPath(c,entries,7)==Presence::Present,"unicode_exact_path_matches");
    Check(MatchPath(c,entries,8)==Presence::Absent,"other_windows_session_ignored");
    entries={{L"游戏.exe",L"",7,false}};Check(MatchPath(c,entries,7)==Presence::Unknown,"path_access_denial_is_unknown");
}
static void DisplayTests(){
    using namespace resolution;Config c;c.automatic=true;c.enabled=true;ResetFake();SavedMode before;DEVMODEW target;LONG code;
    Check(FindMode(c,before,target,code)&&target.dmPelsWidth==2880&&target.dmPelsHeight==2160&&target.dmDisplayFrequency==144,"auto_4x3_prefers_existing_refresh");
    Check(changed==0&&checked==1,"mode_check_never_changes_screen");
    Check(Apply(c,false)&&Exists(recoveryFile)&&fakeMode.mode.dmPelsWidth==2880,"apply_saves_recovery_before_change");
    SavedMode saved;Check(LoadRecovery(saved)&&saved.mode.dmPelsWidth==3840,"recovery_preserves_exact_original");
    Check(!Apply(c,false),"existing_recovery_blocks_overwrite");
    Check(Restore()&&!Exists(recoveryFile)&&fakeMode.mode.dmPelsWidth==3840,"restore_original_and_clear_record");
    ResetFake();rejectCheck=true;Check(!Apply(c,false)&&changed==0&&!Exists(recoveryFile),"unsupported_mode_cannot_switch");
    ResetFake();rejectChange=true;Check(!Apply(c,false)&&fakeMode.mode.dmPelsWidth==3840&&!Exists(recoveryFile),"switch_failure_rolls_back");
    ResetFake();rejectChange=rejectRestore=true;Check(!Apply(c,false)&&Exists(recoveryFile),"failed_rollback_keeps_recovery");
    rejectChange=rejectRestore=false;Check(Restore()&&!Exists(recoveryFile),"manual_recovery_after_failure");
    ResetFake();Config multi=c;multi.dualMode=true;
    fallbackRows.clear();
    ParseFallbackModes(L"3840x2160@240; 1920x1080@480",fallbackRows);
    std::wstring storedModes;
    Check(Apply(multi,false)&&LoadRecovery(saved,&storedModes)&&storedModes==L"3840x2160@240;1920x1080@480",
        "multi_mode_recovery_persists_ordered_candidates");
    rejectRestore=true;
    Check(Restore()&&!Exists(recoveryFile)&&fakeMode.mode.dmPelsWidth==1920&&
        fakeMode.mode.dmDisplayFrequency==480,"multi_mode_restore_tries_next_after_rejection");
    ResetFake();Check(Apply(multi,false),"multi_mode_setup_for_failed_candidates");
    rejectRestore=rejectChange=true;
    Check(!Restore()&&Exists(recoveryFile),"multi_mode_all_failed_keeps_recovery");
    fallbackRows.clear();
    ResetFake();Config enabled=config;config.enabled=false;
    Check(Apply(c,true)&&preview,"preview_switches_temporarily");previewUntil=GetTickCount64()-1;Tick();
    Check(!preview&&fakeMode.mode.dmPelsWidth==3840&&!Exists(recoveryFile),"preview_timeout_restores_automatically");config=enabled;
    ResetFake();Apply(c,false);policy.Applied(Presence::Present);Shutdown();Check(!Exists(recoveryFile)&&!policy.active,"normal_exit_restores_active_session");
    ResetFake();FILE* bad=_wfopen(recoveryFile.c_str(),L"wb");fputs("corrupt",bad);fclose(bad);
    Check(!LoadRecovery(saved)&&!Restore()&&Exists(recoveryFile),"corrupt_recovery_is_not_applied");DeleteFileW(recoveryFile.c_str());
    resolution::display={};SavedMode current;Check(Current(current),"real_primary_display_readable");
    Fields(current.mode);LONG result=display.change(current.device,&current.mode,NULL,CDS_TEST,NULL);
    Check(result==DISP_CHANGE_SUCCESSFUL,"real_driver_accepts_current_mode_without_switch");
    c.automatic=true;bool supported=FindMode(c,before,target,code);
    fprintf(results,"INFO real_auto_4x3_supported=%d driver_code=%ld current=%lux%lu@%lu\n",supported,code,current.mode.dmPelsWidth,current.mode.dmPelsHeight,current.mode.dmDisplayFrequency);
    Config savedConfig=config,custom;custom.platform=3;custom.path=L"E:\\测试目录\\程序.exe";custom.enabled=false;custom.startup=Exists(StartupPath());custom.width=1920;custom.height=1440;custom.automatic=false;
    Check(SaveConfig(custom),"unicode_configuration_write");ReadConfig();
    Check(config.path==custom.path&&config.width==1920&&config.height==1440&&!config.enabled,"unicode_configuration_roundtrip");config=savedConfig;
    Check(SetStartup(true)&&Exists(StartupPath()),"startup_shortcut_created_in_test_directory");
    IShellLinkW* link=NULL;IPersistFile* persist=NULL;HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    HRESULT hr=CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&link);
    wchar_t targetPath[MAX_PATH]={},ownPath[MAX_PATH]={};GetModuleFileNameW(NULL,ownPath,MAX_PATH);
    if(SUCCEEDED(hr))hr=link->QueryInterface(IID_IPersistFile,(void**)&persist);
    if(SUCCEEDED(hr))hr=persist->Load(StartupPath().c_str(),STGM_READ);
    if(SUCCEEDED(hr))hr=link->GetPath(targetPath,MAX_PATH,NULL,SLGP_RAWPATH);
    Check(SUCCEEDED(hr)&&!_wcsicmp(targetPath,ownPath),"startup_shortcut_targets_current_executable");
    if(persist)persist->Release();if(link)link->Release();if(SUCCEEDED(init))CoUninitialize();
    Check(SetStartup(false)&&!Exists(StartupPath()),"startup_shortcut_removed_in_test_directory");
}
static PROCESS_INFORMATION SpawnProbe(const std::wstring& path){
    std::wstring command=L"\""+path+L"\" --probe-child";STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi={};
    CreateProcessW(path.c_str(),&command[0],NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi);return pi;
}
static void EndProbe(PROCESS_INFORMATION& p){if(p.hProcess){TerminateProcess(p.hProcess,0);WaitForSingleObject(p.hProcess,3000);CloseHandle(p.hProcess);CloseHandle(p.hThread);p={};}}
static void ProcessTests(){
    using namespace resolution;wchar_t exe[MAX_PATH];GetModuleFileNameW(NULL,exe,MAX_PATH);
    std::wstring a=std::wstring(folder)+L"\\测试甲",b=std::wstring(folder)+L"\\测试乙";CreateDirectoryW(a.c_str(),NULL);CreateDirectoryW(b.c_str(),NULL);
    a+=L"\\probe.exe";b+=L"\\probe.exe";CopyFileW(exe,a.c_str(),FALSE);CopyFileW(exe,b.c_str(),FALSE);
    auto first=SpawnProbe(b);Config cfg;cfg.platform=3;cfg.path=a;Presence game,launcher;
    Check(first.hProcess&&Scan(cfg,game,launcher)&&game==Presence::Absent,"real_process_same_name_different_path");
    auto second=SpawnProbe(a);auto third=SpawnProbe(a);
    Check(second.hProcess&&third.hProcess&&Scan(cfg,game,launcher)&&game==Presence::Present,"real_two_target_instances_detected");
    Config old=config;ResetFake();config=cfg;config.enabled=true;Tick();
    Check(policy.active&&fakeMode.mode.dmPelsWidth==2880,"real_process_drives_auto_switch_state_machine");
    config.path=b;nextPoll=0;Tick();
    Check(policy.active&&session.path==a,"active_target_change_is_deferred");
    EndProbe(second);Check(Scan(cfg,game,launcher)&&game==Presence::Present,"one_remaining_instance_keeps_target_alive");
    nextPoll=0;Tick();Check(policy.active,"one_remaining_real_instance_does_not_restore");
    EndProbe(third);Check(Scan(cfg,game,launcher)&&game==Presence::Absent,"last_target_instance_exit_detected");
    nextPoll=0;Tick();Check(!policy.active&&fakeMode.mode.dmPelsWidth==3840,"last_real_instance_exit_drives_restore");
    EndProbe(first);config=old;display={};
}
static std::wstring fakeForegroundPath;
static std::wstring FakeForeground(){return fakeForegroundPath;}
static resolution::Presence fakeDeltaGame=resolution::Presence::Absent;
static bool FakeDeltaScan(const resolution::Config&,resolution::Presence& game,resolution::Presence& launcher){
    game=fakeDeltaGame;launcher=resolution::Presence::Absent;return true;
}
static std::wstring fakeBackgroundPath;
static bool FakeRuleProcesses(std::vector<resolution::ProcessInfo>& entries,DWORD& ownSession){
    ownSession=1;
    for(const auto& path:{fakeForegroundPath,fakeBackgroundPath})
        if(!path.empty())entries.push_back({path.substr(path.find_last_of(L"\\/")+1),path,1,true});
    return true;
}
static void ForegroundRuleTests(){
    using namespace resolution;
    auto savedConfig=config;
    auto savedRules=foregroundRules;
    ResetFake();
    foregroundExecutable=FakeForeground;scanRuleProcesses=FakeRuleProcesses;
    Config a;a.platform=4;a.enabled=true;a.path=L"C:\\甲\\app.exe";
    Config b=a;b.path=L"C:\\乙\\app.exe";b.automatic=false;b.width=1920;b.height=1080;
    DeleteFileW(FallbackPath().c_str());
    const std::wstring legacy=
        L"1280,960,0,@dual:1,@modes:3840x2160@240;1920x1080@480,@restore:1920x1080@144,@monitor:LCD,A.exe\n"
        L"1280,960,0,@dual:1,@modes:1920x1080@480;2560x1440@165,@monitor:LCD,B.exe\n"
        L"1280,960,0,@dual:1,@modes:1280x720@60,C.exe\n";
    FILE* oldFile=_wfopen(RulesPath().c_str(),L"wb");
    if(oldFile){fwrite(legacy.data(),sizeof(wchar_t),legacy.size(),oldFile);fclose(oldFile);}
    ReadForegroundRules();
    Check(foregroundRules.size()==3&&foregroundRules[0].restoreHz==144&&Exists(FallbackPath()),
          "legacy_migration_preserves_game_restore_target");
    Check(ModesForMonitor(L"lcd")==L"3840x2160@240;1920x1080@480;2560x1440@165"&&
          ModesForMonitor(L"")==L"1280x720@60","legacy_modes_merged_in_order_per_monitor");
    Check(ModesForMonitor(L"LCD",L"LCD")==ModesForMonitor(L"",L"LCD")&&
          ModesForMonitor(L"LCD",L"LCD").find(L"1280x720@60")!=std::wstring::npos&&
          ModesForMonitor(L"other",L"LCD").empty(),"primary_display_alias_only");
    Check(SaveFallbackRows({}),"clear_standalone_fallback_rows");
    ReadForegroundRules();
    Check(fallbackRows.empty(),"cleared_fallback_rows_not_reimported");
    Config shared;ParseRestoreMode(L"1920x1080@480",shared);
    Check(SaveFallbackRows({shared})&&SaveForegroundRules({}),"remove_last_game_preserves_shared_modes");
    ReadForegroundRules();
    Check(foregroundRules.empty()&&ModesForMonitor(L"")==L"1920x1080@480","standalone_fallback_persisted");
    Check(Apply(a,false),"drift_apply");
    config=a;policy.active=true;activeGameProcess=CreateEventW(NULL,TRUE,FALSE,NULL);
    fakeMode.mode.dmPelsWidth=3840;verifyAt=1;nextPoll=0;Tick();
    SavedMode untouched;
    Check(fakeMode.mode.dmPelsWidth==2880&&repairs==1&&LoadRecovery(untouched)&&untouched.mode.dmPelsWidth==3840,"live_handle_rechecks_reset_preserves_recovery");
    fakeMode.mode.dmPelsWidth=3840;nextPoll=0;Tick();
    Check(repairs==1,"drift_retry_cooldown");
    for(int i=0;i<3;++i){fakeMode.mode.dmPelsWidth=3840;verifyAt=1;nextPoll=0;Tick();}
    Check(repairs==3&&!verifyAt,"drift_retry_bounded");
    Check(Restore()&&fakeMode.mode.dmPelsWidth==3840,"drift_exit_restores_original");
    ResetFake();
    Check(Apply(a,false),"shared_modes_apply_without_dual_checkbox");
    std::wstring snapshot;SavedMode capturedMode;
    Check(LoadRecovery(capturedMode,&snapshot)&&snapshot==L"1920x1080@480","shared_modes_saved_for_session");
    Check(SaveFallbackRows({})&&Restore(),"shared_mode_cleanup");
    ResetFake();
    Check(SaveForegroundRules({a,b}),"foreground_rules_save");
    ReadForegroundRules();
    Check(foregroundRules.size()==2&&MatchForegroundRule(b.path)&&
        MatchForegroundRule(b.path)->height==1080,"foreground_rules_reload");
    config=a;
    fakeForegroundPath=a.path;Tick();
    Check(policy.active&&fakeMode.mode.dmPelsWidth==2880,"foreground_first_rule_applies");
    activeGameProcess=CreateEventW(NULL,TRUE,FALSE,NULL);
    fakeForegroundPath=b.path;nextPoll=0;Tick();
    Check(activeGameProcess&&policy.active&&fakeMode.mode.dmPelsWidth==2880,
        "active_process_wait_handle_retains_mode_without_snapshot");
    if(activeGameProcess)SetEvent(activeGameProcess);
    fakeBackgroundPath=a.path;
    fakeForegroundPath=b.path;nextPoll=0;Tick();
    Check(policy.active&&fakeMode.mode.dmPelsWidth==2880,"foreground_background_process_retains_game_resolution");
    fakeBackgroundPath.clear();
    fakeForegroundPath=b.path;nextPoll=0;Tick();
    Check(policy.active&&fakeMode.mode.dmPelsWidth==1920,"foreground_second_rule_applies");
    SavedMode baseline;
    Check(changed==2&&LoadRecovery(baseline)&&baseline.mode.dmPelsWidth==3840,
        "foreground_rule_handoff_skips_desktop_and_retains_recovery");
    fakeForegroundPath=a.path;nextPoll=0;Tick();
    Check(policy.active&&fakeMode.mode.dmPelsWidth==2880&&fakeMode.mode.dmPelsHeight==2160,
        "foreground_auto_rule_uses_original_height");
    rejectCheck=true;
    fakeForegroundPath=b.path;nextPoll=0;Tick();
    Check(!policy.active&&fakeMode.mode.dmPelsWidth==3840&&!Exists(recoveryFile),
        "foreground_unsupported_handoff_restores_desktop");
    rejectCheck=false;retryAt=0;
    fakeForegroundPath=b.path;nextPoll=0;Tick();
    fakeForegroundPath=L"C:\\other\\app.exe";nextPoll=0;Tick();
    Check(!policy.active&&fakeMode.mode.dmPelsWidth==3840&&!Exists(recoveryFile),"foreground_unmatched_full_path_restores_original");
    Config delta=a;delta.platform=2;delta.path.clear();
    Check(SaveForegroundRules({a,b,delta}),"delta_rule_save");
    ReadForegroundRules();
    Check(foregroundRules.size()==3&&foregroundRules.back().platform==2&&foregroundRules.back().path.empty(),
        "delta_rule_channel_persists_separately_from_exe");
    fakeForegroundPath.clear();fakeBackgroundPath=b.path;nextPoll=0;Tick();
    Check(policy.active&&session.path==b.path&&fakeMode.mode.dmPelsWidth==1920,"path_rule_starts_in_background");
    fakeBackgroundPath.clear();nextPoll=0;Tick();
    Check(!policy.active&&fakeMode.mode.dmPelsWidth==3840,"path_rule_restores_on_game_exit");
    ResetFake();
    Config customRestore=a;
    Check(ParseRestoreMode(L"1920x1080@120",customRestore)&&Apply(customRestore,false)&&Restore()&&
        fakeMode.mode.dmPelsWidth==1920&&fakeMode.mode.dmPelsHeight==1080&&fakeMode.mode.dmDisplayFrequency==120,
        "rule_restores_configured_resolution_and_refresh");
    std::vector<Config> largeRules;
    for(int i=0;i<200;++i){
        Config rule=b;
        rule.path=L"C:\\测试"+std::wstring(200,L'长')+std::to_wstring(i)+L".exe";
        largeRules.push_back(std::move(rule));
    }
    Check(SaveForegroundRules(largeRules),"foreground_more_than_24_rules_save");
    ReadForegroundRules();
    Check(foregroundRules.size()==200&&MatchForegroundRule(largeRules.back().path),
        "foreground_large_rule_file_round_trip");
    Check(SaveForegroundRules({}),"foreground_empty_rule_file_save");
    ReadForegroundRules();
    Check(foregroundRules.empty(),"foreground_empty_file_stays_empty");
    foregroundExecutable=ForegroundExecutable;scanRuleProcesses=ScanRuleProcesses;
    config=savedConfig;
    SaveForegroundRules(savedRules);
    display={};
}
static void FrameTests(){
    {
        RecentFrames recent;
        Check(recent.empty(),"recent_history_starts_empty");
        for(int i=0;i<4;i++)recent.push_back({double(i+1),(ULONGLONG)i,float(i+2)});
        recent.pop_front();recent.pop_front();
        for(int i=4;i<10;i++)recent.push_back({double(i+1),(ULONGLONG)i,float(i+2)});
        bool correct=recent.size()==8;
        for(size_t i=0;i<recent.size();i++)correct&=recent[i].tick==i+2&&recent[i].ms==i+3&&recent[i].displayMs==i+4;
        Check(correct,"recent_history_wrap_and_growth_preserve_order");
        for(int i=10;i<600;i++)recent.push_back({double(i+1),(ULONGLONG)i,float(i+2)});
        correct=recent.size()==512;
        for(size_t i=0;i<recent.size();i++)correct&=recent[i].tick==i+88&&recent[i].ms==i+89&&recent[i].displayMs==i+90;
        Check(correct,"recent_history_retains_exact_last_512_frames");
        while(!recent.empty())recent.pop_front();recent.push_back({8,700,9});
        Check(recent.size()==1&&recent.front().tick==700&&recent.front().ms==8,"recent_history_reuse_after_empty");
        FrameStream stream;FrameKey key={999999,"expiry-fixture"};
        ULONGLONG now=GetTickCount64();stream.recent.push_back({4,now-3000,6});stream.recent.push_back({5,now-500,7});
        StoreFrame(key,stream,8,9);
        Check(stream.recent.size()==2&&stream.recent.front().ms==5&&stream.recent[1].displayMs==9,"recent_history_prunes_expired_samples");
        frameTimes.push_back(4);streams[key]=std::move(stream);csvPending.assign(16384,'x');errorPending.assign(2048,'x');
        StopFrames();
        Check(frameTimes.empty()&&streams.empty()&&csvPending.empty()&&errorPending.empty(),"capture_cleanup_without_live_collector_releases_history");
    }
    fpsProcess=GetCurrentProcess();frameTimes.clear();streams.clear();activeStream={42,"chain"};fpsTarget=42;lastFrameTick=GetTickCount64();
    std::vector<double> original;for(int i=0;i<4096;++i){double ms=1.0+(i*73%509)/11.0;frameTimes.push_back(ms);original.push_back(ms);}
    std::sort(original.begin(),original.end(),std::greater<double>());
    for(DWORD id:{0x55u,0x56u}){size_t n=(size_t)ceil(original.size()*(id==0x55?0.01:0.001));double sum=0;for(size_t i=0;i<n;++i)sum+=original[i];
        Check(fabs(FrameValue(id)-1000*n/sum)<1e-9,id==0x55?"optimized_1_percent_matches_full_sort":"optimized_point1_percent_matches_full_sort");}
    frameTimes.clear();streams.clear();activeStream={};totalFrames=0;pidColumn=msColumn=appColumn=chainColumn=-1;
    ParseFrameLine("Application,ProcessID,SwapChainAddress,Runtime,msBetweenPresents");
    ParseFrameLine("game.exe,42,0,Other,2.5");configuredTarget=42;SelectFrameStream();
    Check(fabs(FrameValue(0x50)-400)<1e-9&&!isfinite(FrameValue(0x51)),"kernel_fallback_fps_without_display_timing");
    ParseFrameLine("game.exe,42,0,Other,0");ParseFrameLine("game.exe,42,0,Other,nan");
    Check(frameTimes.size()==1,"invalid_frame_intervals_ignored");lastFrameTick=GetTickCount64()-3000;
    Check(!isfinite(FrameValue(0x50)),"stale_fps_not_reused");fpsProcess=NULL;configuredTarget=0;
    fpsProcess=GetCurrentProcess();streams.clear();frameTimes.clear();pidColumn=1;
    Check(!isfinite(FrameValue(0x50))&&!isfinite(FrameValue(0x51)),"desktop_without_events_reports_unavailable");
    auto& background=streams[{42,"background"}];background.name=L"game.exe";background.last=GetTickCount64();background.recent.push_back({5.0,background.last});
    foregroundName=L"explorer.exe";SelectFrameStream();
    Check(!isfinite(FrameValue(0x51)),"desktop_foreground_does_not_reuse_background_game_fps");
    auto& desktop=streams[{43,"compositor"}];desktop.name=L"dwm.exe";desktop.last=GetTickCount64();desktop.recent.push_back({8.0,desktop.last,12.0f});
    SelectFrameStream();
    Check(FrameValue(0x50)==125.0&&FrameValue(0x51)==12.0,"desktop_uses_measured_compositor_frames");
    pidColumn=1;
    foregroundName.clear();streams.clear();
    configuredTarget=42;SelectFrameStream();Check(!isfinite(FrameValue(0x50)),"pinned_target_never_uses_desktop_fallback");configuredTarget=0;
    pidColumn=-1;Check(!isfinite(FrameValue(0x50)),"capture_without_schema_never_fakes_one_fps");
    pidColumn=msColumn=appColumn=chainColumn=runtimeColumn=-1;
    ParseFrameLine("Application,ProcessID,SwapChainAddress,Runtime,msBetweenPresents");
    ParseFrameLine("game.exe,42,0,DXGI,5");configuredTarget=42;SelectFrameStream();
    Check(FrameApiLabel()==L"DXGI"&&FrameValue(0x50)==200.0,"runtime_label_and_live_fps");
    ParseFrameLine("game.exe,42,0,D3D9,5");Check(FrameApiLabel()==L"D3D9","d3d9_runtime_label");
    ParseFrameLine("game.exe,42,0,Other,5");Check(FrameApiLabel()==L"FPS","unknown_api_is_not_guessed");
    fpsProcess=NULL;configuredTarget=0;
    Check(apiidentity::StackMask({L"d3d11.dll",L"d3d10.dll"})==2,"api_d3d10_wrapper_not_mislabeled_d3d11");
    Check(apiidentity::StackMask({L"D3D11.dll"})==8,"api_case_insensitive_stack_module");
    Check(apiidentity::StackMask({L"nvoglv64.dll"})==0,"shared_driver_module_is_not_api_evidence");
    Check(apiidentity::Names(32|64)==L"OpenGL/Vulkan","mixed_api_evidence_retains_both_names");
    DWORD ownPid=GetCurrentProcessId();auto ownIdentity=apiidentity::ProcessIdentity(ownPid);
    apiEvidence[ownPid]={ownIdentity,16};Check(DetectedApi(ownPid)==L"D3D12","api_evidence_matches_process_creation_time");
    apiEvidence[ownPid]={ownIdentity+1,8};Check(DetectedApi(ownPid).empty(),"pid_reuse_cannot_reuse_old_api_evidence");
    Check(EnsureApiRuntime(),"single_exe_extracts_verified_api_detector");
    StartApi();Check(apiCollector.process&&apiCollector.pipe&&apiCollector.stop,"api_detector_starts_with_owned_pipe_and_stop_event");
    HANDLE detector=apiCollector.process;HANDLE detectorCopy=NULL;DuplicateHandle(GetCurrentProcess(),detector,GetCurrentProcess(),&detectorCopy,SYNCHRONIZE,FALSE,0);
    StopApi();Check(!apiCollector.process&&!apiCollector.pipe&&!apiCollector.stop&&detectorCopy&&WaitForSingleObject(detectorCopy,0)==WAIT_OBJECT_0,"api_detector_stops_and_releases_handles");if(detectorCopy)CloseHandle(detectorCopy);
    apiEvidence[ownPid]={ownIdentity,16};SaveApiEvidence(ownPid,apiEvidence[ownPid]);apiEvidence.clear();LoadApiEvidence();
    Check(DetectedApi(ownPid)==L"D3D12","verified_api_cache_survives_detector_restart");
    WritePrivateProfileStringW(L"APICache",std::to_wstring(ownPid).c_str(),(std::to_wstring(ownIdentity+1)+L",8").c_str(),iniPath);LoadApiEvidence();
    Check(DetectedApi(ownPid).empty(),"stale_api_cache_is_removed_on_load");
    StartApiChannel(apiBroker,true,false);ULONGLONG deadline=GetTickCount64()+3000;
    while(!ConnectedApi(apiBroker)&&GetTickCount64()<deadline)Sleep(10);
    HMODULE graphics=LoadLibraryW(L"d3d11.dll");auto address=graphics?GetProcAddress(graphics,"D3D11CreateDevice"):NULL;
    std::string query="STACK,"+std::to_string(ownPid)+","+std::to_string(ownIdentity)+","+std::to_string((ULONGLONG)(uintptr_t)address)+"\n";DWORD sent=0;
    bool sentOk=ConnectedApi(apiBroker)&&WriteFile(apiBroker.pipe,query.data(),(DWORD)query.size(),&sent,NULL)&&sent==query.size();
    deadline=GetTickCount64()+3000;while(DetectedApi(ownPid).empty()&&GetTickCount64()<deadline){ReadApiChannel(apiBroker);Sleep(10);}
    Check(sentOk&&DetectedApi(ownPid)==L"D3D11","module_mapping_broker_round_trip_and_client_pid_check");
    StopApi();if(graphics)FreeLibrary(graphics);
    Check(EnsureCaptureRuntime(),"single_exe_extracts_verified_capture_runtime");
    Check(EnsureCaptureRuntime(),"existing_capture_runtime_verified_and_reused");
    FILE* recorded=_wfopen((std::wstring(folder)+L"\\..\\tests\\game-fixture.csv").c_str(),L"rb");
    if(recorded){char line[8192];frameTimes.clear();streams.clear();activeStream={4242,"test-chain"};
        totalFrames=0;totalMs=0;pidColumn=msColumn=appColumn=chainColumn=-1;fpsProcess=GetCurrentProcess();
        while(fgets(line,sizeof(line),recorded)){std::string row=line;while(!row.empty()&&(row.back()=='\n'||row.back()=='\r'))row.pop_back();ParseFrameLine(row);}fclose(recorded);
        Check(totalFrames>2500&&totalMs>0,"replay_real_delta_force_capture_rows");
        Check(fabs(FrameValue(0x53)-379.8)<1,"real_delta_force_capture_fps_regression");fpsProcess=NULL;
    }else Check(false,"real_delta_force_capture_fixture_exists");
    std::vector<double> sample;for(int i=0;i<4096;++i)sample.push_back(1.0+(i*73%509)/11.0);
    LARGE_INTEGER frequency,start,end;QueryPerformanceFrequency(&frequency);volatile double sink=0;
    auto benchmark=[&](bool full){QueryPerformanceCounter(&start);std::vector<double> copy;copy.reserve(4096);
        for(int i=0;i<2000;++i){copy.assign(sample.begin(),sample.end());if(full)std::sort(copy.begin(),copy.end(),std::greater<double>());else std::nth_element(copy.begin(),copy.begin()+41,copy.end(),std::greater<double>());
            double sum=0;for(int j=0;j<41;++j)sum+=copy[j];sink=sum;}
        QueryPerformanceCounter(&end);return (end.QuadPart-start.QuadPart)*1000.0/frequency.QuadPart;};
    double fullMs=benchmark(true),partialMs=benchmark(false);(void)sink;
    fprintf(results,"BENCH percentile_2000_iterations full_sort_ms=%.3f partial_selection_ms=%.3f speed_ratio=%.3f\n",fullMs,partialMs,fullMs/partialMs);
}
static bool SaveSettingsPreview(HWND window){
    RECT r;GetClientRect(window,&r);BITMAPINFO info={};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=r.right;info.bmiHeader.biHeight=-r.bottom;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    HDC dc=CreateCompatibleDC(NULL);void* pixels=NULL;
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,NULL,0);
    if(!dc||!bitmap){if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);return false;}
    HGDIOBJ old=SelectObject(dc,bitmap);
    SendMessageW(sensorList,LB_SETSEL,FALSE,-1);
    ShowWindow(window,SW_SHOWNOACTIVATE);UpdateWindow(window);
    PrintWindow(window,dc,PW_CLIENTONLY);GdiFlush();
    ShowWindow(window,SW_HIDE);
    RECT list;GetWindowRect(sensorList,&list);POINT listPoint={list.right-GetSystemMetrics(SM_CXVSCROLL)-5,(list.top+list.bottom)/2};ScreenToClient(window,&listPoint);
    bool ok=GetPixel(dc,r.right-4,r.bottom-4)!=RGB(0,0,0)&&GetPixel(dc,listPoint.x,listPoint.y)==RGB(35,39,45);
    std::wstring path=std::wstring(folder)+L"\\settings-preview.bmp";FILE* file=_wfopen(path.c_str(),L"wb");
    if(file){BITMAPFILEHEADER header={};header.bfType=0x4D42;header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);
        DWORD bytes=r.right*r.bottom*4;header.bfSize=header.bfOffBits+bytes;
        ok=ok&&fwrite(&header,sizeof(header),1,file)==1&&fwrite(&info.bmiHeader,sizeof(info.bmiHeader),1,file)==1&&fwrite(pixels,bytes,1,file)==1;fclose(file);
    }else ok=false;
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);return ok;
}
static void UiTests(){
    fontHandle=CreateFontW(-16,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Microsoft YaHei UI");settingsBrush=CreateSolidBrush(RGB(35,39,45));
    WNDCLASSW wc={};wc.hInstance=appInstance;wc.lpfnWndProc=PickerProc;wc.lpszClassName=L"SuiteTestsPicker";RegisterClassW(&wc);
    ReadSensors();
    HICON icon=CreateTrayIcon();ICONINFO iconInfo={};
    Check(icon&&GetIconInfo(icon,&iconInfo),"silver_wolf_tray_icon_resource_loads");
    if(iconInfo.hbmColor)DeleteObject(iconInfo.hbmColor);if(iconInfo.hbmMask)DeleteObject(iconInfo.hbmMask);if(icon)DestroyIcon(icon);
    picker=CreateWindowExW(0,wc.lpszClassName,L"Suite test",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,750,700,NULL,NULL,appInstance,NULL);
    Check(picker&&GetDlgItem(picker,80)&&GetDlgItem(picker,81)&&GetDlgItem(picker,115),"two_sections_created_in_same_window");
    Check(SendMessageW(sensorList,LB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)L"GPU Temp · °C")!=LB_ERR,"hardware_sensor_short_label");
    Check(SendMessageW(sensorList,LB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)L"Avg FPS")!=LB_ERR&&SendMessageW(sensorList,LB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)L"Avg FPS · FPS")==LB_ERR,"fps_units_not_duplicated");
    Check(SendMessageW(sensorList,LB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)L"PC Latency · ms · 需游戏支持")!=LB_ERR,"pc_latency_support_hint");
    Check(SendMessageW(sensorList,LB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)L"Display Latency Est. · ms")!=LB_ERR,"estimated_latency_label");
    for(int width : {720,1200}){
        SetWindowPos(picker,NULL,0,0,width,700,SWP_NOZORDER|SWP_NOACTIVATE);
        HWND dependency=GetDlgItem(picker,51),update=GetDlgItem(picker,52);
        RECT clear={},first={},second={},save={};
        GetWindowRect(GetDlgItem(picker,12),&clear);
        GetWindowRect(dependency,&first);GetWindowRect(update,&second);
        GetWindowRect(GetDlgItem(picker,13),&save);
        Check(dependency&&update&&clear.right<=first.left&&first.right<=second.left&&second.right<=save.left,
            width==720?"check_buttons_fit_minimum_width":"check_buttons_fit_resized_window");
    }
    Check(!FindResourceW(appInstance,MAKEINTRESOURCEW(201),RT_BITMAP),"no_settings_bitmap_resource");
    Check(!GetDlgItem(picker,83),"no_settings_wallpaper_checkbox");
    Check(settingsIconSmall&&settingsIconLarge,"settings_icons_preserved");
    SelectSettingsSection(1);Check((GetWindowLongW(GetDlgItem(picker,100),GWL_STYLE)&WS_VISIBLE)&&!(GetWindowLongW(GetDlgItem(picker,10),GWL_STYLE)&WS_VISIBLE),"resolution_tab_hides_monitor_controls");
    Check(resolution::SaveForegroundRules({}),"rule_table_test_starts_empty");
    resolutionui::RefreshRules();
    Check(resolution::SaveFallbackRows({})&&IsWindowEnabled(GetDlgItem(picker,138)),"shared_table_without_game_or_dual_mode");
    SendMessageW(picker,WM_COMMAND,138,0);
    Check(resolutionui::editingModes&&!(GetWindowLongW(GetDlgItem(picker,122),GWL_STYLE)&WS_VISIBLE),
        "recovery_editor_separate_from_game_rule_table");
    SetDlgItemInt(picker,142,3840,FALSE);SetDlgItemInt(picker,143,2160,FALSE);SetDlgItemInt(picker,144,240,FALSE);
    SendMessageW(picker,WM_COMMAND,147,0);
    SetDlgItemInt(picker,142,1920,FALSE);SetDlgItemInt(picker,143,1080,FALSE);SetDlgItemInt(picker,144,480,FALSE);
    SendMessageW(picker,WM_COMMAND,147,0);SendMessageW(picker,WM_COMMAND,149,0);SendMessageW(picker,WM_COMMAND,151,0);
    resolution::ReadForegroundRules();
    Check(!resolutionui::editingModes&&resolution::ModesForMonitor(L"")==L"1920x1080@480;3840x2160@240",
        "shared_table_persists_without_game_rules");
    Check(resolution::ModesForMonitor(L"other-monitor").empty(),"shared_table_monitor_isolation");
    SendMessageW(picker,WM_COMMAND,123,0);
    const std::wstring target=std::wstring(folder)+L"\\ApiProbe.exe";
    SetDlgItemTextW(picker,104,target.c_str());
    SetDlgItemInt(picker,108,1280,FALSE);SetDlgItemInt(picker,110,960,FALSE);
    resolutionui::SelectMonitor(L"test-monitor-id");
    SendMessageW(GetDlgItem(picker,137),BM_SETCHECK,BST_CHECKED,0);SendMessageW(picker,WM_COMMAND,137,0);
    SetDlgItemInt(picker,132,3840,FALSE);SetDlgItemInt(picker,134,2160,FALSE);
    resolutionui::RefreshRates(240,true);
    resolutionui::SelectRefreshRate(144);SendMessageW(picker,WM_COMMAND,127,0);
    resolution::ReadForegroundRules();
    HWND table=GetDlgItem(picker,122);
    Check(SendMessageW(table,LVM_GETITEMCOUNT,0,0)==1&&resolution::foregroundRules.size()==1&&
        resolution::foregroundRules[0].width==1280&&resolution::foregroundRules[0].height==960&&
        resolution::foregroundRules[0].path==target&&resolution::foregroundRules[0].refreshHz==144&&
        resolution::foregroundRules[0].monitor==L"test-monitor-id"&&resolution::foregroundRules[0].dualMode&&resolution::RestoreModeText(resolution::foregroundRules[0])==L"3840x2160@240","rule_table_create_game_exe_path");
    wchar_t cell[1024]={};LVITEMW item={};item.iSubItem=0;item.pszText=cell;item.cchTextMax=1024;
    SendMessageW(table,LVM_GETITEMTEXTW,0,(LPARAM)&item);
    Check(target==cell,"rule_table_virtual_path_cell");
    SetDlgItemInt(picker,108,1600,FALSE);SendMessageW(picker,WM_COMMAND,127,0);
    Check(resolution::foregroundRules.size()==1&&resolution::foregroundRules[0].width==1600,
        "rule_table_update_selected_row");
    SendMessageW(picker,WM_COMMAND,124,0);
    Check(resolution::foregroundRules.empty()&&SendMessageW(table,LVM_GETITEMCOUNT,0,0)==0,
        "rule_table_delete_selected_row");
    SendMessageW(picker,WM_COMMAND,84,0);
    Check(settingsSection==2&&(GetWindowLongW(GetDlgItem(picker,63),GWL_STYLE)&WS_VISIBLE)&&
        !(GetWindowLongW(GetDlgItem(picker,122),GWL_STYLE)&WS_VISIBLE),"plugin_management_page");
    {
        auto limiter=LoadLibraryExW((std::wstring(folder)+L"\\Plugins\\AeroFrameLimiter.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto checkRate=limiter?(int(*)())GetProcAddress(limiter,"TestLimiter"):nullptr;
        Check(checkRate&&checkRate()==0,"limiter_rates");
        Check(limiter&&GetProcAddress(limiter,"ShowLimiter")&&GetDlgItem(picker,76)&&FindResourceW(limiter,MAKEINTRESOURCEW(101),MAKEINTRESOURCEW(5)),"limiter_dialog");
        if(limiter)FreeLibrary(limiter);
        auto frame=LoadLibraryExW((std::wstring(folder)+L"\\Plugins\\AeroFrame.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto sys=LoadLibraryExW((std::wstring(folder)+L"\\Plugins\\AeroSystemOptimize.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Fn=int(*)(HANDLE);
        Fn priority=frame?(Fn)GetProcAddress(frame,"GamePriority"):nullptr;
        Check(priority&&sys&&GetProcAddress(sys,"GamePower")&&GetProcAddress(sys,"MousePrecision"),"tuning_exports");
        HANDLE self=GetCurrentProcess();
        DWORD before=GetPriorityClass(self);
        if(priority){
            int result=priority(self);
            Check(before==NORMAL_PRIORITY_CLASS?(result==1&&GetPriorityClass(self)==ABOVE_NORMAL_PRIORITY_CLASS):result==2,"priority_behavior");
            Check(priority(nullptr)==0&&GetPriorityClass(self)==before,"priority_restore");
        }
        Check(mouseTest::Apply(self)==1&&!mouseTest::values[2]&&mouseTest::Apply(nullptr)==0&&mouseTest::values[2]==1,"mouse_restore");
        mouseTest::Apply(self);mouseTest::values[0]=8;
        Check(mouseTest::Apply(nullptr)==0&&mouseTest::values[0]==8&&!mouseTest::values[2],"mouse_preserve_user_change");
        if(frame)FreeLibrary(frame);
        if(sys)FreeLibrary(sys);
    }

    for(int component=0;component<5;component++){
        SendDlgItemMessageW(picker,60,CB_SETCURSEL,component,0);
        RefreshPlugin(picker);
        Check(((GetWindowLongW(GetDlgItem(picker,69),GWL_STYLE)&WS_VISIBLE)!=0)==(component==1),"plugin_priority_context");
        Check(((GetWindowLongW(GetDlgItem(picker,70),GWL_STYLE)&WS_VISIBLE)!=0)==(component==2),"plugin_power_context");
        Check(GetWindowTextLengthW(GetDlgItem(picker,61))>10,"plugin_lifecycle_status");
        Check((GetDlgItem(picker,69)!=nullptr)==(component==1),"plugin_priority_control_owned");
        Check((GetDlgItem(picker,70)!=nullptr)==(component==2),"plugin_power_control_owned");
        Check((GetDlgItem(picker,77)!=nullptr)==(component==4),"plugin_manager_control_owned");
    }
    SendDlgItemMessageW(picker,60,CB_SETCURSEL,0,0);RefreshPlugin(picker);
    {
        auto executable=std::wstring(folder)+L"\\Plugins\\AeroProcessManager.exe";
        auto temporary=executable+L".absent-test";
        bool moved=MoveFileW(executable.c_str(),temporary.c_str())!=FALSE;
        Check(moved,"plugin_absent_fixture");
        if(moved){
            SendDlgItemMessageW(picker,60,CB_SETCURSEL,4,0);RefreshPlugin(picker);
            Check(!GetDlgItem(picker,77)&&!GetDlgItem(picker,64),"uninstalled_plugin_has_no_config_or_uninstall_controls");
            Check(GetDlgItem(picker,63)&&GetDlgItem(picker,65),"uninstalled_plugin_keeps_catalog_install_and_description");
            Check(GetFileAttributesW((std::wstring(folder)+L"\\Plugins\\AeroResolutionSwitcher.dll").c_str())!=INVALID_FILE_ATTRIBUTES,"other_plugin_backend_retained");
            MoveFileW(temporary.c_str(),executable.c_str());RefreshPlugin(picker);
            Check(GetDlgItem(picker,77)&&GetDlgItem(picker,64),"installed_plugin_recreates_owned_controls");
        }
    }
    {
        DWORD baselineGdi=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
        DWORD baselineUser=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);
        for(int pass=0;pass<100;pass++){
            SendDlgItemMessageW(picker,60,CB_SETCURSEL,pass%5,0);
            RefreshPlugin(picker);
        }
        SendDlgItemMessageW(picker,60,CB_SETCURSEL,4,0);RefreshPlugin(picker);
        Check(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)<=baselineGdi+2,"plugin_switches_release_gdi_resources");
        Check(GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS)<=baselineUser+3,"plugin_switches_release_user_controls");
    }
    Check(SendDlgItemMessageW(picker,60,CB_GETCOUNT,0,0)==5,"plugin_catalog");
    for(int i=3;i>=0;--i){
        SendDlgItemMessageW(picker,60,CB_SETCURSEL,i,0);
        SendMessageW(picker,WM_COMMAND,MAKEWPARAM(60,CBN_SELCHANGE),0);
        Check(SelectedPlugin(picker)==i&&GetWindowTextLengthW(GetDlgItem(picker,65))>20,"plugin_help");
    }
    Check(SendDlgItemMessageW(picker,62,CB_GETCOUNT,0,0)==2,"plugin_channel_choices");
    wchar_t testDll[MAX_PATH]={};
    DWORD length=GetEnvironmentVariableW(L"AEROPANEL_TEST_DLL",testDll,MAX_PATH);
    const auto dll=length&&length<MAX_PATH?std::wstring(testDll):std::wstring(folder)+L"\\Plugins\\AeroResolutionSwitcher.dll";
    HMODULE mod=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto get=mod?(GetSwitcherApi)GetProcAddress(mod,"AeroResolutionSwitcher"):nullptr;
    Check(get&&get(1)&&!get(2),"native_plugin_abi");
    if(get&&get(1)){
        const auto api=get(1);
        const auto isolated=std::wstring(folder)+L"\\plugin-test.ini";
        api->init(folder,isolated.c_str(),logPath);
        HWND page=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,750,700,NULL,NULL,appInstance,NULL);
        api->create(page,fontHandle);api->layout(page,1,750,700);api->show(true);
        Check(GetDlgItem(page,122)!=nullptr,"native_plugin_rule_table");
        api->command(123);CheckDlgButton(page,137,BST_CHECKED);api->command(137);
        SetDlgItemTextW(page,104,target.c_str());
        SetDlgItemInt(page,108,1280,FALSE);SetDlgItemInt(page,110,960,FALSE);
        api->command(127);
        Check(SendDlgItemMessageW(page,122,LVM_GETITEMCOUNT,0,0)==1,"native_plugin_create_rule");
        api->command(124);
        Check(SendDlgItemMessageW(page,122,LVM_GETITEMCOUNT,0,0)==0,"native_plugin_delete_rule");
        api->show(false);api->release();DestroyWindow(page);api->shutdown();
    }
    if(mod)FreeLibrary(mod);
    int small=settingsFontPixels;SetWindowPos(picker,NULL,0,0,1920,1080,SWP_NOZORDER|SWP_NOACTIVATE);
    Check(settingsFontPixels>small,"settings_fonts_scale_up_with_window");
    SelectSettingsSection(0);Check((GetWindowLongW(sensorList,GWL_STYLE)&WS_VISIBLE)&&!(GetWindowLongW(GetDlgItem(picker,100),GWL_STYLE)&WS_VISIBLE),"monitor_tab_restores_its_controls");
    SetWindowPos(picker,NULL,0,0,1000,850,SWP_NOZORDER|SWP_NOACTIVATE);
    Check(SaveSettingsPreview(picker),"settings_window_renders_with_background_and_controls");
    bool fullscreenBefore=settingsFullscreen;ToggleSettingsFullscreen();Check(settingsFullscreen!=fullscreenBefore,"fullscreen_enter");ToggleSettingsFullscreen();Check(!settingsFullscreen,"fullscreen_exit_restores_window");
    DestroyWindow(picker);Check(!settingsFont&&!settingsPreviewFont,"closing_settings_releases_fonts");
    Check(!settingsIconSmall&&!settingsIconLarge,"closing_settings_releases_icons");
    DWORD handles=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    for(int i=0;i<10;++i){HWND h=CreateWindowExW(0,wc.lpszClassName,L"Theme resource test",WS_OVERLAPPEDWINDOW,0,0,750,700,NULL,NULL,appInstance,NULL);if(h)DestroyWindow(h);}
    Check(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)<=handles+2,"repeated_settings_open_close_does_not_accumulate_gdi_objects");
    DeleteObject(fontHandle);fontHandle=NULL;DeleteObject(settingsBrush);settingsBrush=NULL;
}
static void TimingGraphTests(){
    namespace l=latency;
    auto savedSelection=sensorSelection;
    const bool savedCapture=captureEnabled,savedVisible=panelVisible,savedGraphs=drawGraphs,savedCompact=compactStyle;
    const int savedScope=graphScope,savedStyle=graphStyle,savedFont=fontSize,savedScroll=scrollRow,savedHeight=panelHeight;
    HWND savedPanel=panel;panel=nullptr;
    auto savedSensors=std::move(sensors);auto savedHistory=std::move(history);
    captureEnabled=panelVisible=drawGraphs=compactStyle=true;graphScope=graphStyle=0;fontSize=26;
    for(int id=80;id<=86;++id)sensorSelection[L"IndependentFrame_"+std::to_wstring(id)]=false;
    for(int i=0;i<l::Count;++i)sensorSelection[L"Timing_"+std::to_wstring(i)]=true;
    ConfigureTiming();
    const unsigned options=l::options();
    Sensor hardware{};hardware.source=0x80;hardware.key=L"test-hardware";hardware.selected=hardware.valid=true;hardware.value=50;
    Sensor fps{};fps.source=0x50;Sensor frametime{};frametime.source=0x51;
    Check(HasMonitorGraph(fps)&&HasMonitorGraph(frametime)&&!HasMonitorGraph(hardware),"timing_graph_scope_keeps_hardware_numeric");
    bool all=true;
    for(const auto& row:latencyMenu)all=all&&HasMonitorGraph(row);
    Check(all,"all_27_timing_metrics_in_default_graph_scope");
    graphScope=1;Check(HasMonitorGraph(hardware),"all_sensor_graph_scope_unchanged");graphScope=0;
    for(int sample=0;sample<65;++sample){
        const auto now=GetTickCount64();
        for(int i=0;i<l::Count;++i)l::put(i,float(i+sample%13),now);
        if(sample==50)l::updated[l::PC]=0;
        std::vector<Sensor> next{hardware};PublishSensors(next);
    }
    bool bounded=true;
    for(const auto& row:latencyMenu){
        auto it=history.find(row.key);
        bounded=bounded&&it!=history.end()&&it->second.size()==60&&it->second.capacity()==60&&it->second.back()==float(row.source-l::first+64%13);
    }
    Check(bounded&&!history.count(hardware.key),"timing_histories_bounded_and_only_for_graphs");
    Check(isnan(history[L"Timing_4"][45])&&history[L"Timing_4"][44]>0&&history[L"Timing_4"][46]>0,"missing_pc_latency_preserves_gap");
    Check(l::options()==options,"graph_history_does_not_change_capture_options");
    drawGraphs=false;std::vector<Sensor> next{hardware};PublishSensors(next);
    Check(history[L"Timing_4"].size()==60&&history[L"Timing_4"].back()==float(l::PC+64%13),"graphs_disabled_skip_collection");
    drawGraphs=true;panelVisible=false;next={hardware};PublishSensors(next);
    Check(history[L"Timing_4"].size()==60,"hidden_overlay_skips_timing_history");
    panelVisible=true;next.clear();PublishSensors(next);
    // Render one real timing plot per scroll position on a small offscreen Windows DIB.
    HDC dc=CreateCompatibleDC(nullptr);BITMAPINFO info={};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=700;info.bmiHeader.biHeight=-112;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;HBITMAP bitmap=dc?CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0):nullptr;
    bool rendered=dc&&bitmap;
    if(rendered){
        auto old=SelectObject(dc,bitmap);
        auto savedOsd=osdFont,savedValue=graphValueFont;
        osdFont=CreateFontW(-26,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,NONANTIALIASED_QUALITY,0,L"Consolas");
        graphValueFont=CreateFontW(-33,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,NONANTIALIASED_QUALITY,0,L"Consolas");
        RECT rect={0,0,700,112};
        auto pixelsInCurve=[&](){
            int count=0;for(int y=34;y<67;++y)for(int x=0;x<330;++x)if(GetPixel(dc,x,y)==RGB(195,125,150))++count;return count;
        };
        for(int i=0;i<l::Count;++i){scrollRow=i;PatBlt(dc,0,0,700,112,BLACKNESS);PaintCompact(dc,rect);rendered=rendered&&pixelsInCurve()>30;}
        scrollRow=l::Count+100;PatBlt(dc,0,0,700,112,BLACKNESS);PaintCompact(dc,rect);
        Check(scrollRow==l::Count-1&&pixelsInCurve()>30,"timing_graph_scroll_clamps_to_last_plot");
        DeleteObject(osdFont);DeleteObject(graphValueFont);osdFont=savedOsd;graphValueFont=savedValue;
        SelectObject(dc,old);
    }
    if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);
    Check(rendered,"all_27_timing_graphs_render_in_compact_overlay");
    sensorSelection[L"Timing_4"]=false;ConfigureTiming();
    Check(!history.count(L"Timing_4")&&!(l::mask&l::bit(l::PC)),"deselection_releases_timing_history");
    sensorSelection=std::move(savedSelection);ConfigureTiming();
    sensors=std::move(savedSensors);history=std::move(savedHistory);
    captureEnabled=savedCapture;panelVisible=savedVisible;drawGraphs=savedGraphs;compactStyle=savedCompact;
    graphScope=savedScope;graphStyle=savedStyle;fontSize=savedFont;scrollRow=savedScroll;panelHeight=savedHeight;panel=savedPanel;
}
int wmain(int argc,wchar_t** argv){
    if(argc>1&&!wcscmp(argv[1],L"--probe-child")){Sleep(30000);return 0;}
    SetProcessDPIAware();appInstance=GetModuleHandleW(NULL);GetModuleFileNameW(NULL,folder,MAX_PATH);*wcsrchr(folder,L'\\')=0;
    swprintf(iniPath,MAX_PATH,L"%ls\\test.ini",folder);swprintf(logPath,MAX_PATH,L"%ls\\test.log",folder);
    resolution::recoveryFile=std::wstring(folder)+L"\\test-recovery.bin";
    resolution::startupOverride=std::wstring(folder)+L"\\test-startup.lnk";
    if(argc>1&&!wcscmp(argv[1],L"--restore-guard")){
        Sleep(10000);if(resolution::Exists(resolution::recoveryFile))return resolution::Restore()?0:1;return 0;
    }
    if(argc>1&&!wcscmp(argv[1],L"--live-display")){
        std::wstring report=std::wstring(folder)+L"\\live-display-result.txt";FILE* live=_wfopen(report.c_str(),L"wb");if(!live)return 2;
        if(resolution::Exists(resolution::recoveryFile)){fputs("FAIL existing recovery record\n",live);fclose(live);return 3;}
        resolution::SavedMode before;DEVMODEW target;LONG code;resolution::Config cfg;cfg.automatic=true;
        if(!resolution::FindMode(cfg,before,target,code)){fprintf(live,"FAIL driver test code=%ld\n",code);fclose(live);return 4;}
        wchar_t own[MAX_PATH];GetModuleFileNameW(NULL,own,MAX_PATH);std::wstring cmd=L"\""+std::wstring(own)+L"\" --restore-guard";
        STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION guard={};
        if(!CreateProcessW(own,&cmd[0],NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&guard)){fputs("FAIL guard start\n",live);fclose(live);return 5;}
        bool applied=resolution::Apply(cfg,true);Sleep(3000);resolution::SavedMode during;bool readDuring=resolution::Current(during);
        bool restored=applied?resolution::Restore():false;resolution::SavedMode after;bool readAfter=resolution::Current(after);
        bool changedOk=readDuring&&during.mode.dmPelsWidth==target.dmPelsWidth&&during.mode.dmPelsHeight==target.dmPelsHeight;
        bool restoredOk=restored&&readAfter&&after.mode.dmPelsWidth==before.mode.dmPelsWidth&&after.mode.dmPelsHeight==before.mode.dmPelsHeight&&after.mode.dmDisplayFrequency==before.mode.dmDisplayFrequency;
        fprintf(live,"%s real_display_switch_and_restore\nbefore=%lux%lu@%lu\nduring=%lux%lu@%lu\nafter=%lux%lu@%lu\n",applied&&changedOk&&restoredOk?"PASS":"FAIL",before.mode.dmPelsWidth,before.mode.dmPelsHeight,before.mode.dmDisplayFrequency,during.mode.dmPelsWidth,during.mode.dmPelsHeight,during.mode.dmDisplayFrequency,after.mode.dmPelsWidth,after.mode.dmPelsHeight,after.mode.dmDisplayFrequency);
        fclose(live);WaitForSingleObject(guard.hProcess,15000);CloseHandle(guard.hThread);CloseHandle(guard.hProcess);return applied&&changedOk&&restoredOk?0:1;
    }
    std::wstring report=std::wstring(folder)+L"\\test-results.txt";results=_wfopen(report.c_str(),L"wb");if(!results)return 2;
    WorkerRetry retry;
    retry.fail(100);
    Check(!retry.ready(4,5099)&&retry.ready(4,5100)&&retry.ready(0,101),"worker_retry_delay_and_stop");
    for(int n=0;n<10;++n)retry.fail(100);
    Check(retry.until==120100,"worker_retry_cap");
    retry={};
    Check(retry.ready(1,101)&&retry.delay==5,"worker_retry_reset");
    Check(HardwareMode(false,true,256,true)==4&&HardwareMode(false,true,257,true)==1&&HardwareMode(false,true,1,false)==3,"hardware_partial_modes");
    MissingGpuProbe probe;
    float absent[8]={};
    absent[0]=NAN;
    probe.pause(1,0);
    for(int n=0;n<6;++n)probe.observe(absent,100);
    Check(probe.pause(1,180099)&&!probe.pause(1,180100),"gpu_retry_expiry");
    {
        using namespace resolution;
        namespace color=resolution::icc;
        static std::wstring applied;
        static bool fail=false;
        static int changes=0;
        color::locate=[](const Config&,color::Target& t){t.id=L"mock";return true;};
        color::applyProfile=[](const color::Target&,const std::wstring& value){
            if(fail)return false;applied=value;++changes;return true;
        };
        color::readProfile=[](const color::Target&){return std::wstring(L"before.icm");};
        color::usable=[](const std::wstring& v){return !v.empty();};
        Config a,b;a.path=L"C:\\Mock\\Game.exe";b.path=L"D:\\Mock\\Game.exe";
        color::Target t;t.id=L"mock";
        color::write(color::defaultKey(t),L"");
        color::write(color::ruleKey(a),L"game.icc");
        color::sync(&a);
        Check(applied==L"game.icc"&&!color::read(L"Recovery").empty(),"icc_apply_and_journal");
        color::sync(&a);
        Check(changes==1,"icc_no_repeat");
        color::sync(&b);
        Check(applied==L"before.icm"&&color::pending.empty(),"icc_exact_path_auto_restore");
        color::write(color::defaultKey(t),L"desktop.icm");
        color::sync(&a);fail=true;color::sync(nullptr);
        Check(!color::pending.empty()&&color::retry,"icc_restore_failure_retained");
        fail=false;color::retry=0;color::active.clear();color::sync(nullptr);
        Check(applied==L"desktop.icm"&&color::read(L"Recovery").empty(),"icc_recover_explicit_default");
        color::write(color::ruleKey(a),L"");color::write(color::defaultKey(t),L"");
        color::sync(&a);Check(changes==4,"icc_disabled_no_write");
        Check(!color::valid(L"..\\bad.icc")&&!color::valid(L"bad.exe"),"icc_reject_paths");
        color::locate=color::resolve;color::applyProfile=color::set;color::readProfile=color::current;color::usable=color::valid;
    }
    {
        namespace l=latency;
        l::configure(0);
        Check(l::options()==0&&l::args().find(L"--no_track_gpu")!=std::wstring::npos,"latency_default_lean");
        l::configure(l::bit(l::Until)|l::bit(l::DisplayWait));
        l::schema(CsvRow("msUntilRenderComplete,msUntilDisplayed"));
        l::sample("2,0",100,5,true);
        Check(l::options()==0&&!isfinite(l::value(l::Until,100)),"v1_dropped_not_latency");
        l::sample("2,5",105,5);
        Check(l::value(l::DisplayWait,105)==3,"v1_lightweight_display_wait");
        l::configure(l::raw);
        Check(!l::options(),"raw_only_no_presentmon");
        l::configure(l::stats|l::bit(l::Display));
        Check(l::options()==1&&l::args().find(L"--no_track_input")!=std::wstring::npos,"display_no_input_gpu");
        l::configure((1u<<l::Mouse)-1);
        Check(l::options()==31&&l::args().find(L"--track_pc_latency")!=std::wstring::npos,"extended_options");
        l::schema(CsvRow("Application,MsCPUBusy,MsUntilDisplayed,MsRenderPresentLatency,MsGPULatency,MsPCLatency,MsAnimationError,MsClickToPhotonLatency"));
        l::sample("\"example,app\",5.2,4.8,1.8,7.2,NA,-3,19.5",500);
        Check(fabs(l::value(l::Display,500)-10)<.001&&fabs(l::value(l::DisplayWait,500)-3)<.001,"derived_display_latency");
        Check(fabs(l::value(l::AfterPresent,500)-2)<.001&&l::value(l::Error,500)==-3,"post_present_and_signed_error");
        Check(!isfinite(l::value(l::PC,500))&&l::value(l::Click,500)==19.5,"no_fake_pc_latency");
        Check(!isfinite(l::value(l::P99,500))&&!isfinite(l::value(l::Click,3101)),"latency_min_samples_and_expiry");
        l::reset();l::schema(CsvRow("MsCPUBusy,MsUntilDisplayed"));
        for(int i=1;i<=100;++i)l::sample("0,"+std::to_string(i),1000);
        Check(l::value(l::Mean,1000)==50.5&&l::value(l::P95,1000)==95&&l::value(l::P99,1000)==99,"latency_percentiles");
        Check(fabs(l::value(l::Jitter,1000)-28.86607)<.001,"latency_population_deviation");
        l::sample("1,NA",1100);Check(l::n==100,"dropped_no_display_sample");
        l::reset();Check(!isfinite(l::value(l::Mean,1200)),"latency_reset_on_stream_change");
        l::configure(l::bit(l::Outstanding));
        l::sample("1,15",1000,5);l::sample("1,10",1005,5);
        Check(l::value(l::Outstanding,1005)==1,"estimated_previous_display_pending");
        l::sample("1,5",1020,15);
        Check(l::value(l::Outstanding,1020)==0,"estimated_queue_drains");
        l::configure(0);
        Check(EnsureCaptureRuntime(true),"extended_runtime_extracts");
        auto savedSelection=sensorSelection;
        for(int i=80;i<=86;i++)sensorSelection[L"IndependentFrame_"+std::to_wstring(i)]=false;
        for(int i=0;i<l::Count;i++)sensorSelection[L"Timing_"+std::to_wstring(i)]=false;
        ConfigureTiming();
        Check(!l::wantFrames&&l::mask==0,"no_frame_metric_no_capture");
        sensorSelection[L"Timing_24"]=true;ConfigureTiming();
        Check(!l::wantFrames&&l::mask==l::bit(l::Mouse),"mouse_events_without_trace");
        sensorSelection[L"Timing_4"]=true;ConfigureTiming();
        Check(l::wantFrames&&(l::options()&16)&&!(l::options()&6),"pc_latency_without_gpu_or_raw_click_tracking");
        sensorSelection=savedSelection;ConfigureTiming();
        l::configure(l::bit(l::PC)|l::bit(l::Click));
        streams.clear();activeStream={42,"A"};pidColumn=msColumn=-1;
        ParseFrameLine("Application,ProcessID,SwapChainAddress,PresentRuntime,MsBetweenPresents,MsBetweenDisplayChange,MsPCLatency,MsClickToPhotonLatency");
        ParseFrameLine("game.exe,43,B,DXGI,10,10,42,45");
        Check(!l::updated[l::PC],"reject_other_process_latency");
        ParseFrameLine("game.exe,42,A,DXGI,10,10,9.25,10.5");
        Check(l::latest[l::PC]==9.25&&l::latest[l::Click]==10.5&&streams[activeStream].runtime==L"DXGI","extended_schema_and_target");
        l::configure(l::bit(l::PC));
        ParseFrameLine("game.exe,42,A,DXGI,10,10,8.75,11");
        Check(l::latest[l::PC]==8.75,"pc_only_fast_path");
        ParseFrameLine("game.exe,42,A,DXGI,10,10,NA,11");
        ParseFrameLine("game.exe,42,A,DXGI,10,10");
        ParseFrameLine("game.exe,43,B,DXGI,10,10,99,11");
        Check(l::latest[l::PC]==8.75,"pc_only_ignore_invalid_and_unrelated");
        ParseFrameLine("\"game.exe\",42,A,DXGI,10,10,7.25,11");
        Check(l::latest[l::PC]==7.25,"pc_only_quoted_fallback");
        l::configure(0);streams.clear();activeStream={};frameTimes.clear();totalFrames=0;totalMs=0;
    }
    POINT saved={0,1644};
    Check(FitOverlay(saved,{0,0,1440,1080},700,420).y==660,"overlay_game_bounds");
    Check(FitOverlay(saved,{0,0,3840,2112},700,420).y==1644,"overlay_restore_desktop");
    Check(FitOverlay({1250,900},{0,0,1440,1040},700,420).x==740,"overlay_partial");
    Check(FitOverlay({-900,0},{-1920,0,0,1080},700,420).x==-900,"overlay_negative_monitor");
    Check(FitOverlay(saved,{0,0,640,360},700,420).y==0,"overlay_oversize");
    PolicyTests();DisplayTests();ProcessTests();ForegroundRuleTests();FrameTests();UiTests();TimingGraphTests();
    fprintf(results,"SUMMARY passed=%u failed=%u\n",passed,failed);fclose(results);printf("passed=%u failed=%u\n",passed,failed);return failed?1:0;
}
