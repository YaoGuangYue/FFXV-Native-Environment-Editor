#include "Config.h"
#include <algorithm>
#include <cwchar>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <vector>

namespace ffxv {
namespace {
std::wstring readString(const std::filesystem::path& ini, const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[2048]{};
    GetPrivateProfileStringW(sec, key, def, buf, static_cast<DWORD>(sizeof(buf)/sizeof(buf[0])), ini.c_str());
    return buf;
}
int readInt(const std::filesystem::path& ini, const wchar_t* sec, const wchar_t* key, int def) {
    return GetPrivateProfileIntW(sec, key, def, ini.c_str());
}
float readFloat(const std::filesystem::path& ini, const wchar_t* sec, const wchar_t* key, float def) {
    auto s = readString(ini, sec, key, L"");
    if (s.empty()) return def;
    try { return std::stof(s); } catch (...) { return def; }
}
std::wstring widenAscii(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    for (const unsigned char c : s) out.push_back(static_cast<wchar_t>(c));
    return out;
}
std::string narrowAscii(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    for (const wchar_t c : s) {
        out.push_back(c >= 0 && c <= 0x7f ? static_cast<char>(c) : '?');
    }
    return out;
}
std::array<float,4> readColor(const std::filesystem::path& ini,const wchar_t* key,std::array<float,4> fallback){
    wchar_t def[128]{};std::swprintf(def,128,L"%.6f,%.6f,%.6f,%.6f",fallback[0],fallback[1],fallback[2],fallback[3]);
    const auto raw=readString(ini,L"Appearance",key,def);std::wstringstream ss(raw);std::wstring item;std::array<float,4> out=fallback;int i=0;
    try{while(i<4&&std::getline(ss,item,L',')){out[i++]=std::clamp(std::stof(item),0.0f,1.0f);}}catch(...){return fallback;}return i>=3?out:fallback;
}

std::string stableFloat(float value) {
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(9) << value;
    std::string out = ss.str();
    while (out.size() > 1 && out.back() == '0') out.pop_back();
    if (!out.empty() && out.back() == '.') out.pop_back();
    if (out == "-0") out = "0";
    return out;
}
std::wstring colorText(const std::array<float,4>& c){
    wchar_t b[128]{};std::swprintf(b,128,L"%.6f,%.6f,%.6f,%.6f",c[0],c[1],c[2],c[3]);return b;
}
}

Config Config::load(HMODULE self) {
    Config c;
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(self, path, MAX_PATH);
    c.root = std::filesystem::path(path).parent_path() / L"FFXVNative";
    c.ini = c.root / L"ffxv_native.ini";
    std::filesystem::create_directories(c.root / L"scripts");
    std::filesystem::create_directories(c.root / L"plugins");
    std::filesystem::create_directories(c.root / L"logs");

    // v0.3 used FontScale for the whole interface.  Keep it as a migration fallback
    // for the new explicit UI scale, and add an independent text scale.
    const float legacyScale = readFloat(c.ini, L"Overlay", L"FontScale", 1.15f);
    c.uiScale = std::clamp(readFloat(c.ini, L"Overlay", L"UIScale", legacyScale), 0.75f, 2.00f);
    c.textScale = std::clamp(readFloat(c.ini, L"Overlay", L"TextScale", 1.15f), 0.75f, 2.50f);
    c.overlayOpacity = std::clamp(readFloat(c.ini, L"Appearance", L"Opacity", 0.94f), 0.35f, 1.0f);
    c.backgroundColor = readColor(c.ini,L"BackgroundColor",c.backgroundColor);
    c.accentColor = readColor(c.ini,L"AccentColor",c.accentColor);
    c.overrideColor = readColor(c.ini,L"OverrideColor",c.overrideColor);
    c.language = std::clamp(readInt(c.ini, L"UI", L"Language", 0), 0, 2);
    c.toggleKey = readInt(c.ini, L"Overlay", L"ToggleKey", VK_OEM_3);
    c.xyzKey = readInt(c.ini, L"Overlay", L"XYZKey", VK_F9);
    const int legacyInfoVisible = readInt(c.ini, L"Overlay", L"XYZVisible", 1);
    c.xyzVisible = readInt(c.ini, L"Overlay", L"InfoVisible", legacyInfoVisible) != 0;
    c.sampleHour = readFloat(c.ini, L"Weather", L"SampleHour", 12.0f);

    return c;
}

void Config::saveUi() const {
    auto wf = [this](const wchar_t* sec, const wchar_t* key, const std::wstring& value) {
        WritePrivateProfileStringW(sec, key, value.c_str(), ini.c_str());
    };
    wf(L"Overlay", L"UIScale", std::to_wstring(uiScale));
    wf(L"Overlay", L"TextScale", std::to_wstring(textScale));
    // Retain the old key for backward compatibility with v0.3 settings readers.
    wf(L"Overlay", L"FontScale", std::to_wstring(uiScale));
    wf(L"Overlay", L"InfoVisible", xyzVisible ? L"1" : L"0");
    wf(L"Appearance", L"Opacity", std::to_wstring(overlayOpacity));
    wf(L"Appearance", L"BackgroundColor", colorText(backgroundColor));
    wf(L"Appearance", L"AccentColor", colorText(accentColor));
    wf(L"Appearance", L"OverrideColor", colorText(overrideColor));
    wf(L"UI", L"Language", std::to_wstring(language));
}

std::string Config::hotkey(const std::string& id, const std::string& fallback) const {
    auto key = widenAscii(id); auto def = widenAscii(fallback);
    return narrowAscii(readString(ini, L"Hotkeys", key.c_str(), def.c_str()));
}

void Config::saveHotkey(const std::string& id, const std::string& chord) const {
    auto key=widenAscii(id); auto value=widenAscii(chord);
    WritePrivateProfileStringW(L"Hotkeys", key.c_str(), value.c_str(), ini.c_str());
}


std::vector<ParameterHotkeyConfig> Config::parameterHotkeys() const {
    std::vector<ParameterHotkeyConfig> out;
    std::vector<wchar_t> buffer(65536, L'\0');
    const DWORD copied = GetPrivateProfileSectionW(L"ParameterHotkeys", buffer.data(), static_cast<DWORD>(buffer.size()), ini.c_str());
    if (!copied) return out;

    for (const wchar_t* line = buffer.data(); *line; line += std::wcslen(line) + 1) {
        const std::wstring entry(line);
        const auto eq = entry.find(L'=');
        if (eq == std::wstring::npos || eq == 0) continue;
        const std::wstring key = entry.substr(0, eq);
        const std::wstring value = entry.substr(eq + 1);
        const auto bar = value.rfind(L'|');
        if (bar == std::wstring::npos || bar == 0 || bar + 1 >= value.size()) continue;
        try {
            ParameterHotkeyConfig spec;
            spec.id = narrowAscii(key);
            spec.parameter = narrowAscii(value.substr(0, bar));
            spec.delta = std::stof(value.substr(bar + 1));
            if (!spec.id.empty() && !spec.parameter.empty() && std::isfinite(spec.delta) && spec.delta != 0.0f) out.push_back(std::move(spec));
        } catch (...) {}
    }
    return out;
}

void Config::saveParameterHotkey(const ParameterHotkeyConfig& spec) const {
    const auto key = widenAscii(spec.id);
    const auto value = widenAscii(spec.parameter + "|" + stableFloat(spec.delta));
    WritePrivateProfileStringW(L"ParameterHotkeys", key.c_str(), value.c_str(), ini.c_str());
}

void Config::removeParameterHotkey(const std::string& id) const {
    const auto key = widenAscii(id);
    WritePrivateProfileStringW(L"ParameterHotkeys", key.c_str(), nullptr, ini.c_str());
    WritePrivateProfileStringW(L"Hotkeys", key.c_str(), nullptr, ini.c_str());
}

void Config::resetHotkeys() const {
    // Delete only the user hotkey sections. Appearance/language/game settings are untouched.
    WritePrivateProfileStringW(L"Hotkeys", nullptr, nullptr, ini.c_str());
    WritePrivateProfileStringW(L"ParameterHotkeys", nullptr, nullptr, ini.c_str());
}
}
