#include "WeatherApi.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace ffxv {
namespace {
std::string up(std::string s){for(char& c:s)c=static_cast<char>(std::toupper(static_cast<unsigned char>(c)));return s;}
}

bool WeatherApi::sameValue(float a,float b){return std::fabs(a-b)<=std::max(1.0e-6f,std::max(std::fabs(a),std::fabs(b))*1.0e-6f);}

const data::ParameterDef* WeatherApi::find(const std::string& name) const{
    const auto q=up(name);
    for(const auto& p:data::kParameters)if(q==up(p.key))return &p;
    const data::ParameterDef* hit=nullptr;
    for(const auto& p:data::kParameters)if(q==up(p.name)){if(hit)return nullptr;hit=&p;}
    return hit;
}

bool WeatherApi::initializeResource(){
    std::scoped_lock lock(mutex_);const bool ok=resource_.scanAndLoad();baselineCache_.clear();cachedWeatherId_=std::numeric_limits<std::uint32_t>::max();cachedHour_=std::numeric_limits<float>::quiet_NaN();return ok;
}
bool WeatherApi::resourceLoaded() const{std::scoped_lock lock(mutex_);return resource_.loaded();}
std::string WeatherApi::resourceStatus() const{std::scoped_lock lock(mutex_);return resource_.status();}
std::uint32_t WeatherApi::currentWeatherId() const{std::scoped_lock lock(mutex_);if(detectedNativeWeatherId_)return detectedNativeWeatherId_;return rt_.ready()?rt_.context().currentWeatherId:0;}
bool WeatherApi::currentWeatherName(std::string& out) const{std::scoped_lock lock(mutex_);if(detectedNativeWeatherId_&&!detectedNativeWeatherName_.empty()){out=detectedNativeWeatherName_;return true;}return resource_.name(rt_.ready()?rt_.context().currentWeatherId:0,out);}
bool WeatherApi::resourceWeatherName(std::uint32_t id,std::string& out) const{std::scoped_lock lock(mutex_);return resource_.name(id,out);}
std::vector<Wth2Resource::WeatherKeyEntry> WeatherApi::weatherKeys() const{std::scoped_lock lock(mutex_);return resource_.weatherKeys();}
bool WeatherApi::resourceWeatherKeyAtIndex(std::uint32_t index,Wth2Resource::WeatherKeyEntry& out) const{std::scoped_lock lock(mutex_);return resource_.weatherKeyAtResourceIndex(index,out);}
bool WeatherApi::resourceWeatherKeyByName(const std::string& name,Wth2Resource::WeatherKeyEntry& out) const{std::scoped_lock lock(mutex_);return resource_.weatherKeyByName(name,out);}
void WeatherApi::setDetectedNativeWeatherKey(std::uint32_t id,const std::string& name){std::scoped_lock lock(mutex_);if(detectedNativeWeatherId_==id&&detectedNativeWeatherName_==name)return;detectedNativeWeatherId_=id;detectedNativeWeatherName_=name;baselineCache_.clear();cachedWeatherId_=std::numeric_limits<std::uint32_t>::max();cachedHour_=std::numeric_limits<float>::quiet_NaN();}
void WeatherApi::clearDetectedNativeWeatherKey(){std::scoped_lock lock(mutex_);if(!detectedNativeWeatherId_&&detectedNativeWeatherName_.empty())return;detectedNativeWeatherId_=0;detectedNativeWeatherName_.clear();baselineCache_.clear();cachedWeatherId_=std::numeric_limits<std::uint32_t>::max();cachedHour_=std::numeric_limits<float>::quiet_NaN();}

void WeatherApi::ensureBaselineCacheLocked() const{
    if(!resource_.loaded()||!rt_.ready())return;
    const auto id=detectedNativeWeatherId_?detectedNativeWeatherId_:rt_.context().currentWeatherId;
    const float hour=sampleHour;
    if(id==cachedWeatherId_&&std::fabs(hour-cachedHour_)<=1e-6f)return;
    baselineCache_.clear();
    for(const auto& p:data::kParameters){float v{};if(resource_.value(id,p,hour,v))baselineCache_.emplace(up(p.key),v);}
    cachedWeatherId_=id;cachedHour_=hour;
}

bool WeatherApi::baseline(const data::ParameterDef& p,float& out) const{std::scoped_lock lock(mutex_);ensureBaselineCacheLocked();const auto it=baselineCache_.find(up(p.key));if(it==baselineCache_.end())return false;out=it->second;return true;}
bool WeatherApi::overrideValue(const std::string& name,float& out) const{std::scoped_lock lock(mutex_);const auto it=active_.find(up(name));if(it==active_.end())return false;out=it->second.value;return true;}
bool WeatherApi::value(const std::string& name,float& out) const{std::scoped_lock lock(mutex_);const auto q=up(name);const auto a=active_.find(q);if(a!=active_.end()){out=a->second.value;return true;}ensureBaselineCacheLocked();const auto b=baselineCache_.find(q);if(b==baselineCache_.end())return false;out=b->second;return true;}

bool WeatherApi::buildBatchLocked(const ActiveMap& desired,std::vector<RuntimeParameterOverride>& batch) const{
    batch.clear();batch.reserve(desired.size());
    for(const auto& [name,state]:desired){const auto* p=find(name);if(!p||!std::isfinite(state.value))return false;batch.push_back({p->domainIndex,p->familyIndex,p->parameterIndex,state.value,0});}
    std::sort(batch.begin(),batch.end(),[](const auto& a,const auto& b){if(a.domain!=b.domain)return a.domain<b.domain;if(a.family!=b.family)return a.family<b.family;return a.parameter<b.parameter;});
    return true;
}

bool WeatherApi::applyStateLocked(const ActiveMap& desired,float transition){
    if(desired.size()==active_.size()){
        bool identical=true;for(const auto& [name,state]:desired){const auto it=active_.find(name);if(it==active_.end()||!sameValue(it->second.value,state.value)){identical=false;break;}}
        if(identical)return true;
    }
    if(desired.empty()){
        if(aggregateHandle_>=0&&!rt_.cancelHandle(aggregateHandle_,0.0f))return false;
        aggregateHandle_=-1;active_.clear();return true;
    }
    std::vector<RuntimeParameterOverride> batch;if(!buildBatchLocked(desired,batch))return false;
    int newHandle=-1;if(!rt_.applyBatch(batch,transition,newHandle))return false;
    const int oldHandle=aggregateHandle_;aggregateHandle_=newHandle;active_=desired;
    if(oldHandle>=0&&oldHandle!=newHandle)(void)rt_.cancelHandle(oldHandle,0.0f);
    return true;
}

bool WeatherApi::set(const std::string& name,float v,float t){std::scoped_lock lock(mutex_);const auto* p=find(name);if(!p||!std::isfinite(v))return false;const auto q=up(name);if(const auto it=active_.find(q);it!=active_.end()&&sameValue(it->second.value,v))return true;auto desired=active_;desired[q]={v};return applyStateLocked(desired,t);}
bool WeatherApi::add(const std::string& name,float delta,float t){std::scoped_lock lock(mutex_);if(!std::isfinite(delta))return false;float current{};const auto q=up(name);if(const auto it=active_.find(q);it!=active_.end())current=it->second.value;else{ensureBaselineCacheLocked();const auto b=baselineCache_.find(q);if(b==baselineCache_.end())return false;current=b->second;}auto desired=active_;desired[q]={current+delta};return applyStateLocked(desired,t);}
bool WeatherApi::reset(const std::string& name,float t){std::scoped_lock lock(mutex_);const auto q=up(name);if(!active_.contains(q))return true;auto desired=active_;desired.erase(q);return applyStateLocked(desired,t);}
bool WeatherApi::resetAll(float t){std::scoped_lock lock(mutex_);ActiveMap empty;return applyStateLocked(empty,t);}
bool WeatherApi::replaceOverrides(const std::vector<std::pair<std::string,float>>& values,float transition){std::scoped_lock lock(mutex_);ActiveMap desired;for(const auto& [name,value]:values){const auto* p=find(name);if(!p||!std::isfinite(value))return false;desired[up(name)]={value};}return applyStateLocked(desired,transition);}
std::vector<std::pair<std::string,float>> WeatherApi::activeSnapshot() const{std::scoped_lock lock(mutex_);std::vector<std::pair<std::string,float>> out;out.reserve(active_.size());for(const auto& [name,state]:active_)out.emplace_back(name,state.value);std::sort(out.begin(),out.end());return out;}
std::size_t WeatherApi::activeCount() const{std::scoped_lock lock(mutex_);return active_.size();}
}
