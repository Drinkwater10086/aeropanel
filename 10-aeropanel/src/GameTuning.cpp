#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifdef FRAME_PLUGIN
namespace priority {
#define TYPE 1
#include "TuningAction.inl"
#undef TYPE
}
extern "C" __declspec(dllexport) int GamePriority(HANDLE h){return priority::Apply(h);}
#else
namespace power {
#define TYPE 2
#include "TuningAction.inl"
#undef TYPE
}
namespace mouse {
#define TYPE 3
#include "TuningAction.inl"
#undef TYPE
}
extern "C" __declspec(dllexport) int GamePower(HANDLE h){return power::Apply(h);}
extern "C" __declspec(dllexport) int MousePrecision(HANDLE h){return mouse::Apply(h);}
#endif
