#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
struct lua_State;
namespace ffxv {
class WeatherApi; class CoordinateResolver; class HotkeyManager; struct Config;
class LuaEngine {
public:
    LuaEngine(WeatherApi& weather, CoordinateResolver& coords, HotkeyManager& hotkeys, Config& config, std::function<void(std::string)> notify);
    ~LuaEngine();
    bool start(const std::filesystem::path& scriptDir);
    void reload();
    bool execute(const std::string& code, std::string& result);
    const std::string& status() const{return status_;}
private:
    void registerApi();
    bool loadFile(const std::filesystem::path& p);
    static LuaEngine* self(lua_State* L);
    static int l_weather_set(lua_State* L); static int l_weather_add(lua_State* L); static int l_weather_reset(lua_State* L); static int l_weather_value(lua_State* L); static int l_weather_id(lua_State* L);
    static int l_player_position(lua_State* L); static int l_notify(lua_State* L); static int l_hotkey_bind(lua_State* L);
    void invokeRef(int ref);
    WeatherApi& weather_; CoordinateResolver& coords_; HotkeyManager& hotkeys_; Config& config_; std::function<void(std::string)> notify_;
    lua_State* L_{}; std::filesystem::path dir_; std::vector<int> refs_; unsigned hotkeyCounter_{}; std::string status_="stopped";
};
}
