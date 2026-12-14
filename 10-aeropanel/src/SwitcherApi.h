#pragma once
// ABI 1. All calls run on the window thread. No CRT-owned objects cross modules.
struct SwitcherApi {
    void (*init)(const wchar_t*,const wchar_t*,const wchar_t*);
    void (*tick)();
    void (*shutdown)();
    void (*create)(HWND,HFONT);
    void (*layout)(HWND,double,int,int);
    void (*show)(bool);
    void (*status)();
    bool (*notify)(NMHDR*);
    bool (*command)(int);
    void (*displayChanged)();
    void (*release)();
};
using GetSwitcherApi = const SwitcherApi* (*)(unsigned);
