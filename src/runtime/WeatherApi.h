#pragma once
#include "FFXVRuntime.h"
#include "Wth2Resource.h"
#include "../../data/weather_catalog.generated.h"
#include <cstdint>
#include <limits>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ffxv {
struct OverrideState { float value{}; };
class WeatherApi {
public:
    explicit WeatherApi(FFXVRuntime& rt):rt_(rt){}
    bool initializeResource();

    bool set(const std::string& name,float value,float transition=0.0f);
    bool add(const std::string& name,float delta,float transition=0.0f);
    bool reset(const std::string& name,float transition=0.0f);
    bool resetAll(float transition=0.0f);
    bool replaceOverrides(const std::vector<std::pair<std::string,float>>& values,float transition=0.0f);
    std::vector<std::pair<std::string,float>> activeSnapshot() const;
    std::size_t activeCount() const;

    std::vector<Wth2Resource::WeatherKeyEntry> weatherKeys() const;
    bool resourceWeatherKeyAtIndex(std::uint32_t index,Wth2Resource::WeatherKeyEntry& out) const;
    bool resourceWeatherKeyByName(const std::string& name,Wth2Resource::WeatherKeyEntry& out) const;
    void setDetectedNativeWeatherKey(std::uint32_t id,const std::string& name);
    void clearDetectedNativeWeatherKey();

    bool value(const std::string& name,float& out) const;
    bool baseline(const data::ParameterDef& p,float& out) const;
    bool overrideValue(const std::string& name,float& out) const;
    const data::ParameterDef* find(const std::string& name) const;

    std::uint32_t currentWeatherId() const;
    bool currentWeatherName(std::string& out) const;
    bool resourceWeatherName(std::uint32_t id,std::string& out) const;
    bool resourceLoaded() const;
    std::string resourceStatus() const;
    float sampleHour=12.f;

private:
    using ActiveMap=std::unordered_map<std::string,OverrideState>;
    void ensureBaselineCacheLocked() const;
    bool applyStateLocked(const ActiveMap& desired,float transition);
    bool buildBatchLocked(const ActiveMap& desired,std::vector<RuntimeParameterOverride>& batch) const;
    static bool sameValue(float a,float b);

    FFXVRuntime& rt_;
    mutable std::recursive_mutex mutex_;
    Wth2Resource resource_;
    ActiveMap active_;
    int aggregateHandle_=-1;
    std::uint32_t detectedNativeWeatherId_=0;
    std::string detectedNativeWeatherName_;
    mutable std::unordered_map<std::string,float> baselineCache_;
    mutable std::uint32_t cachedWeatherId_=std::numeric_limits<std::uint32_t>::max();
    mutable float cachedHour_=std::numeric_limits<float>::quiet_NaN();
};
}
