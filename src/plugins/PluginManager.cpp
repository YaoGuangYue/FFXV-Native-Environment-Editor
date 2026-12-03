#include "PluginManager.h"
#include <algorithm>

namespace ffxv {
PluginManager::~PluginManager(){unloadAll();}
void PluginManager::loadAll(const std::filesystem::path&dir,const FFXVNativeHostApi*api){
    unloadAll();std::error_code ec;for(auto&e:std::filesystem::directory_iterator(dir,ec)){if(!e.is_regular_file()||e.path().extension()!=L".dll")continue;HMODULE m=LoadLibraryW(e.path().c_str());if(!m)continue;auto init=reinterpret_cast<FFXVNativePluginInitFn>(GetProcAddress(m,"FFXVNativePluginInit"));if(!init||!init(api)){FreeLibrary(m);continue;}plugins_.push_back({e.path().stem().string(),m,reinterpret_cast<FFXVNativePluginFrameFn>(GetProcAddress(m,"FFXVNativePluginFrame")),reinterpret_cast<FFXVNativePluginShutdownFn>(GetProcAddress(m,"FFXVNativePluginShutdown"))});}
}
void PluginManager::frame(){for(auto&p:plugins_)if(p.frame)p.frame();}
void PluginManager::unloadAll(){for(auto it=plugins_.rbegin();it!=plugins_.rend();++it){if(it->shutdown)it->shutdown();if(it->module)FreeLibrary(it->module);}plugins_.clear();panels_.clear();}
bool PluginManager::addPanel(std::string id,std::string label,FFXVNativePanelCallback cb){if(id.empty()||!cb)return false;auto it=std::find_if(panels_.begin(),panels_.end(),[&](auto&p){return p.id==id;});if(it!=panels_.end()){it->label=std::move(label);it->callback=cb;return true;}panels_.push_back({std::move(id),std::move(label),cb});return true;}
}
