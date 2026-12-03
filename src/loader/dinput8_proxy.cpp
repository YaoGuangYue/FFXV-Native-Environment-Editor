#include <Windows.h>
#include <Unknwn.h>
#include <filesystem>
#include <string>

namespace {
HMODULE g_self{};
HMODULE g_chain{};
HMODULE g_system{};
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

BOOL CALLBACK initBackend(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(g_self, selfPath, MAX_PATH);
    const auto dir = std::filesystem::path(selfPath).parent_path();

    const auto ini = dir / L"FFXVNative" / L"ffxv_native.ini";
    wchar_t chainName[MAX_PATH]{};
    GetPrivateProfileStringW(L"Loader", L"Chainload", L"", chainName, MAX_PATH, ini.c_str());
    if (chainName[0]) {
        const auto chainPath = dir / chainName;
        std::error_code ec;
        if (std::filesystem::exists(chainPath, ec) &&
            std::filesystem::weakly_canonical(chainPath, ec) != std::filesystem::weakly_canonical(selfPath, ec)) {
            g_chain = LoadLibraryW(chainPath.c_str());
        }
    }

    wchar_t sys[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (n && n < MAX_PATH) {
        std::filesystem::path p = sys;
        p /= L"dinput8.dll";
        g_system = LoadLibraryW(p.c_str());
    }
    return TRUE;
}

FARPROC proc(const char* name) {
    InitOnceExecuteOnce(&g_once, initBackend, nullptr, nullptr);
    if (g_chain) {
        if (auto p = GetProcAddress(g_chain, name)) {
            return p;
        }
    }
    return g_system ? GetProcAddress(g_system, name) : nullptr;
}
} // namespace

// The public dinput8 export names are supplied by dinput8.def.  The C++
// implementation names are deliberately unique so they never conflict with
// COM declarations from the Windows SDK (DllCanUnloadNow/DllGetClassObject).
extern "C" HRESULT WINAPI FFXV_DirectInput8Create(HINSTANCE a, DWORD b, REFIID c, LPVOID* d, IUnknown* e) {
    using Fn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, IUnknown*);
    const auto f = reinterpret_cast<Fn>(proc("DirectInput8Create"));
    return f ? f(a, b, c, d, e) : E_FAIL;
}

extern "C" HRESULT WINAPI FFXV_DllCanUnloadNow() {
    using Fn = HRESULT(WINAPI*)();
    const auto f = reinterpret_cast<Fn>(proc("DllCanUnloadNow"));
    return f ? f() : S_FALSE;
}

extern "C" HRESULT WINAPI FFXV_DllGetClassObject(REFCLSID a, REFIID b, LPVOID* c) {
    using Fn = HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*);
    const auto f = reinterpret_cast<Fn>(proc("DllGetClassObject"));
    return f ? f(a, b, c) : CLASS_E_CLASSNOTAVAILABLE;
}

extern "C" HRESULT WINAPI FFXV_DllRegisterServer() {
    using Fn = HRESULT(WINAPI*)();
    const auto f = reinterpret_cast<Fn>(proc("DllRegisterServer"));
    return f ? f() : E_NOTIMPL;
}

extern "C" HRESULT WINAPI FFXV_DllUnregisterServer() {
    using Fn = HRESULT(WINAPI*)();
    const auto f = reinterpret_cast<Fn>(proc("DllUnregisterServer"));
    return f ? f() : E_NOTIMPL;
}

void FFXVNativeSetSelfModule(HMODULE m) {
    g_self = m;
}
