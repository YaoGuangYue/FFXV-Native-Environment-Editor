#pragma once
#include "../config/Config.h"
#include "../runtime/FFXVRuntime.h"
#include "../runtime/WeatherApi.h"
#include "../runtime/CoordinateResolver.h"
#include "../runtime/GameTime.h"
#include "../presets/PresetStore.h"
#include "../hotkeys/HotkeyManager.h"
#include "../plugins/PluginManager.h"
#include "../../include/ffxv_native_api.h"
#include <Windows.h>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ffxv { class LuaEngine; class Overlay; class D3D11Hook;
struct AppNotification { std::string text; std::uint64_t tick{}; };
class App {
public:
    static App& instance();
    void start(HMODULE self); void stop(); void onFrame();
    bool running() const { return started_.load(); }
    bool overlayVisible=false; bool consoleFocus=false;
    Config config{}; FFXVRuntime runtime{}; WeatherApi weather{runtime}; GameTime gameTime{}; HotkeyManager hotkeys{}; std::unique_ptr<CoordinateResolver> coords; std::unique_ptr<PresetStore> presets; PluginManager plugins{}; std::unique_ptr<LuaEngine> lua; std::unique_ptr<Overlay> overlay; std::unique_ptr<D3D11Hook> renderer;
    void notify(std::string text); std::vector<AppNotification> notifications(); void log(const std::string& text);
    std::filesystem::path logPath() const { return sessionLogPath_; }
    bool stepGameTime(int hours);
    bool toggleGameTimePause();

    bool submitNativeWeatherKey(std::uint32_t id, const std::string& name);
    bool restoreNativeWeather();
    bool canRestoreNativeWeather() const { return nativeWeatherRestoreId_ != 0 && !nativeWeatherRestoreName_.empty(); }
    bool nativeWeatherSelection(std::uint32_t& id, std::string& name) const;
    bool resetUserParametersAndHotkeys();

    bool upsertParameterHotkey(const std::string& parameter,float delta);
    bool updateParameterHotkeyDelta(const std::string& id,float delta);
    bool removeParameterHotkey(const std::string& id);
    const ParameterHotkeyConfig* parameterHotkey(const std::string& id) const;
    const std::unordered_map<std::string,ParameterHotkeyConfig>& parameterHotkeys() const { return parameterHotkeys_; }
    const FFXVNativeHostApi* hostApi(){return &hostApi_;}
private:
    App()=default; void initHostApi();
    static bool FFXVN_CALL apiWeatherSet(const char*,float,float); static bool FFXVN_CALL apiWeatherAdd(const char*,float,float); static bool FFXVN_CALL apiWeatherReset(const char*,float); static bool FFXVN_CALL apiWeatherResetAll(float); static bool FFXVN_CALL apiWeatherValue(const char*,float*); static std::uint32_t FFXVN_CALL apiWeatherId(); static bool FFXVN_CALL apiPlayerPosition(FFXVNativeVec3*); static void FFXVN_CALL apiLog(const char*); static void FFXVN_CALL apiNotify(const char*); static bool FFXVN_CALL apiRegisterHotkey(const char*,const char*,const char*,FFXVNativeVoidCallback); static bool FFXVN_CALL apiRegisterPanel(const char*,const char*,FFXVNativePanelCallback); static void* FFXVN_CALL apiImguiContext();
    void installParameterHotkey(const ParameterHotkeyConfig& spec);
    void installBuiltInHotkeys();
    void ensureGameTimeInstalled();
    HMODULE self_{}; std::atomic_bool started_{false}; std::uint64_t gameTimeNextInstallAttempt_{}; std::mutex noteMutex_; std::mutex logMutex_; std::deque<AppNotification> notes_; FFXVNativeHostApi hostApi_{};
    std::filesystem::path sessionLogPath_;
    std::uint32_t nativeWeatherRestoreId_=0;
    std::string nativeWeatherRestoreName_;
    bool emergencyResetWasDown_=false;
    std::unordered_map<std::string,ParameterHotkeyConfig> parameterHotkeys_;
}; }
