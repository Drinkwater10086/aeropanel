#define AS_PLUGIN
#include "../src/ProcessManager.cpp"
#include <cstdio>
#include <psapi.h>
static int failures;static void check(bool ok,const char* label){printf("%s %s\n",ok?"PASS":"FAIL",label);if(!ok)failures++;}
static PROCESS_INFORMATION child(const std::wstring& file){STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi={};std::wstring cmd=L"\""+file+L"\" --child";CreateProcessW(file.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);return pi;}
static bool state(HANDLE h,DWORD p,DWORD_PTR m){DWORD_PTR a,b;return GetPriorityClass(h)==p&&GetProcessAffinityMask(h,&a,&b)&&a==m;}
static void choose(DWORD pid,const std::wstring& file,DWORD_PTR mask,int priority){
 rows={{pid,L"Game",file}};SendMessageW(list,LB_RESETCONTENT,0,0);SendMessageW(list,LB_ADDSTRING,0,(LPARAM)L"Game");SendMessageW(list,LB_SETCURSEL,0,0);
 SendMessageW(combo,CB_SETCURSEL,priority,0);for(int i=0;i<64;i++)SendMessageW(cores[i],BM_SETCHECK,mask&(1ULL<<i)?BST_CHECKED:BST_UNCHECKED,0);
}
int wmain(int argc,wchar_t** argv){
 if(argc>1){Sleep(60000);return 0;}
 wchar_t own[32768];GetModuleFileNameW(nullptr,own,32768);std::wstring root=own;root=root.substr(0,root.find_last_of(L"\\/"));
 ini=root+L"\\fixture.ini";
 auto aFile=root+L"\\GameA.exe",bFile=root+L"\\GameB.exe";
 CopyFileW(own,aFile.c_str(),FALSE);CopyFileW(own,bFile.c_str(),FALSE);
 auto a=child(aFile);auto b=child(bFile);if(!a.hProcess||!b.hProcess)return 3;
 DWORD_PTR full,sys;GetProcessAffinityMask(a.hProcess,&full,&sys);DWORD_PTR one=full&(~full+1);
 DWORD orig=GetPriorityClass(a.hProcess),origB=GetPriorityClass(b.hProcess);
 WNDCLASSW wc={};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=proc;wc.lpszClassName=L"FixTests";RegisterClassW(&wc);
 HWND h=CreateWindowW(wc.lpszClassName,L"isolated tests",WS_OVERLAPPED,0,0,830,870,nullptr,nullptr,wc.hInstance,nullptr);
 rules.clear();rules.push_back({aFile,one,3,true});rulesTick();
 check(state(a.hProcess,ABOVE_NORMAL_PRIORITY_CLASS,one),"rule initial application");
 choose(a.dwProcessId,aFile,full,2);
 check(apply(false)&&held&&!rules[0].handle,"manual takes existing ownership");
 check(oldPriority==orig&&oldMask==full,"manual retains pre-rule originals");
 rules.push_back({bFile,one,3,true});rulesTick();
 check(state(b.hProcess,ABOVE_NORMAL_PRIORITY_CLASS,one),"other rules continue during manual override");
 check(state(a.hProcess,NORMAL_PRIORITY_CLASS,full),"manual override retained while other rule runs");
 for(auto&r:rules)ruleRestore(r);restore();
 check(state(a.hProcess,orig,full)&&state(b.hProcess,origB,full),"exit restore returns both true originals");
 rulesTick();check(state(a.hProcess,ABOVE_NORMAL_PRIORITY_CLASS,one),"automatic rule resumes after manual restore");
 for(auto&r:rules)ruleRestore(r);rules.clear();
 check(saveRules(),"atomic save success");
 WritePrivateProfileStringW(L"Keep",L"Value",L"original",ini.c_str());
 SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_READONLY);
 rules.push_back({aFile,one,3,true});
 check(!saveRules(),"read-only save fails");
 check(GetPrivateProfileIntW(L"Rules",L"Count",999,ini.c_str())==0,"failed save leaves old rules intact");
 SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_NORMAL);
 HANDLE lock=CreateFileW(ini.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
 check(lock!=INVALID_HANDLE_VALUE,"replace-failure fixture opens");
 check(!saveRules(),"locked destination fails atomic replace");
 check(GetPrivateProfileIntW(L"Rules",L"Count",999,ini.c_str())==0,"failed replacement leaves old rules intact");
 if(lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);
 check(saveRules(),"saving succeeds again after unlocking");
 auto normal=ini;ini=root+L"\\nonexistent\\fixture.ini";
 choose(a.dwProcessId,aFile,one,3);
 check(!apply(true),"manual apply and save reports write failure");
 wchar_t text[512];GetWindowTextW(status,text,512);
 check(wcsstr(text,L"保存失败")!=nullptr,"write failure visible in status");
 restore();ini=normal;rules.clear();
 DWORD before,after;GetProcessHandleCount(GetCurrentProcess(),&before);
 for(int i=0;i<100;i++)check(!adoptParent(GetCurrentProcessId()),"reject parent from unrelated path");
 GetProcessHandleCount(GetCurrentProcess(),&after);check(after<=before,"rejected parent adoption does not leak handles");
 for(int i=0;i<30;i++){
  rules.push_back({aFile,one,3,true});rulesTick();choose(a.dwProcessId,aFile,full,2);apply(false);
  for(auto&r:rules)ruleRestore(r);restore();rules.clear();
 }
 check(state(a.hProcess,orig,full),"repeated ownership transitions restore");
 GetProcessHandleCount(GetCurrentProcess(),&after);check(after<=before,"ownership transitions do not leak handles");
 DestroyWindow(h);TerminateProcess(a.hProcess,0);TerminateProcess(b.hProcess,0);
 for(HANDLE x:{a.hProcess,a.hThread,b.hProcess,b.hThread})CloseHandle(x);
 DeleteFileW(ini.c_str());DeleteFileW(aFile.c_str());DeleteFileW(bFile.c_str());
 printf("failures=%d\n",failures);return failures?1:0;
}

