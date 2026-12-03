#include "PresetStore.h"
#include "../runtime/WeatherApi.h"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwchar>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace ffxv {
namespace {
std::string trim(std::string s){auto ws=[](unsigned char c){return std::isspace(c)!=0;};while(!s.empty()&&ws(static_cast<unsigned char>(s.front())))s.erase(s.begin());while(!s.empty()&&ws(static_cast<unsigned char>(s.back())))s.pop_back();return s;}
std::string fullPrecisionFloat(float v){std::ostringstream ss;ss<<std::fixed<<std::setprecision(15)<<static_cast<double>(v);auto s=ss.str();while(s.size()>1&&s.back()=='0')s.pop_back();if(!s.empty()&&s.back()=='.')s.pop_back();if(s=="-0")s="0";return s;}
}
void PresetStore::ensure() const{std::error_code ec;std::filesystem::create_directories(dir_,ec);}
std::vector<std::filesystem::path> PresetStore::list() const{
    ensure();std::vector<std::filesystem::path> out;std::error_code ec;
    for(const auto& e:std::filesystem::directory_iterator(dir_,ec))if(e.is_regular_file()&&e.path().extension()==L".preset")out.push_back(e.path());
    std::sort(out.begin(),out.end(),[](const auto&a,const auto&b){return a.filename().wstring()<b.filename().wstring();});return out;
}
bool PresetStore::exportActive(const WeatherApi& weather,std::filesystem::path& saved,std::string& message) const{
    ensure();const auto active=weather.activeSnapshot();if(active.empty()){message="No active overrides";return false;}
    SYSTEMTIME st{};GetLocalTime(&st);wchar_t name[96]{};std::swprintf(name,sizeof(name)/sizeof(name[0]),L"Environment_%04u%02u%02u_%02u%02u%02u.preset",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);saved=dir_/name;
    std::ofstream f(saved,std::ios::binary);if(!f){message="Cannot create preset file";return false;}
    f<<"; FFXV Native Environment Editor preset v1\n";
    f<<"; X@Yaoguangyue\n";
    f<<"; Overrides only. WeatherKey/Weather ID is intentionally not stored.\n";
    f<<"[Overrides]\n";
    for(const auto& [key,value]:active)f<<key<<'='<<fullPrecisionFloat(value)<<'\n';
    message="Saved "+saved.filename().string();return true;
}
bool PresetStore::load(const std::filesystem::path& path,std::vector<std::pair<std::string,float>>& values,std::string& message) const{
    values.clear();std::ifstream f(path,std::ios::binary);if(!f){message="Cannot open preset";return false;}
    bool section=false;std::string line;while(std::getline(f,line)){
        line=trim(line);if(line.empty()||line[0]==';'||line[0]=='#')continue;if(line.front()=='['){section=(line=="[Overrides]");continue;}if(!section)continue;
        const auto eq=line.find('=');if(eq==std::string::npos)continue;auto key=trim(line.substr(0,eq));auto val=trim(line.substr(eq+1));if(key.empty()||val.empty())continue;
        try{float v=std::stof(val);if(!std::isfinite(v)){message="Preset contains a non-finite value";return false;}values.emplace_back(std::move(key),v);}catch(...){message="Preset contains an invalid number";return false;}
    }
    if(values.empty()){message="Preset has no overrides";return false;}message="OK";return true;
}
}
