#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <algorithm>
#include <map>
struct Entry{DWORD pid;std::wstring name,path;};
static std::vector<Entry> rows;
static HWND win,list,combo,status;static HWND cores[64];
static bool rulesLoaded=false,uiCreated=false;
static bool background=false,quitting=false;static HANDLE parentProcess=nullptr;
static bool watching=false;static DWORD watchedPid=0;static std::wstring targetPath;static DWORD_PTR targetMask=0;static int targetPriority=2;
static DWORD selected;static HANDLE held;static DWORD oldPriority;static DWORD_PTR oldMask;static std::wstring ini;
static DWORD levels[]={IDLE_PRIORITY_CLASS,BELOW_NORMAL_PRIORITY_CLASS,NORMAL_PRIORITY_CLASS,ABOVE_NORMAL_PRIORITY_CLASS,HIGH_PRIORITY_CLASS,REALTIME_PRIORITY_CLASS};
static void note(const std::wstring&s){SetWindowTextW(status,s.c_str());}
static std::wstring path(HANDLE h){wchar_t s[32768];DWORD n=32768;return QueryFullProcessImageNameW(h,0,s,&n)?std::wstring(s,n):L"";}
static void restore(){
 if(!held)return;
 bool alive=WaitForSingleObject(held,0)==WAIT_TIMEOUT,ok=true;
 if(alive){
  DWORD_PTR a,b;
  if(!GetProcessAffinityMask(held,&a,&b)||!SetProcessAffinityMask(held,oldMask))ok=false;
  if(!SetPriorityClass(held,oldPriority))ok=false;
 }
 if(ok){CloseHandle(held);held=nullptr;note(L"原优先级和核心分配已恢复。");}
 else note(L"恢复失败，请保持窗口打开并重试。错误 "+std::to_wstring(GetLastError()));
}

static void topology(){
 DWORD size=0;GetLogicalProcessorInformationEx(RelationProcessorCore,nullptr,&size);
 std::vector<BYTE> data(size);unsigned physical=0,logical=0;
 if(size&&GetLogicalProcessorInformationEx(RelationProcessorCore,(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)data.data(),&size)){
  unsigned offset=0;
  while(offset<size){
   auto info=(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(data.data()+offset);
   if(!info->Size)break;
   if(info->Relationship==RelationProcessorCore){
    for(WORD g=0;g<info->Processor.GroupCount;g++){
     auto m=info->Processor.GroupMask[g];
     for(unsigned j=0;j<64;j++)if(m.Mask&(1ULL<<j)){
      logical++;
      if(m.Group==0){auto label=std::to_wstring(j)+L" C"+std::to_wstring(physical);SetWindowTextW(cores[j],label.c_str());}
     }
    }physical++;
   }offset+=info->Size;
  }
 }
 wchar_t cpu[256]={};DWORD bytes=sizeof(cpu);
 RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",L"ProcessorNameString",RRF_RT_REG_SZ,nullptr,cpu,&bytes);
 std::wstring title=std::wstring(cpu)+L" · "+std::to_wstring(physical)+L" 核 / "+std::to_wstring(logical)+L" 线程";
 SetWindowTextW(GetDlgItem(win,19),title.c_str());
 DWORD_PTR a=0,b=0;GetProcessAffinityMask(GetCurrentProcess(),&a,&b);
 for(unsigned j=0;j<64;j++)EnableWindow(cores[j],(b&(1ULL<<j))!=0);
}
static void refresh(){
 rows.clear();SendMessageW(list,LB_RESETCONTENT,0,0);
 HANDLE s=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);PROCESSENTRY32W e={sizeof(e)};
 if(s!=INVALID_HANDLE_VALUE){
 if(Process32FirstW(s,&e))do{
 if(!e.th32ProcessID)continue;
 HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,e.th32ProcessID);
 Entry a={e.th32ProcessID,e.szExeFile,h?path(h):L""};if(h)CloseHandle(h);
 rows.push_back(a);
 }while(Process32NextW(s,&e));CloseHandle(s);
 }
 std::sort(rows.begin(),rows.end(),[](auto&a,auto&b){return _wcsicmp(a.name.c_str(),b.name.c_str())<0;});
 for(auto&a:rows){auto s=a.name+L"   PID "+std::to_wstring(a.pid);SendMessageW(list,LB_ADDSTRING,0,(LPARAM)s.c_str());}
 selected=0;note(L"选择进程后读取当前优先级和核心分配。");
}
static Entry* pick(){int i=(int)SendMessageW(list,LB_GETCURSEL,0,0);return i>=0&&i<(int)rows.size()?&rows[i]:nullptr;}
static void read(){
 auto e=pick();if(!e)return;selected=e->pid;
 HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,selected);DWORD_PTR a=0,b=0;
 if(!h||!GetProcessAffinityMask(h,&a,&b)){if(h)CloseHandle(h);note(L"无法读取该进程，可能需要管理员权限。");return;}
 DWORD p=GetPriorityClass(h);for(int i=0;i<6;i++)if(levels[i]==p)SendMessageW(combo,CB_SETCURSEL,i,0);
 for(int i=0;i<64;i++){EnableWindow(cores[i],(b&(DWORD_PTR(1)<<i))!=0);SendMessageW(cores[i],BM_SETCHECK,(a&(DWORD_PTR(1)<<i))?BST_CHECKED:BST_UNCHECKED,0);}
 e->path=path(h);CloseHandle(h);note(e->path.empty()?L"无法读取路径":e->path);
}
static void takeRuleOwnership(DWORD pid);
static bool saveManual(const std::wstring& exe,DWORD_PTR mask,int priority);
static DWORD excludedManualPid=0;
static bool apply(bool save){
 auto e=pick();if(!e)return false;
 int index=(int)SendMessageW(combo,CB_GETCURSEL,0,0);if(index<0)return false;
 DWORD_PTR mask=0;for(int i=0;i<64;i++)if(IsWindowEnabled(cores[i])&&SendMessageW(cores[i],BM_GETCHECK,0,0)==BST_CHECKED)mask|=DWORD_PTR(1)<<i;
 if(!mask){note(L"至少选择一个逻辑核心。");return false;}
 if(index==5&&MessageBoxW(win,L"实时优先级可能使鼠标、音频和系统任务无法及时运行。确定应用？",L"实时优先级",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return false;
 if(GetActiveProcessorGroupCount()>1){note(L"该预览版暂不修改多处理器组系统。");return false;}
 if(held&&GetProcessId(held)!=e->pid){restore();if(held)return false;}
 if(!held)takeRuleOwnership(e->pid);
 HANDLE h=held?held:OpenProcess(PROCESS_SET_INFORMATION|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,e->pid);
 if(!h){note(L"打开失败，错误 "+std::to_wstring(GetLastError()));return false;}
 if(!e->path.empty()&&_wcsicmp(path(h).c_str(),e->path.c_str())){if(h!=held)CloseHandle(h);note(L"目标进程已变化，请刷新列表。");return false;}
 DWORD_PTR before,system;DWORD priority=GetPriorityClass(h);
 if(!priority||!GetProcessAffinityMask(h,&before,&system)){if(h!=held)CloseHandle(h);note(L"读取原值失败。");return false;}
 if(!SetProcessAffinityMask(h,mask)){if(h!=held)CloseHandle(h);note(L"核心分配失败，错误 "+std::to_wstring(GetLastError()));return false;}
 if(!SetPriorityClass(h,levels[index])){SetProcessAffinityMask(h,before);if(h!=held)CloseHandle(h);note(L"优先级失败，已尝试回滚。");return false;}
 if(!held){held=h;oldMask=before;oldPriority=priority;}
 DWORD_PTR actual,unused;GetProcessAffinityMask(h,&actual,&unused);
 if(actual!=mask||GetPriorityClass(h)!=levels[index]){restore();note(L"回读不符，已尝试恢复。");return false;}
 if(save&&!e->path.empty()&&!saveManual(e->path,mask,index)){
  note(L"当前设置已应用，但保存失败，错误 "+std::to_wstring(GetLastError())+L"。退出时仍会恢复原值。");return false;
 }
 note(save?L"已应用并保存。再次选择进程后可点“加载规则”。":L"已应用并回读验证。退出时恢复原值。");return true;
}

static const wchar_t* exeName(const std::wstring& exe){
 return exe.c_str()+(exe.find_last_of(L"\\/")+1);
}
struct ExeNameLess{
 using is_transparent=void;
 bool operator()(const std::wstring& a,const std::wstring& b)const{return _wcsicmp(a.c_str(),b.c_str())<0;}
 bool operator()(const std::wstring& a,const wchar_t* b)const{return _wcsicmp(a.c_str(),b)<0;}
 bool operator()(const wchar_t* a,const std::wstring& b)const{return _wcsicmp(a,b.c_str())<0;}
};
class RuleScan{
 std::map<std::wstring,std::vector<DWORD>,ExeNameLess> byName;
 bool scanned=false;
 void scan(){
  if(scanned)return;
  scanned=true;
  HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
  if(snap==INVALID_HANDLE_VALUE)return; // Retry on the next timer tick.
  PROCESSENTRY32W entry={sizeof(entry)};
  const DWORD self=GetCurrentProcessId();
  if(Process32FirstW(snap,&entry))do{
   if(entry.th32ProcessID==self)continue;
   auto it=byName.find(entry.szExeFile);
   if(it!=byName.end())it->second.push_back(entry.th32ProcessID);
  }while(Process32NextW(snap,&entry));
  CloseHandle(snap);
 }
public:
 void add(const std::wstring& exe){byName.try_emplace(exeName(exe));}
 const std::vector<DWORD>& candidates(const std::wstring& exe){
  static const std::vector<DWORD> none;
  auto it=byName.find(exeName(exe));
  if(it==byName.end())return none;
  scan(); // Do not enumerate when all enabled rules still hold live targets.
  return it->second;
 }
};
static void tick(RuleScan& scan){
 if(!watching||targetPath.empty())return;
 if(held&&watchedPid&&WaitForSingleObject(held,0)==WAIT_TIMEOUT)return;
 if(held){restore();if(held)return;}
 watchedPid=0;
 for(DWORD pid:scan.candidates(targetPath)){
  if(pid==excludedManualPid)continue;
  HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_SET_INFORMATION|SYNCHRONIZE,FALSE,pid);
  if(!h)continue;
  if(_wcsicmp(path(h).c_str(),targetPath.c_str())){CloseHandle(h);continue;}
  DWORD_PTR a,b;DWORD original=GetPriorityClass(h);
  if(!original||!GetProcessAffinityMask(h,&a,&b)||!targetMask||(targetMask&~b)||GetActiveProcessorGroupCount()>1){CloseHandle(h);note(L"规则与 CPU 不兼容，未应用。");break;}
  if(SetProcessAffinityMask(h,targetMask)){
   if(SetPriorityClass(h,levels[targetPriority])){held=h;oldMask=a;oldPriority=original;watchedPid=pid;note(L"监听已应用 PID "+std::to_wstring(watchedPid));break;}
   SetProcessAffinityMask(h,a);
  }
  CloseHandle(h);note(L"目标拒绝设置，将在下一轮重试。");break;
 }
}

struct Rule{std::wstring exe;DWORD_PTR mask;int priority;bool enabled;HANDLE handle=nullptr;DWORD originalPriority=0;DWORD_PTR originalMask=0;DWORD pid=0;};
static std::vector<Rule> rules;static HWND ruleList,exeEdit,enabledBox;static int editing=-1;
static void showRules(){
 SendMessageW(ruleList,LB_RESETCONTENT,0,0);
 for(auto&r:rules){
 auto text=(r.enabled?L"[启用] ":L"[停用] ")+r.exe+L" | 核心掩码 "+std::to_wstring(r.mask)+L" | 优先级 "+std::to_wstring(r.priority);
 SendMessageW(ruleList,LB_ADDSTRING,0,(LPARAM)text.c_str());
 }
}
template<class Writer> static bool commitSettings(Writer write){
 static unsigned counter=0;
 auto temp=ini+L".tmp-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++counter);
 if(GetFileAttributesW(ini.c_str())!=INVALID_FILE_ATTRIBUTES&&!CopyFileW(ini.c_str(),temp.c_str(),TRUE))return false;
 bool written=write(temp);
 if(written)WritePrivateProfileStringW(nullptr,nullptr,nullptr,temp.c_str());
 if(!written||!MoveFileExW(temp.c_str(),ini.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
  DWORD error=GetLastError();SetFileAttributesW(temp.c_str(),FILE_ATTRIBUTE_NORMAL);DeleteFileW(temp.c_str());SetLastError(error);return false;
 }
 return true;
}
static bool saveManual(const std::wstring& exe,DWORD_PTR mask,int priority){
 return commitSettings([&](const std::wstring& f){
  return WritePrivateProfileStringW(exe.c_str(),L"Mask",std::to_wstring(mask).c_str(),f.c_str())&&
         WritePrivateProfileStringW(exe.c_str(),L"Priority",std::to_wstring(priority).c_str(),f.c_str());
 });
}
static bool saveRules(){
 bool ok=commitSettings([&](const std::wstring& f){
 if(!WritePrivateProfileStringW(L"Rules",L"Count",std::to_wstring(rules.size()).c_str(),f.c_str()))return false;
 for(size_t i=0;i<rules.size();i++){auto key=L"Rule"+std::to_wstring(i);auto&r=rules[i];
 if(!WritePrivateProfileStringW(key.c_str(),L"Exe",r.exe.c_str(),f.c_str())||
 !WritePrivateProfileStringW(key.c_str(),L"Mask",std::to_wstring(r.mask).c_str(),f.c_str())||
 !WritePrivateProfileStringW(key.c_str(),L"Priority",std::to_wstring(r.priority).c_str(),f.c_str())||
 !WritePrivateProfileStringW(key.c_str(),L"Enabled",r.enabled?L"1":L"0",f.c_str()))return false;
 }return true;
 });
 showRules();return ok;
}
static void takeRuleOwnership(DWORD pid){
 for(auto&r:rules)if(r.handle&&GetProcessId(r.handle)==pid){
  held=r.handle;oldPriority=r.originalPriority;oldMask=r.originalMask;r.handle=nullptr;r.pid=0;return;
 }
}
static void ruleRestore(Rule&r){
 HANDLE manual=held;DWORD p=oldPriority;DWORD_PTR m=oldMask;
 held=r.handle;oldPriority=r.originalPriority;oldMask=r.originalMask;restore();r.handle=held;
 held=manual;oldPriority=p;oldMask=m;
}
static void rulesTick(){
 if(held&&WaitForSingleObject(held,0)==WAIT_OBJECT_0)restore();
 HANDLE manual=held;DWORD manualPriority=oldPriority;DWORD_PTR manualMask=oldMask;
 excludedManualPid=manual?GetProcessId(manual):0;
 RuleScan scan;
 for(const auto& r:rules)if(r.enabled)scan.add(r.exe);
 auto manualPath=manual?path(manual):std::wstring();
 for(auto&r:rules){
 if(!r.enabled||(!manualPath.empty()&&!_wcsicmp(manualPath.c_str(),r.exe.c_str())))continue;
 held=r.handle;oldPriority=r.originalPriority;oldMask=r.originalMask;watchedPid=r.pid;
 watching=true;targetPath=r.exe;targetMask=r.mask;targetPriority=r.priority;tick(scan);
 r.handle=held;r.originalPriority=oldPriority;r.originalMask=oldMask;r.pid=watchedPid;held=nullptr;
 }
 held=manual;oldPriority=manualPriority;oldMask=manualMask;excludedManualPid=0;
}
static void loadRules(){
 if(rulesLoaded){showRules();return;}rulesLoaded=true;
 unsigned n=GetPrivateProfileIntW(L"Rules",L"Count",0,ini.c_str());
 for(unsigned i=0;i<n;i++){auto k=L"Rule"+std::to_wstring(i);wchar_t exe[32768],mask[64];
 GetPrivateProfileStringW(k.c_str(),L"Exe",L"",exe,32768,ini.c_str());GetPrivateProfileStringW(k.c_str(),L"Mask",L"0",mask,64,ini.c_str());
 int p=GetPrivateProfileIntW(k.c_str(),L"Priority",2,ini.c_str());auto m=_wcstoui64(mask,nullptr,10);
 if(*exe&&m&&p>=0&&p<5)rules.push_back({exe,(DWORD_PTR)m,p,GetPrivateProfileIntW(k.c_str(),L"Enabled",0,ini.c_str())!=0});
 }showRules();
}
static HWND control(const wchar_t*c,const wchar_t*t,int id,int x,int y,int w,int h,DWORD style){
 return CreateWindowW(c,t,WS_CHILD|WS_VISIBLE|style,x,y,w,h,win,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
}
static bool adoptParent(DWORD pid){
 HANDLE h=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
 if(!h)return false;
 wchar_t own[32768];GetModuleFileNameW(nullptr,own,32768);
 std::wstring root=own;root=root.substr(0,root.find_last_of(L"\\/"));root=root.substr(0,root.find_last_of(L"\\/"))+L"\\AeroPanel.exe";
 if(_wcsicmp(path(h).c_str(),root.c_str())||WaitForSingleObject(h,0)!=WAIT_TIMEOUT){CloseHandle(h);return false;}
 if(parentProcess)CloseHandle(parentProcess);parentProcess=h;return true;
}
static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){
 if(m==WM_CREATE){
 win=h;
 if(background){loadRules();SetTimer(h,1,1000,nullptr);return 0;}
 uiCreated=true;list=control(L"LISTBOX",L"",10,12,12,305,455,WS_BORDER|WS_VSCROLL|LBS_NOTIFY);
 control(L"BUTTON",L"刷新进程",11,12,477,140,30,0);
 control(L"STATIC",L"",19,333,12,460,40,0);
 combo=control(L"COMBOBOX",L"",12,333,57,250,180,CBS_DROPDOWNLIST);
 for(auto n:{L"低",L"低于正常",L"正常",L"高于正常",L"高",L"实时"})SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)n);
 control(L"STATIC",L"允许使用的逻辑处理器（CPU 编号）",0,333,82,450,24,0);
 for(int i=0;i<64;i++)cores[i]=control(L"BUTTON",std::to_wstring(i).c_str(),100+i,333+(i%8)*57,112+(i/8)*30,54,25,BS_AUTOCHECKBOX);
 control(L"BUTTON",L"全选",13,333,365,100,30,0);control(L"BUTTON",L"应用",14,445,365,100,30,0);
 control(L"BUTTON",L"应用并保存",15,557,365,120,30,0);control(L"BUTTON",L"恢复原值",16,689,365,100,30,0);
 control(L"BUTTON",L"加载规则",17,333,410,120,30,0);
 
 status=control(L"STATIC",L"",18,333,460,455,70,0);
 control(L"STATIC",L"保存规则后可监听选定路径 · 后台保持 · 退出窗口停止并恢复",0,333,540,470,25,0);
 
 ruleList=control(L"LISTBOX",L"",30,12,580,780,150,WS_BORDER|WS_VSCROLL|WS_HSCROLL|LBS_NOTIFY);
 exeEdit=control(L"EDIT",L"",31,12,740,620,28,WS_BORDER|ES_AUTOHSCROLL);
 control(L"BUTTON",L"选择 EXE",32,645,740,140,28,0);
 enabledBox=control(L"BUTTON",L"启用规则",33,12,780,110,30,BS_AUTOCHECKBOX);SendMessageW(enabledBox,BM_SETCHECK,BST_CHECKED,0);
 control(L"BUTTON",L"新建",34,135,780,100,30,0);control(L"BUTTON",L"添加 / 更新规则",35,245,780,170,30,0);control(L"BUTTON",L"删除所选",36,430,780,130,30,0);
 refresh();topology();loadRules();SetTimer(h,1,1000,nullptr);return 0;
 }
 if(m==WM_APP+42){return adoptParent((DWORD)w)?1:0;}
 if(m==WM_APP+41){if(!uiCreated){background=false;SendMessageW(h,WM_CREATE,0,0);}ShowWindow(h,SW_RESTORE);SetForegroundWindow(h);return 0;}
 if(m==WM_APP+40){quitting=true;PostMessageW(h,WM_CLOSE,0,0);return 0;}
 if(m==WM_TIMER){if(parentProcess&&WaitForSingleObject(parentProcess,0)==WAIT_OBJECT_0){quitting=true;PostMessageW(h,WM_CLOSE,0,0);return 0;}rulesTick();return 0;}
 if(m==WM_COMMAND){
 switch(LOWORD(w)){
 case 30:if(HIWORD(w)==LBN_SELCHANGE){
 int i=(int)SendMessageW(ruleList,LB_GETCURSEL,0,0);if(i<0||i>=(int)rules.size())break;editing=i;auto&r=rules[i];
 SetWindowTextW(exeEdit,r.exe.c_str());SendMessageW(enabledBox,BM_SETCHECK,r.enabled?BST_CHECKED:BST_UNCHECKED,0);
 SendMessageW(combo,CB_SETCURSEL,r.priority,0);for(int j=0;j<64;j++)SendMessageW(cores[j],BM_SETCHECK,r.mask&(1ULL<<j)?BST_CHECKED:BST_UNCHECKED,0);
 }break;
 case 32:{wchar_t file[32768]={};OPENFILENAMEW of={sizeof(of)};of.hwndOwner=h;of.lpstrFilter=L"EXE\0*.exe\0";of.lpstrFile=file;of.nMaxFile=32768;of.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;if(GetOpenFileNameW(&of))SetWindowTextW(exeEdit,file);break;}
 case 34:editing=-1;SetWindowTextW(exeEdit,L"");SendMessageW(ruleList,LB_SETCURSEL,-1,0);topology();break;
 case 35:{wchar_t exe[32768];GetWindowTextW(exeEdit,exe,32768);DWORD_PTR mask=0;for(int j=0;j<64;j++)if(IsWindowEnabled(cores[j])&&SendMessageW(cores[j],BM_GETCHECK,0,0)==BST_CHECKED)mask|=1ULL<<j;
 int p=(int)SendMessageW(combo,CB_GETCURSEL,0,0);
 if(!*exe||GetFileAttributesW(exe)==INVALID_FILE_ATTRIBUTES||wcslen(exe)<5||_wcsicmp(exe+wcslen(exe)-4,L".exe")||!mask||p<0||p>4){note(L"请选择有效 EXE、至少一个核心及非实时优先级。");break;}
 bool duplicate=false;for(int j=0;j<(int)rules.size();j++)if(j!=editing&&!_wcsicmp(exe,rules[j].exe.c_str()))duplicate=true;
 if(duplicate){note(L"相同路径已有规则，请选中编辑。");break;}
 Rule r={exe,mask,p,SendMessageW(enabledBox,BM_GETCHECK,0,0)==BST_CHECKED};
 auto backup=rules;
 if(editing>=0){ruleRestore(rules[editing]);if(rules[editing].handle)break;backup[editing]=rules[editing];rules[editing]=r;}else{rules.push_back(r);editing=(int)rules.size()-1;}
 if(!saveRules()){DWORD error=GetLastError();rules=backup;editing=-1;showRules();note(L"保存失败，已撤销规则修改。错误 "+std::to_wstring(error));break;}
 note(L"规则已保存，启用项自动监听完整 EXE 路径。");break;}
 case 36:if(editing>=0&&editing<(int)rules.size()){ruleRestore(rules[editing]);if(rules[editing].handle)break;auto backup=rules;rules.erase(rules.begin()+editing);editing=-1;if(!saveRules()){DWORD error=GetLastError();rules=backup;showRules();note(L"删除规则保存失败，已撤销。错误 "+std::to_wstring(error));}}break;

 case 10:if(HIWORD(w)==LBN_SELCHANGE)read();break;
 case 11:refresh();topology();break;
 case 20:{
 auto e=pick();if(!e||e->path.empty())break;
 if(held){restore();if(held)break;}
 wchar_t v[64];GetPrivateProfileStringW(e->path.c_str(),L"Mask",L"0",v,64,ini.c_str());
 targetMask=_wcstoui64(v,nullptr,10);targetPriority=GetPrivateProfileIntW(e->path.c_str(),L"Priority",2,ini.c_str());
 if(!targetMask||targetPriority<0||targetPriority>4){note(L"请先保存非实时优先级的核心分配规则。");break;}
 targetPath=e->path;watching=true;watchedPid=0;RuleScan scan;scan.add(targetPath);tick(scan);break;}
 case 21:watching=false;watchedPid=0;restore();note(L"监听已停止。");break;
 case 13:for(auto c:cores)if(IsWindowEnabled(c))SendMessageW(c,BM_SETCHECK,BST_CHECKED,0);break;
 case 14:watching=false;apply(false);break;case 15:apply(true);break;case 16:restore();break;
 case 17:{auto e=pick();if(!e||e->path.empty())break;wchar_t b[64];GetPrivateProfileStringW(e->path.c_str(),L"Mask",L"0",b,64,ini.c_str());auto mask=_wcstoui64(b,nullptr,10);int p=GetPrivateProfileIntW(e->path.c_str(),L"Priority",2,ini.c_str());if(!mask||p<0||p>5){note(L"没有有效规则。");break;}for(int i=0;i<64;i++)SendMessageW(cores[i],BM_SETCHECK,(mask&(1ULL<<i))?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(combo,CB_SETCURSEL,p,0);note(L"已加载规则，点击应用生效。");break;}
 }return 0;
 }
 if(m==WM_CLOSE){if(parentProcess&&!quitting){ShowWindow(h,SW_HIDE);return 0;}for(auto&r:rules){ruleRestore(r);if(r.handle)return 0;}restore();if(held)return 0;DestroyWindow(h);return 0;}
 if(m==WM_DESTROY){PostQuitMessage(0);return 0;}return DefWindowProcW(h,m,w,l);
}
extern "C" __declspec(dllexport) int ShowProcessManager(){
 wchar_t f[32768];GetModuleFileNameW(nullptr,f,32768);ini=f;ini=ini.substr(0,ini.find_last_of(L"\\/"))+L"\\ProcessRules.ini";
 WNDCLASSW c={};c.lpfnWndProc=proc;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"AeroProcessPreview";c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);RegisterClassW(&c);
 HWND h=CreateWindowW(c.lpszClassName,L"AeroProcessManager · 本机预览",WS_OVERLAPPEDWINDOW&~WS_THICKFRAME,CW_USEDEFAULT,CW_USEDEFAULT,830,870,nullptr,nullptr,c.hInstance,nullptr);
 if(!h)return 1;if(!background)ShowWindow(h,SW_SHOW);MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}return 0;
}
#ifndef AS_PLUGIN
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR command,int){
 background=wcsstr(command,L"--background")!=nullptr;
 bool quit=wcsstr(command,L"--quit")!=nullptr;
 auto parentArg=wcsstr(command,L"--parent=");DWORD parentId=parentArg?wcstoul(parentArg+9,nullptr,10):0;
 HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\AeroProcessManagerRules");
 if(GetLastError()==ERROR_ALREADY_EXISTS){
  HWND h=FindWindowW(L"AeroProcessPreview",nullptr);
  if(h&&parentId)PostMessageW(h,WM_APP+42,parentId,0);
  if(h){if(quit)PostMessageW(h,WM_APP+40,0,0);else if(!background)PostMessageW(h,WM_APP+41,0,0);}
  if(mutex)CloseHandle(mutex);return 0;
 }
 if(quit){if(mutex)CloseHandle(mutex);return 0;}
 if(parentId&&!adoptParent(parentId)){CloseHandle(mutex);return 3;}
 int rc=ShowProcessManager();if(parentProcess)CloseHandle(parentProcess);if(mutex)CloseHandle(mutex);return rc;
}
#endif


