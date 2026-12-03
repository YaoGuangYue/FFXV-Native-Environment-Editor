#include "LuaEngine.h"
#include "../config/Config.h"
#include "../runtime/WeatherApi.h"
#include "../runtime/CoordinateResolver.h"
#include "../hotkeys/HotkeyManager.h"
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#include <algorithm>
#include <fstream>
#include <sstream>

namespace ffxv {
LuaEngine::LuaEngine(WeatherApi&w,CoordinateResolver&c,HotkeyManager&h,Config&cfg,std::function<void(std::string)>n):weather_(w),coords_(c),hotkeys_(h),config_(cfg),notify_(std::move(n)){}
LuaEngine::~LuaEngine(){if(L_)lua_close(L_);}
LuaEngine* LuaEngine::self(lua_State*L){return static_cast<LuaEngine*>(lua_touserdata(L,lua_upvalueindex(1)));}
static void pushFn(lua_State*L,LuaEngine*e,lua_CFunction fn,const char*name){lua_pushlightuserdata(L,e);lua_pushcclosure(L,fn,1);lua_setfield(L,-2,name);}
void LuaEngine::registerApi(){
    lua_newtable(L_);
    lua_newtable(L_);pushFn(L_,this,l_weather_set,"set");pushFn(L_,this,l_weather_add,"add");pushFn(L_,this,l_weather_reset,"reset");pushFn(L_,this,l_weather_value,"value");pushFn(L_,this,l_weather_id,"current_id");lua_setfield(L_,-2,"weather");
    lua_newtable(L_);pushFn(L_,this,l_player_position,"position");lua_setfield(L_,-2,"player");
    lua_newtable(L_);pushFn(L_,this,l_notify,"notify");lua_setfield(L_,-2,"ui");
    lua_newtable(L_);pushFn(L_,this,l_hotkey_bind,"bind");lua_setfield(L_,-2,"hotkey");
    lua_setglobal(L_,"ffxv");
}
bool LuaEngine::start(const std::filesystem::path&d){dir_=d;reload();return L_!=nullptr;}
void LuaEngine::reload(){
    hotkeys_.removePrefix("lua."); if(L_){lua_close(L_);L_=nullptr;}refs_.clear();hotkeyCounter_=0;L_=luaL_newstate();if(!L_){status_="luaL_newstate failed";return;}luaL_openlibs(L_);registerApi();
    std::vector<std::filesystem::path> files;std::error_code ec;for(auto&e:std::filesystem::directory_iterator(dir_,ec))if(e.is_regular_file()&&e.path().extension()==L".lua")files.push_back(e.path());std::sort(files.begin(),files.end());
    unsigned loaded=0;for(auto&p:files)if(loadFile(p))++loaded;status_="Lua ready: "+std::to_string(loaded)+" script(s)";
}
bool LuaEngine::loadFile(const std::filesystem::path&p){std::ifstream f(p,std::ios::binary);if(!f){status_="cannot open script: "+p.filename().string();return false;}std::string code((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());auto u=p.filename().u8string();std::string label(reinterpret_cast<const char*>(u.data()),u.size());if(luaL_loadbuffer(L_,code.data(),code.size(),label.c_str())!=LUA_OK){status_=lua_tostring(L_,-1);lua_pop(L_,1);return false;}if(lua_pcall(L_,0,0,0)!=LUA_OK){status_=lua_tostring(L_,-1);lua_pop(L_,1);return false;}return true;}
bool LuaEngine::execute(const std::string&code,std::string&result){if(!L_){result="Lua not ready";return false;}lua_settop(L_,0);if(luaL_loadstring(L_,code.c_str())!=LUA_OK||lua_pcall(L_,0,LUA_MULTRET,0)!=LUA_OK){result=lua_tostring(L_,-1);lua_pop(L_,1);return false;}int n=lua_gettop(L_);if(n){std::ostringstream ss;for(int i=1;i<=n;i++){if(i>1)ss<<"\t";size_t len=0;const char*s=luaL_tolstring(L_,i,&len);ss.write(s,len);lua_pop(L_,1);}result=ss.str();lua_settop(L_,0);}else result="OK";return true;}
int LuaEngine::l_weather_set(lua_State*L){auto*e=self(L);const char*n=luaL_checkstring(L,1);float v=(float)luaL_checknumber(L,2);float t=(float)luaL_optnumber(L,3,0.0);lua_pushboolean(L,e->weather_.set(n,v,t));return 1;}
int LuaEngine::l_weather_add(lua_State*L){auto*e=self(L);const char*n=luaL_checkstring(L,1);float v=(float)luaL_checknumber(L,2);float t=(float)luaL_optnumber(L,3,0.0);lua_pushboolean(L,e->weather_.add(n,v,t));return 1;}
int LuaEngine::l_weather_reset(lua_State*L){auto*e=self(L);const char*n=luaL_checkstring(L,1);float t=(float)luaL_optnumber(L,2,0.0);lua_pushboolean(L,e->weather_.reset(n,t));return 1;}
int LuaEngine::l_weather_value(lua_State*L){auto*e=self(L);float v{};if(!e->weather_.value(luaL_checkstring(L,1),v)){lua_pushnil(L);return 1;}lua_pushnumber(L,v);return 1;}
int LuaEngine::l_weather_id(lua_State*L){lua_pushinteger(L,self(L)->weather_.currentWeatherId());return 1;}
int LuaEngine::l_player_position(lua_State*L){Vec3 v{};if(!self(L)->coords_.read(v)){lua_pushnil(L);return 1;}lua_pushnumber(L,v.x);lua_pushnumber(L,v.y);lua_pushnumber(L,v.z);return 3;}
int LuaEngine::l_notify(lua_State*L){auto*e=self(L);e->notify_(luaL_checkstring(L,1));return 0;}
int LuaEngine::l_hotkey_bind(lua_State*L){
    auto*e=self(L);const char*ch=luaL_checkstring(L,1);luaL_checktype(L,2,LUA_TFUNCTION);const char*label=luaL_optstring(L,3,nullptr);
    lua_pushvalue(L,2);int ref=luaL_ref(L,LUA_REGISTRYINDEX);e->refs_.push_back(ref);std::string id="lua."+std::to_string(++e->hotkeyCounter_);std::string persisted=e->config_.hotkey(id,ch);std::string shown=label?label:(std::string("Lua: ")+ch);
    bool ok=e->hotkeys_.add(id,shown,persisted,[e,ref]{e->invokeRef(ref);});lua_pushboolean(L,ok);return 1;
}
void LuaEngine::invokeRef(int ref){if(!L_)return;lua_rawgeti(L_,LUA_REGISTRYINDEX,ref);if(lua_pcall(L_,0,0,0)!=LUA_OK){const char*e=lua_tostring(L_,-1);notify_(std::string("Lua hotkey error: ")+(e?e:"unknown"));lua_pop(L_,1);}}
}
