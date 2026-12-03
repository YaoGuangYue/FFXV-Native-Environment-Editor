#pragma once
#include <cstdint>

#if defined(_WIN32)
#  define FFXVN_CALL __cdecl
#else
#  define FFXVN_CALL
#endif

extern "C" {

struct FFXVNativeVec3 { float x, y, z; };
using FFXVNativeVoidCallback = void(FFXVN_CALL*)();
using FFXVNativePanelCallback = void(FFXVN_CALL*)();

struct FFXVNativeHostApi {
    std::uint32_t abi_version;
    bool (FFXVN_CALL *weather_set)(const char* parameter, float value, float transition);
    bool (FFXVN_CALL *weather_add)(const char* parameter, float delta, float transition);
    bool (FFXVN_CALL *weather_reset)(const char* parameter, float transition);
    bool (FFXVN_CALL *weather_reset_all)(float transition);
    bool (FFXVN_CALL *weather_value)(const char* parameter, float* out_value);
    std::uint32_t (FFXVN_CALL *weather_current_id)();
    bool (FFXVN_CALL *player_position)(FFXVNativeVec3* out_position);
    void (FFXVN_CALL *log)(const char* text);
    void (FFXVN_CALL *notify)(const char* text);
    bool (FFXVN_CALL *register_hotkey)(const char* action_id, const char* label, const char* chord, FFXVNativeVoidCallback callback);
    bool (FFXVN_CALL *register_panel)(const char* panel_id, const char* label, FFXVNativePanelCallback callback);
    void* (FFXVN_CALL *imgui_context)();
};

using FFXVNativePluginInitFn = bool(FFXVN_CALL*)(const FFXVNativeHostApi* host);
using FFXVNativePluginFrameFn = void(FFXVN_CALL*)();
using FFXVNativePluginShutdownFn = void(FFXVN_CALL*)();

}

inline constexpr std::uint32_t FFXV_NATIVE_ABI_VERSION = 0x00010000u;
