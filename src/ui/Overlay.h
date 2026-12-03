#pragma once
#include "../runtime/Wth2Resource.h"
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace ffxv { class App;
class Overlay {
public:
    explicit Overlay(App& app):app_(app){}
    void draw();
    void drawHud();
    void resetLocalEdits(){ edits_.clear(); editTouched_.clear(); }
private:
    const char* tr(const char* zh,const char* en,const char* ja) const;
    void drawHome(); void drawWeather(); void drawHotkeys(); void drawAbout();
    void refreshPresets(); void exportPreset(); void importSelectedPreset(); void openPresetFolder();
    void refreshWeatherKeys(); void drawWeatherKeyPicker();
    std::string hotkeyLabel(const std::string& id,const std::string& fallback) const;
    App& app_; int section_=0; char search_[96]{};
    char weatherKeySearch_[96]{};
    std::unordered_map<std::string,float> edits_; std::unordered_set<std::string> editTouched_;
    bool presetsScanned_=false; int selectedPreset_=0;
    bool weatherKeysScanned_=false; int selectedWeatherKey_=-1;
    std::vector<std::filesystem::path> presetFiles_;
    std::vector<Wth2Resource::WeatherKeyEntry> weatherKeys_;
    int hotkeyParameterIndex_=0;
    char hotkeyParameterSearch_[96]{};
    float hotkeyParameterAmount_=1.0f;
    int hotkeyParameterDirection_=1;
    bool aboutOpenRequested_=false;
}; }
