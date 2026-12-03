#pragma once
#include <Windows.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include "../../data/weather_catalog.generated.h"

namespace ffxv {
class Wth2Resource {
public:
    struct WeatherKeyEntry { std::uint32_t id{}; std::string name; };
    bool scanAndLoad();
    bool loaded() const { return loaded_; }
    const std::string& status() const { return status_; }
    bool value(std::uint32_t id, const data::ParameterDef& p, float hour, float& out) const;
    bool name(std::uint32_t id, std::string& out) const;
    std::vector<WeatherKeyEntry> weatherKeys() const;
    // Raw Weather-domain container order. WeatherMgr low16 variant indices observed
    // in the retail build map to this order (validated at runtime before use).
    bool weatherKeyAtResourceIndex(std::uint32_t index, WeatherKeyEntry& out) const;
    bool weatherKeyByName(const std::string& name, WeatherKeyEntry& out) const;
private:
    struct Slice { std::size_t offset{}; std::uint16_t keyframes{}; int fieldCount{}; int floatsPerKeyframe{}; };
    struct Entry { std::uint32_t id{}; std::string name; std::vector<Slice> families; };
    bool parse(std::vector<std::byte> bytes);
    bool parseContainer(std::size_t& off, int domain, const std::vector<int>& counts);
    std::vector<int> fieldCounts(int domain) const;
    static bool readableRegion(const MEMORY_BASIC_INFORMATION& mbi);
    std::vector<std::byte> data_;
    std::unordered_map<std::uint32_t,std::vector<Entry>> domains_[4];
    std::vector<WeatherKeyEntry> weatherOrder_;
    bool loaded_=false;
    std::string status_="not loaded";
};
}
