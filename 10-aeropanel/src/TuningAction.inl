// 0 restored or idle, 1 applied, 2 already configured, otherwise negative error.
static bool active;
#if TYPE==3
static int original[3];
#else
static HANDLE game;
#if TYPE==1
static DWORD original;
#else
struct Power { ULONG version,control,state; };
static Power original;
using Info=BOOL(WINAPI*)(HANDLE,int,void*,DWORD);
static Info query,change;
#endif
#endif
static int Apply(HANDLE verified){
    if(active){
#if TYPE==3
        int current[3];
        if(!SystemParametersInfoW(SPI_GETMOUSE,0,current,0))return -3;
        if(!current[2]&&current[0]==original[0]&&current[1]==original[1]&&
           !SystemParametersInfoW(SPI_SETMOUSE,0,original,0))return -3;
#else
        if(WaitForSingleObject(game,0)!=WAIT_OBJECT_0){
#if TYPE==1
            DWORD now=GetPriorityClass(game);
            if(!now||(now==ABOVE_NORMAL_PRIORITY_CLASS&&!SetPriorityClass(game,original)))return -3;
#else
            Power now={1};
            if(!query(game,4,&now,sizeof(now)))return -3;
            if((now.control&1)&&!(now.state&1)){
                now.control=(now.control&~1u)|(original.control&1);
                now.state=(now.state&~1u)|(original.state&1);
                if(!change(game,4,&now,sizeof(now)))return -3;
            }
#endif
        }
        CloseHandle(game);game=nullptr;
#endif
        active=false;
    }
    if(!verified)return 0;
#if TYPE==3
    if(!SystemParametersInfoW(SPI_GETMOUSE,0,original,0))return -1;
    if(!original[2])return 2;
    int value[]={original[0],original[1],0};
    if(!SystemParametersInfoW(SPI_SETMOUSE,0,value,0))return -1;
#else
    auto h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_SET_INFORMATION|SYNCHRONIZE,FALSE,GetProcessId(verified));
    if(!h)return -1;
    if(WaitForSingleObject(verified,0)!=WAIT_TIMEOUT){CloseHandle(h);return -1;}
#if TYPE==1
    original=GetPriorityClass(h);
    if(!original){CloseHandle(h);return -1;}
    if(original!=NORMAL_PRIORITY_CLASS){CloseHandle(h);return 2;}
    active=SetPriorityClass(h,ABOVE_NORMAL_PRIORITY_CLASS);
#else
    auto k=GetModuleHandleW(L"kernel32.dll");
    query=(Info)GetProcAddress(k,"GetProcessInformation");
    change=(Info)GetProcAddress(k,"SetProcessInformation");
    original={1};
    if(!query||!change||!query(h,4,&original,sizeof(original))){CloseHandle(h);return -2;}
    if((original.control&1)&&!(original.state&1)){CloseHandle(h);return 2;}
    Power value=original;value.control|=1;value.state&=~1u;
    active=change(h,4,&value,sizeof(value));
#endif
    if(!active){CloseHandle(h);return -1;}
    game=h;
#endif
    active=true;return 1;
}
