#pragma once
#include "../../include/ffxv_native_api.h"
#include <Windows.h>
#include <filesystem>
#include <string>
#include <vector>

namespace ffxv {
struct LoadedPlugin {
    std::string name;
    HMODULE module{};
    FFXVNativePluginFrameFn frame{};
    FFXVNativePluginShutdownFn shutdown{};
};
struct RegisteredPanel { std::string id,label; FFXVNativePanelCallback callback{}; };
class PluginManager {
public:
    ~PluginManager();
    void loadAll(const std::filesystem::path& dir,const FFXVNativeHostApi* api);
    void frame();
    void unloadAll();
    const std::vector<LoadedPlugin>& plugins() const{return plugins_;}
    bool addPanel(std::string id,std::string label,FFXVNativePanelCallback cb);
    const std::vector<RegisteredPanel>& panels() const{return panels_;}
private:
    std::vector<LoadedPlugin> plugins_;
    std::vector<RegisteredPanel> panels_;
};
}
