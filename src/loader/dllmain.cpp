#include "../core/App.h"
#include <Windows.h>

void FFXVNativeSetSelfModule(HMODULE m);

namespace { DWORD WINAPI initThread(void* p){ffxv::App::instance().start(static_cast<HMODULE>(p));return 0;} }

BOOL WINAPI DllMain(HINSTANCE h,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH){
        DisableThreadLibraryCalls(h);
        FFXVNativeSetSelfModule(h);
        if(HANDLE t=CreateThread(nullptr,0,initThread,h,0,nullptr))CloseHandle(t);
    }
    return TRUE;
}
