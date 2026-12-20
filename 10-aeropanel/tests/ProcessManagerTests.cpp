#define UNICODE
#define _UNICODE
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

static unsigned snapshots=0;
static HANDLE countSnapshot(DWORD flags,DWORD pid){
 ++snapshots;
 return CreateToolhelp32Snapshot(flags,pid);
}

#define CreateToolhelp32Snapshot countSnapshot
#define AS_PLUGIN
#include "../src/ProcessManager.cpp"
#undef CreateToolhelp32Snapshot

namespace fs=std::filesystem;
static void require(bool success,const char* what){
 if(!success)throw std::runtime_error(what);
}

struct Sandbox{
 fs::path dir=fs::temp_directory_path()/
  (L"AeroProcessManagerTests-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
 Sandbox(){require(fs::create_directory(dir),"create fixture root");}
 ~Sandbox(){
  std::error_code ec;
  fs::remove(dir/L"target"/L"RuleTarget.exe",ec);
  fs::remove(dir/L"other"/L"RuleTarget.exe",ec);
  fs::remove(dir/L"second"/L"SecondTarget.exe",ec);
  fs::remove(dir/L"target",ec);
  fs::remove(dir/L"other",ec);
  fs::remove(dir/L"second",ec);
  fs::remove(dir,ec);
 }
};

struct Child{
 PROCESS_INFORMATION pi={};
 void stop(){
  if(!pi.hProcess)return;
  if(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT)TerminateProcess(pi.hProcess,0);
  WaitForSingleObject(pi.hProcess,5000);
  CloseHandle(pi.hProcess);
  pi={};
 }
 ~Child(){stop();}
 void start(const fs::path& exe){
  std::wstring args=L"\""+exe.native()+L"\" --fixture";
  STARTUPINFOW si={sizeof(si)};
  require(CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,
   CREATE_NO_WINDOW|NORMAL_PRIORITY_CLASS,nullptr,nullptr,&si,&pi)!=FALSE,"start fixture");
  CloseHandle(pi.hThread);
  pi.hThread=nullptr;
 }
 DWORD_PTR affinity()const{
  DWORD_PTR a=0,b=0;
  require(GetProcessAffinityMask(pi.hProcess,&a,&b)!=FALSE,"read fixture affinity");
  return a;
 }
 DWORD priority()const{return GetPriorityClass(pi.hProcess);}
};

static void expectScans(unsigned n,const char* what){
 snapshots=0;
 rulesTick();
 require(snapshots==n,what);
}

int wmain(int argc,wchar_t** argv){
 if(argc==2&&std::wstring(argv[1])==L"--fixture"){Sleep(45000);return 0;}
 try{
  expectScans(0,"empty rules should not enumerate");
  rules.push_back({L"C:\\AeroProcessManagerTestAbsent0.exe",1,1,false});
  expectScans(0,"disabled rules should not enumerate");
  rules[0].enabled=true;
  expectScans(1,"one missing target should enumerate once");
  for(unsigned i=1;i<5;++i)
   rules.push_back({L"C:\\AeroProcessManagerTestAbsent"+std::to_wstring(i)+L".exe",1,1,true});
  expectScans(1,"five missing targets should share one enumeration");
  expectScans(1,"a new tick should take a fresh snapshot");
  rules.clear();

  if(GetActiveProcessorGroupCount()!=1){
   std::puts("ProcessManager scan checks passed; affinity fixture skipped on multiple processor groups.");
   return 0;
  }
  Sandbox sandbox;
  const auto base=sandbox.dir;
  const auto targetExe=base/L"target"/L"RuleTarget.exe";
  const auto otherExe=base/L"other"/L"RuleTarget.exe";
  const auto secondExe=base/L"second"/L"SecondTarget.exe";
  for(const auto& exe:{targetExe,otherExe,secondExe}){
   fs::create_directory(exe.parent_path());
   fs::copy_file(argv[0],exe);
  }
  Child target,other,second;
  other.start(otherExe);
  target.start(targetExe);
  second.start(secondExe);
  const auto original=target.affinity(),otherOriginal=other.affinity(),secondOriginal=second.affinity();
  const auto bit=original&(~original+1),secondBit=secondOriginal&(~secondOriginal+1);
  const auto caseVariant=(targetExe.parent_path()/L"RULETARGET.EXE").native();
  rules.push_back({caseVariant,bit,1,true});
  rules.push_back({secondExe.native(),secondBit,1,true});
  expectScans(1,"two live targets should be acquired from the same snapshot");
  require(rules[0].pid==target.pi.dwProcessId&&target.affinity()==bit&&
   target.priority()==BELOW_NORMAL_PRIORITY_CLASS,"apply matching full path and case-insensitive name");
  require(other.affinity()==otherOriginal&&other.priority()==NORMAL_PRIORITY_CLASS,"leave same-name wrong path unchanged");
  require(rules[1].pid==second.pi.dwProcessId&&second.affinity()==secondBit&&
   second.priority()==BELOW_NORMAL_PRIORITY_CLASS,"apply second rule on same tick");
  expectScans(0,"held live targets should not enumerate");
  target.stop();
  target.start(targetExe);
  expectScans(1,"a restarted target should trigger a fresh snapshot");
  require(rules[0].pid==target.pi.dwProcessId&&target.affinity()==bit&&
   target.priority()==BELOW_NORMAL_PRIORITY_CLASS,"reapply to restarted target");
  for(auto& r:rules)ruleRestore(r);
  require(!rules[0].handle&&!rules[1].handle&&target.affinity()==original&&
   target.priority()==NORMAL_PRIORITY_CLASS&&second.affinity()==secondOriginal&&
   second.priority()==NORMAL_PRIORITY_CLASS,"restore original priority and affinity");
  std::puts("ProcessManager scan, path matching, restart and restoration checks passed.");
  return 0;
 }catch(const std::exception& e){
  std::fprintf(stderr,"ProcessManager test failed: %s\n",e.what());
  return 1;
 }
}
