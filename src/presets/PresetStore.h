#pragma once
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace ffxv {
class WeatherApi;
class PresetStore {
public:
    explicit PresetStore(std::filesystem::path root):dir_(std::move(root)/L"presets"){}
    void ensure() const;
    std::vector<std::filesystem::path> list() const;
    bool exportActive(const WeatherApi& weather,std::filesystem::path& saved,std::string& message) const;
    bool load(const std::filesystem::path& path,std::vector<std::pair<std::string,float>>& values,std::string& message) const;
    const std::filesystem::path& directory() const{return dir_;}
private:
    std::filesystem::path dir_;
};
}
