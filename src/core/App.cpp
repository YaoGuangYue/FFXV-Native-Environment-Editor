#include "App.h"
#include "../lua/LuaEngine.h"
#include "../ui/Overlay.h"
#include "../render/D3D11Hook.h"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <thread>
#include <string_view>

namespace ffxv {
namespace {
std::string parameterHotkeyId(const std::string& parameter,float delta){
    std::string safe;safe.reserve(parameter.size());
    for(const unsigned char c:parameter) safe.push_back((std::isalnum(c)||c=='_')?static_cast<char>(c):'_');
    return std::string("parameter.")+safe+(delta<0.0f?".decrease":".increase");
}

struct WeatherVariantNameParts {
    std::string stem;
    std::string suffix;
    int variant{-1};
};

WeatherVariantNameParts splitWeatherVariantName(const std::string& name){
    WeatherVariantNameParts out{};
    std::string core=name;
    const auto presetPos=core.rfind(" preset");
    if(presetPos!=std::string::npos){out.suffix=core.substr(presetPos);core.resize(presetPos);}
    if(core.size()>=2&&core[core.size()-2]=='_'){
        const char v=static_cast<char>(std::toupper(static_cast<unsigned char>(core.back())));
        if(v>='A'&&v<='C'){out.variant=v-'A';out.stem=core.substr(0,core.size()-2);return out;}
    }
    out.stem=core;
    return out;
}

bool sameWeatherVariantFamily(const std::string& a,const std::string& b){
    const auto pa=splitWeatherVariantName(a),pb=splitWeatherVariantName(b);
    if(pa.stem.empty()||pb.stem.empty()||pa.variant<0||pb.variant<0)return false;
    auto fold=[](std::string v){for(char& c:v)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return v;};
    return fold(pa.stem)==fold(pb.stem);
}

bool weatherNameMatchesType(const std::string& name,std::uint32_t type){
    const auto p=splitWeatherVariantName(name);return p.variant>=0&&static_cast<std::uint32_t>(p.variant)==type;
}

std::string weatherNameForType(const std::string& baseName,std::uint32_t type,bool keepPresetSuffix=true){
    const auto p=splitWeatherVariantName(baseName);
    if(p.variant<0||type>2)return baseName;
    std::string out=p.stem+"_"+static_cast<char>('A'+type);
    if(keepPresetSuffix)out+=p.suffix;
    return out;
}

std::uint32_t nativeWeatherFamilyHash(const std::string& stem){
    std::uint32_t h=0;
    for(const unsigned char raw:stem){
        const auto signedByte=static_cast<std::int8_t>(raw);
        h=h*0x65u+static_cast<std::int32_t>(signedByte);
    }
    return (h%100000000u)*10u;
}

// WEATHER000717 display names may contain a hierarchy (the resource uses '#',
// while the player-facing list uses '_').  The native submit path only needs a
// string whose family hash resolves to the selected A-family ID.  Prefer a
// readable suffix when one maps exactly; otherwise build a short printable
// hash-equivalent token from the authoritative resource ID.
std::string nativeWeatherHashAlias(std::uint32_t familyId){
    if(!familyId||familyId%10u!=0u)return {};
    constexpr std::uint64_t HashMod=100000000ull;
    constexpr std::uint64_t U32Mod=0x100000000ull;
    constexpr std::uint64_t Base=101ull;
    constexpr std::uint64_t Limit=Base*Base*Base*Base*Base;
    const std::uint64_t q=familyId/10u;
    const std::uint64_t maxK=(0xFFFFFFFFull-q)/HashMod;
    for(std::uint64_t k=0;k<=maxK;++k){
        const std::uint64_t target=q+HashMod*k;
        if(target>=U32Mod)continue;
        const std::uint64_t maxM=(Limit-1u-target)/U32Mod;
        for(std::uint64_t m=0;m<=maxM;++m){
            std::uint64_t value=target+U32Mod*m;
            char token[5]{};bool printable=true;
            for(int i=4;i>=0;--i){
                const auto digit=static_cast<unsigned>(value%Base);value/=Base;
                if(digit<33u||digit>100u){printable=false;break;}
                token[i]=static_cast<char>(digit);
            }
            if(!printable||value!=0)continue;
            std::string out(token,sizeof(token));
            if(nativeWeatherFamilyHash(out)==familyId)return out;
        }
    }
    return {};
}

std::string nativeWeatherSubmitStem(const WeatherVariantNameParts& parts,std::uint32_t familyId){
    if(parts.stem.empty()||!familyId)return {};
    if(nativeWeatherFamilyHash(parts.stem)==familyId)return parts.stem;
    // Complex resource paths are displayed with '_' separators.  Try every
    // suffix so entries such as area_area_weather_C resolve to area_weather.
    for(std::size_t pos=parts.stem.find('_');pos!=std::string::npos;pos=parts.stem.find('_',pos+1)){
        if(pos+1>=parts.stem.size())continue;
        const auto candidate=parts.stem.substr(pos+1);
        if(nativeWeatherFamilyHash(candidate)==familyId)return candidate;
    }
    return nativeWeatherHashAlias(familyId);
}

}
App& App::instance(){static App* a=new App;return *a;}
void App::start(HMODULE self){
    if(started_.exchange(true))return;
    self_=self;config=Config::load(self);
    std::filesystem::create_directories(config.root/L"logs");
    log("RELEASE_LOG session_start version=v1.1.1 ui_scale="+std::to_string(config.uiScale)+" text_scale="+std::to_string(config.textScale));

    coords=std::make_unique<CoordinateResolver>();
    presets=std::make_unique<PresetStore>(config.root);presets->ensure();
    lua=std::make_unique<LuaEngine>(weather,*coords,hotkeys,config,[this](std::string s){notify(std::move(s));});
    overlay=std::make_unique<Overlay>(*this);
    renderer=std::make_unique<D3D11Hook>(*this);
    initHostApi();
    weather.sampleHour=config.sampleHour;

    // Register configuration-only hotkeys now. They cannot execute until the
    installBuiltInHotkeys();
    for(const auto& spec:config.parameterHotkeys()) installParameterHotkey(spec);

    // Delay runtime-dependent initialization until the game services are ready.
    std::thread([this]{
        constexpr DWORD InitialGraceMs=1500;
        constexpr DWORD RetryMs=250;
        Sleep(InitialGraceMs);
        const auto begin=GetTickCount64();
        std::string lastStatus;
        std::uint64_t lastStatusLog=0;

        while(started_.load()){
            const bool ok=runtime.resolve();
            const auto now=GetTickCount64();
            const auto status=runtime.status();
            if(ok){
                log("RELEASE_LOG runtime_ready");
                break;
            }
            if(status!=lastStatus){
                lastStatus=status;lastStatusLog=now;
                log(std::string("RELEASE_LOG runtime_wait state=")+status);
            }
            Sleep(RetryMs);
        }
        if(!started_.load())return;

        lua->start(config.root/L"scripts");
        plugins.loadAll(config.root/L"plugins",hostApi());

        if(!renderer->install()){
            log("RELEASE_LOG renderer_failed");
            return;
        }
        log("RELEASE_LOG renderer_ready");
        notify("FFXV Native Environment Editor v1.1.1 ready");

        std::thread([this]{
            Sleep(1500);
            for(int i=0;i<12&&started_.load();++i){
                if(weather.initializeResource()){log("RELEASE_LOG weather_resource_ready");notify("Weather resource ready");return;}
                Sleep(5000);
            }
            if(started_.load()){log("RELEASE_LOG weather_resource_unavailable");notify("Weather resource mirror not found; direct set still available");}
        }).detach();
    }).detach();
}

void App::stop(){log("RELEASE_LOG session_stop");started_=false;}
void App::onFrame(){
    runtime.refresh();
    ensureGameTimeInstalled();
    {std::uint32_t id{};std::string name;if(nativeWeatherSelection(id,name))weather.setDetectedNativeWeatherKey(id,name);else weather.clearDetectedNativeWeatherKey();}
    int hh=0,mm=0,ss=0;if(gameTime.readClock(hh,mm,ss))weather.sampleHour=static_cast<float>(hh)+static_cast<float>(mm)/60.0f;
    const bool emergencyResetDown=(GetAsyncKeyState(VK_CONTROL)&0x8000)!=0&&(GetAsyncKeyState(VK_F10)&0x8000)!=0;
    if(emergencyResetDown&&!emergencyResetWasDown_)resetUserParametersAndHotkeys();
    emergencyResetWasDown_=emergencyResetDown;
    if(auto changed=hotkeys.captureTick()){
        if(changed->assigned)config.saveHotkey(changed->id,changed->chord);
        else log("RELEASE_LOG hotkey_conflict");
    }
    hotkeys.tick(overlayVisible);
    plugins.frame();
    if(overlay){overlay->drawHud();if(overlayVisible)overlay->draw();}
}
bool App::stepGameTime(int hours){
    if(!gameTime.stepHours(hours)){log("RELEASE_LOG time_step hours="+std::to_string(hours)+" result=failed");return false;}
    int hh=0,mm=0,ss=0;
    if(gameTime.readClock(hh,mm,ss))
        weather.sampleHour=static_cast<float>(hh)+static_cast<float>(mm)/60.0f+static_cast<float>(ss)/3600.0f;
    log("RELEASE_LOG time_step hours="+std::to_string(hours)+" result=ok");
    return true;
}

bool App::toggleGameTimePause(){
    const bool target=!gameTime.frozen();
    const bool ok=gameTime.setFrozen(target);
    log(std::string("RELEASE_LOG time_pause state=")+(target?"paused":"running")+" result="+(ok?"ok":"failed"));
    return ok;
}

bool App::submitNativeWeatherKey(std::uint32_t id,const std::string& name){
    auto fail=[this,&name](const char* reason){log(std::string("RELEASE_LOG weather_switch target=")+name+" result=failed reason="+reason);return false;};
    if(!id||name.empty())return fail("invalid_selection");
    if(!gameTime.nativeClimateQueueReady())return fail("time_bridge_not_ready");
    if(gameTime.nativeClimatePending())return fail("busy");
    runtime.refresh();
    const auto& c=runtime.context();
    if(!c.weatherMgr)return fail("weather_service_unavailable");

    if(!canRestoreNativeWeather()){
        std::uint32_t restoreId{};std::string restoreName;
        if(!nativeWeatherSelection(restoreId,restoreName)){
            restoreId=weather.currentWeatherId();
            (void)weather.resourceWeatherName(restoreId,restoreName);
        }
        if(restoreId&&!restoreName.empty()){nativeWeatherRestoreId_=restoreId;nativeWeatherRestoreName_=std::move(restoreName);}
    }

    const auto parts=splitWeatherVariantName(name);
    if(parts.variant<0||parts.variant>2||parts.stem.empty())return fail("unsupported_weather_name");
    const auto weatherType=static_cast<std::uint32_t>(parts.variant);
    if(id<weatherType)return fail("invalid_weather_id");
    // The resource ID is authoritative.  Every retail A/B/C group is
    // consecutive, so A-family = selected ID - variant.  Do not reject a valid
    // hierarchical WeatherKey merely because its display name hashes differently.
    const auto familyId=id-weatherType;
    if(!familyId||familyId%10u!=0u)return fail("invalid_weather_family");
    const auto submitStem=nativeWeatherSubmitStem(parts,familyId);
    if(submitStem.empty()||nativeWeatherFamilyHash(submitStem)!=familyId)return fail("weather_name_resolve_failed");

    constexpr float Weight=1.0f;
    constexpr std::uint32_t Lane=0;
    constexpr std::uint8_t ExtraNotify=0;
    if(!gameTime.queueNativeClimate(c.weatherMgr,submitStem,weatherType,Weight,Lane,ExtraNotify))return fail("queue_failed");

    log(std::string("RELEASE_LOG weather_switch target=")+name+" result=queued");
    return true;
}

bool App::restoreNativeWeather(){
    if(!canRestoreNativeWeather()){log("RELEASE_LOG weather_restore result=failed reason=no_restore_point");return false;}
    const auto id=nativeWeatherRestoreId_;const auto name=nativeWeatherRestoreName_;
    if(!submitNativeWeatherKey(id,name)){log("RELEASE_LOG weather_restore result=failed reason=switch_failed");return false;}
    nativeWeatherRestoreId_=0;nativeWeatherRestoreName_.clear();
    log(std::string("RELEASE_LOG weather_restore target=")+name+" result=queued");
    return true;
}

bool App::resetUserParametersAndHotkeys(){
    hotkeys.cancelCapture();hotkeys.clearCaptureConflict();
    const bool parametersOk=weather.resetAll(0.0f);
    const bool hadWeatherRestore=canRestoreNativeWeather();
    const bool weatherOk=!hadWeatherRestore||restoreNativeWeather();
    if(overlay)overlay->resetLocalEdits();
    // Ctrl+F10 is the player's recovery chord: clear every NEE-created parameter
    // shortcut, restore built-ins to defaults, and return an editor-switched weather
    // to the native weather captured before the first switch when possible.
    hotkeys.removePrefix("parameter.");
    parameterHotkeys_.clear();
    config.resetHotkeys();
    installBuiltInHotkeys();
    log(std::string("RELEASE_LOG recovery_reset result=")+((parametersOk&&weatherOk)?"ok":"partial"));
    if(parametersOk&&weatherOk)notify("NEE parameters and hotkeys reset");
    else if(parametersOk)notify("NEE parameters/hotkeys reset; native weather restore is busy");
    else notify("NEE hotkeys reset; parameter reset failed");
    return parametersOk&&weatherOk;
}

bool App::nativeWeatherSelection(std::uint32_t& id,std::string& name) const{
    id=0;name.clear();
    if(!runtime.ready()||!weather.resourceLoaded())return false;
    const auto& c=runtime.context();const auto wm=c.weatherMgr;if(!wm)return false;
    const auto count=FFXVRuntime::read<std::uint32_t>(wm+0xE0).value_or(0);
    const auto capacity=FFXVRuntime::read<std::uint32_t>(wm+0xE4).value_or(0);
    const auto d8=FFXVRuntime::read<std::uintptr_t>(wm+0xD8).value_or(0);
    if(!d8||!count||count>capacity||capacity>0x10000u)return false;
    const auto addr=d8+static_cast<std::uintptr_t>(count-1u)*0x40u;
    if(!FFXVRuntime::readable(addr,0x40))return false;
    const auto vtable=FFXVRuntime::read<std::uintptr_t>(addr+0x00).value_or(0);
    const auto owner=FFXVRuntime::read<std::uintptr_t>(addr+0x08).value_or(0);
    const auto weatherId=FFXVRuntime::read<std::uint32_t>(addr+0x10).value_or(0);
    const auto weatherType=FFXVRuntime::read<std::uint32_t>(addr+0x14).value_or(0xFFFFFFFFu);
    const auto self=FFXVRuntime::read<std::uintptr_t>(addr+0x38).value_or(0);
    if(!vtable||owner!=wm||!weatherId||weatherType>2||self!=addr)return false;

    std::string baseName;if(!weather.resourceWeatherName(weatherId,baseName)||baseName.empty())return false;
    if(weatherType==0){id=weatherId;name=weatherNameForType(baseName,0);return true;}

    const auto i8=FFXVRuntime::read<std::uint32_t>(wm+0x08).value_or(0)&0xFFFFu;
    const auto i18=FFXVRuntime::read<std::uint32_t>(wm+0x18).value_or(0)&0xFFFFu;
    const auto i28=FFXVRuntime::read<std::uint32_t>(wm+0x28).value_or(0)&0xFFFFu;
    const auto i38=FFXVRuntime::read<std::uint32_t>(wm+0x38).value_or(0)&0xFFFFu;
    if(i8==i18&&i8==i28&&i8==i38&&i8>=weatherType){
        for(int bias: {0,-1}){
            const auto curSigned=static_cast<long long>(i8)+bias;
            const auto baseSigned=static_cast<long long>(i8-weatherType)+bias;
            if(curSigned<0||baseSigned<0)continue;
            Wth2Resource::WeatherKeyEntry baseEntry{},currentEntry{};
            if(!weather.resourceWeatherKeyAtIndex(static_cast<std::uint32_t>(baseSigned),baseEntry))continue;
            if(!weather.resourceWeatherKeyAtIndex(static_cast<std::uint32_t>(curSigned),currentEntry))continue;
            const bool baseMatches=(baseEntry.id==weatherId)||sameWeatherVariantFamily(baseEntry.name,baseName);
            if(baseMatches&&weatherNameMatchesType(baseEntry.name,0)&&weatherNameMatchesType(currentEntry.name,weatherType)&&sameWeatherVariantFamily(baseEntry.name,currentEntry.name)){
                id=currentEntry.id;name=currentEntry.name;return true;
            }
        }
    }

    const auto withSuffix=weatherNameForType(baseName,weatherType,true);
    const auto withoutSuffix=weatherNameForType(baseName,weatherType,false);
    Wth2Resource::WeatherKeyEntry entry{};
    if(weather.resourceWeatherKeyByName(withSuffix,entry)||
       (withoutSuffix!=withSuffix&&weather.resourceWeatherKeyByName(withoutSuffix,entry))){
        id=entry.id;name=entry.name;return true;
    }
    id=weatherId;name=withoutSuffix;return true;
}

void App::ensureGameTimeInstalled(){
    if(gameTime.ready()||!runtime.ready())return;
    const auto now=GetTickCount64();if(now<gameTimeNextInstallAttempt_)return;gameTimeNextInstallAttempt_=now+2000;
    if(gameTime.install())log("RELEASE_LOG time_ready");
}

void App::installBuiltInHotkeys(){
    hotkeys.add("core.overlay","Toggle overlay",config.hotkey("core.overlay","~"),[this]{overlayVisible=!overlayVisible;});
    hotkeys.add("core.info","Toggle info HUD",config.hotkey("core.info","F9"),[this]{config.xyzVisible=!config.xyzVisible;config.saveUi();});
    hotkeys.add("weather.cloud_altitude.increase","Cloud altitude +1000",config.hotkey("weather.cloud_altitude.increase","]"),[this]{if(!weather.add("CLOUD_ALTITUDE",1000.f,0.0f))notify("Cloud altitude: baseline not ready");});
    hotkeys.add("weather.cloud_altitude.decrease","Cloud altitude -1000",config.hotkey("weather.cloud_altitude.decrease","["),[this]{if(!weather.add("CLOUD_ALTITUDE",-1000.f,0.0f))notify("Cloud altitude: baseline not ready");});
    hotkeys.add("time.hour.increase","Time +1 hour",config.hotkey("time.hour.increase","'"),[this]{if(!stepGameTime(+1))notify("Time +1h: clock not ready");});
    hotkeys.add("time.hour.decrease","Time -1 hour",config.hotkey("time.hour.decrease",";"),[this]{if(!stepGameTime(-1))notify("Time -1h: clock not ready");});
    hotkeys.add("time.pause","Pause / resume time",config.hotkey("time.pause",""),[this]{if(!toggleGameTimePause())notify("Time pause: clock not ready");});
}

void App::installParameterHotkey(const ParameterHotkeyConfig& spec){
    if(spec.id.empty()||spec.parameter.empty()||!std::isfinite(spec.delta)||spec.delta==0.0f)return;
    parameterHotkeys_[spec.id]=spec;
    hotkeys.add(spec.id,spec.parameter,config.hotkey(spec.id,""),[this,id=spec.id]{
        const auto it=parameterHotkeys_.find(id);if(it==parameterHotkeys_.end())return;
        if(!weather.add(it->second.parameter,it->second.delta,0.0f))notify("Parameter hotkey failed: "+it->second.parameter);
    });
}

bool App::upsertParameterHotkey(const std::string& parameter,float delta){
    if(!weather.find(parameter)||!std::isfinite(delta)||delta==0.0f)return false;
    ParameterHotkeyConfig spec{parameterHotkeyId(parameter,delta),parameter,delta};
    config.saveParameterHotkey(spec);installParameterHotkey(spec);
    hotkeys.beginCapture(spec.id);
    return true;
}

bool App::updateParameterHotkeyDelta(const std::string& id,float delta){
    auto it=parameterHotkeys_.find(id);if(it==parameterHotkeys_.end()||!std::isfinite(delta)||delta==0.0f)return false;
    const float magnitude=std::abs(delta);
    it->second.delta=id.ends_with(".decrease")?-magnitude:magnitude;
    config.saveParameterHotkey(it->second);installParameterHotkey(it->second);return true;
}

bool App::removeParameterHotkey(const std::string& id){
    const auto erased=parameterHotkeys_.erase(id);hotkeys.remove(id);config.removeParameterHotkey(id);return erased!=0;
}

const ParameterHotkeyConfig* App::parameterHotkey(const std::string& id) const{
    const auto it=parameterHotkeys_.find(id);return it==parameterHotkeys_.end()?nullptr:&it->second;
}

void App::notify(std::string t){std::scoped_lock l(noteMutex_);notes_.push_back({std::move(t),GetTickCount64()});while(notes_.size()>8)notes_.pop_front();}
std::vector<AppNotification> App::notifications(){std::scoped_lock l(noteMutex_);return {notes_.begin(),notes_.end()};}
void App::log(const std::string&t){
    // Release logs contain only coarse lifecycle and user-action events.
    constexpr std::string_view Prefix="RELEASE_LOG ";
    if(t.rfind(Prefix,0)!=0)return;
    std::scoped_lock lock(logMutex_);
    if(config.root.empty())return;
    const auto dir=config.root/L"logs";std::error_code ec;std::filesystem::create_directories(dir,ec);
    if(sessionLogPath_.empty()){
        std::vector<std::filesystem::path> allLogs,logs;
        for(std::filesystem::directory_iterator it(dir,ec),end;!ec&&it!=end;it.increment(ec)){
            if(it->is_regular_file(ec)&&it->path().extension()==L".log")allLogs.push_back(it->path());
        }
        ec.clear();
        for(const auto& path:allLogs){
            const auto fileName=path.filename().wstring();
            // Remove log files created by older builds.
            if(fileName.rfind(L"nee_",0)!=0){std::filesystem::remove(path,ec);ec.clear();continue;}
            logs.push_back(path);
        }
        std::sort(logs.begin(),logs.end(),[](const auto&a,const auto&b){std::error_code ea,eb;return std::filesystem::last_write_time(a,ea)<std::filesystem::last_write_time(b,eb);});
        while(logs.size()>=50){std::filesystem::remove(logs.front(),ec);logs.erase(logs.begin());ec.clear();}
        SYSTEMTIME st{};GetLocalTime(&st);wchar_t name[64]{};
        std::swprintf(name,64,L"nee_%04u%02u%02u_%02u%02u%02u.log",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);
        sessionLogPath_=dir/name;
    }
    std::ofstream f(sessionLogPath_,std::ios::app);if(!f)return;
    SYSTEMTIME st{};GetLocalTime(&st);
    f<<'['<<std::setfill('0')<<std::setw(2)<<st.wHour<<':'<<std::setw(2)<<st.wMinute<<':'<<std::setw(2)<<st.wSecond<<"][T"<<GetCurrentThreadId()<<"] "<<t.substr(Prefix.size())<<'\n';f.flush();
}

void App::initHostApi(){hostApi_={FFXV_NATIVE_ABI_VERSION,&apiWeatherSet,&apiWeatherAdd,&apiWeatherReset,&apiWeatherResetAll,&apiWeatherValue,&apiWeatherId,&apiPlayerPosition,&apiLog,&apiNotify,&apiRegisterHotkey,&apiRegisterPanel,&apiImguiContext};}
bool FFXVN_CALL App::apiWeatherSet(const char*n,float v,float t){return n&&instance().weather.set(n,v,t);}bool FFXVN_CALL App::apiWeatherAdd(const char*n,float v,float t){return n&&instance().weather.add(n,v,t);}bool FFXVN_CALL App::apiWeatherReset(const char*n,float t){return n&&instance().weather.reset(n,t);}bool FFXVN_CALL App::apiWeatherResetAll(float t){return instance().weather.resetAll(t);}bool FFXVN_CALL App::apiWeatherValue(const char*n,float*out){return n&&out&&instance().weather.value(n,*out);}std::uint32_t FFXVN_CALL App::apiWeatherId(){return instance().weather.currentWeatherId();}
bool FFXVN_CALL App::apiPlayerPosition(FFXVNativeVec3*out){if(!out||!instance().coords)return false;Vec3 v{};if(!instance().coords->read(v))return false;*out={v.x,v.y,v.z};return true;}void FFXVN_CALL App::apiLog(const char*t){if(t)instance().log(t);}void FFXVN_CALL App::apiNotify(const char*t){if(t)instance().notify(t);}bool FFXVN_CALL App::apiRegisterHotkey(const char*i,const char*l,const char*c,FFXVNativeVoidCallback cb){return i&&l&&c&&cb&&instance().hotkeys.add(std::string("plugin.")+i,l,instance().config.hotkey(std::string("plugin.")+i,c),[cb]{cb();});}bool FFXVN_CALL App::apiRegisterPanel(const char*i,const char*l,FFXVNativePanelCallback cb){return i&&l&&cb&&instance().plugins.addPanel(i,l,cb);}void* FFXVN_CALL App::apiImguiContext(){return ImGui::GetCurrentContext();}
}
