#pragma once
#include <Windows.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ffxv {
struct ParameterHotkeyConfig {
    std::string id;
    std::string parameter;
    float delta = 1.0f;
};

struct Config {
    std::filesystem::path root;
    std::filesystem::path ini;

    float uiScale = 1.15f;
    float textScale = 1.15f;
    float overlayOpacity = 0.94f;
    std::array<float,4> backgroundColor{0.06f,0.06f,0.06f,1.0f};
    std::array<float,4> accentColor{0.20f,0.46f,0.78f,1.0f};
    std::array<float,4> overrideColor{0.55f,0.90f,0.62f,1.0f};

    int language = 0; // 0 zh-CN, 1 en-US, 2 ja-JP
    int toggleKey = VK_OEM_3;
    int xyzKey = VK_F9;
    bool xyzVisible = true;
    float sampleHour = 12.0f;


    static Config load(HMODULE self);
    void saveUi() const;
    std::string hotkey(const std::string& id, const std::string& fallback) const;
    void saveHotkey(const std::string& id, const std::string& chord) const;

    std::vector<ParameterHotkeyConfig> parameterHotkeys() const;
    void saveParameterHotkey(const ParameterHotkeyConfig& spec) const;
    void removeParameterHotkey(const std::string& id) const;
    void resetHotkeys() const;
};
}
