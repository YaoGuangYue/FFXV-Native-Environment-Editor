#include "GameTime.h"
#include "FFXVRuntime.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

namespace ffxv {
namespace {
constexpr std::uintptr_t TimeHookOffset = 0x02C5306C;
constexpr std::size_t HookLength = 14;
constexpr std::array<int,20> TimeSignature{
    0xF3,0x48,0x0F,0x2C,0xC0,0x48,-1,-1,-1,0x75,0x03,0x48,0x01,0x03,0x48,-1,-1,-1,-1,0x48
};
constexpr std::array<std::uint8_t,HookLength> ExpectedHook{
    0x48,0x8B,0x5C,0x24,0x30,0x48,0x8B,0x74,0x24,0x38,0x48,0x83,0xC4,0x20
};
constexpr std::array<std::uint8_t,3> TimeAdvanceOriginal{0x48,0x01,0x03};
constexpr std::array<std::uint8_t,3> TimeAdvanceFrozen{0x90,0x90,0x90};

constexpr std::uintptr_t ClockAccessorOffset = 0x0EE6C820;
constexpr std::uintptr_t ClockSetterOffset = 0x0EE6DB30;
constexpr std::uintptr_t RefreshAccessorOffset = 0x08F63560;
constexpr std::uintptr_t RefreshOffset = 0x05E196F0;
constexpr std::uintptr_t WeatherApplyOffset = 0x076462E0;
constexpr std::size_t SupportedImageSize = 0x0FECB000;

constexpr std::array<std::uint8_t,8> ClockAccessorPrefix{0x48,0x8B,0x05,0x11,0xF5,0x2E,0xF6,0xC3};
constexpr std::array<std::uint8_t,10> ClockSetterPrefix{0x48,0x8B,0x01,0x49,0xBA,0x00,0xD0,0xF3,0x08,0x06};
constexpr std::array<std::uint8_t,10> RefreshAccessorPrefix{0x48,0x89,0x5C,0x24,0x10,0x57,0x48,0x83,0xEC,0x20};
constexpr std::array<std::uint8_t,13> RefreshPrefix{0x57,0x48,0x83,0xEC,0x30,0x48,0xC7,0x44,0x24,0x20,0xFE,0xFF,0xFF};
constexpr std::array<std::uint8_t,16> WeatherApplyPrefix{
    0x48,0x89,0xE0,0x55,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x8D,0xA8,0xB1,0xFF
};

bool match(const std::uint8_t* p){
    for(std::size_t i=0;i<TimeSignature.size();++i)
        if(TimeSignature[i]>=0&&p[i]!=static_cast<std::uint8_t>(TimeSignature[i]))return false;
    return true;
}
bool looksPtr(std::uintptr_t p){return p>=0x10000ull&&p<0x0000800000000000ull;}
template<std::size_t N> bool prefixMatches(std::uintptr_t address,const std::array<std::uint8_t,N>& expected){
    return FFXVRuntime::readable(address,N)&&std::memcmp(reinterpret_cast<const void*>(address),expected.data(),N)==0;
}
void writeAbsoluteJump(std::uint8_t* out,std::uintptr_t destination){
    out[0]=0xFF;out[1]=0x25;out[2]=out[3]=out[4]=out[5]=0;std::memcpy(out+6,&destination,sizeof(destination));
}
std::size_t imageSize(std::uintptr_t base){
    if(!base||!FFXVRuntime::readable(base,sizeof(IMAGE_DOS_HEADER)))return 0;
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return 0;
    const auto ntAddress=base+static_cast<std::uintptr_t>(dos->e_lfanew);
    if(!FFXVRuntime::readable(ntAddress,sizeof(IMAGE_NT_HEADERS64)))return 0;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(ntAddress);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC)return 0;
    return static_cast<std::size_t>(nt->OptionalHeader.SizeOfImage);
}
}

GameTime::~GameTime(){shutdown();}

std::uintptr_t GameTime::findPatternSite(std::uintptr_t& advanceSite) const {
    advanceSite=0;
    const auto base=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if(!base||!FFXVRuntime::readable(base,sizeof(IMAGE_DOS_HEADER))) return 0;

    const auto preferredHook=base+TimeHookOffset;
    const auto preferredPattern=preferredHook-0xE;
    if(FFXVRuntime::readable(preferredPattern,TimeSignature.size()) &&
       FFXVRuntime::readable(preferredHook,ExpectedHook.size()) &&
       match(reinterpret_cast<const std::uint8_t*>(preferredPattern)) &&
       std::memcmp(reinterpret_cast<const void*>(preferredHook),ExpectedHook.data(),ExpectedHook.size())==0){
        advanceSite=preferredPattern+0xB;
        return preferredHook;
    }

    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE) return 0;
    const auto ntAddress=base+static_cast<std::uintptr_t>(dos->e_lfanew);
    if(!FFXVRuntime::readable(ntAddress,sizeof(IMAGE_NT_HEADERS64))) return 0;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(ntAddress);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC) return 0;

    const auto* section=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i){
        if(!(section[i].Characteristics&IMAGE_SCN_MEM_EXECUTE)) continue;
        const auto begin=base+section[i].VirtualAddress;
        const auto end=begin+static_cast<std::size_t>(section[i].Misc.VirtualSize);
        auto cursor=begin;
        while(cursor<end){
            MEMORY_BASIC_INFORMATION mbi{};
            if(!VirtualQuery(reinterpret_cast<const void*>(cursor),&mbi,sizeof(mbi))) break;
            const auto rb=std::max(cursor,reinterpret_cast<std::uintptr_t>(mbi.BaseAddress));
            const auto re=std::min(end,reinterpret_cast<std::uintptr_t>(mbi.BaseAddress)+mbi.RegionSize);
            const bool readable=mbi.State==MEM_COMMIT && !(mbi.Protect&(PAGE_NOACCESS|PAGE_GUARD));
            if(readable && re>rb+TimeSignature.size()){
                const auto* bytes=reinterpret_cast<const std::uint8_t*>(rb);
                const auto size=static_cast<std::size_t>(re-rb);
                for(std::size_t off=0;off+TimeSignature.size()<=size;++off){
                    if(!match(bytes+off)) continue;
                    const auto pattern=rb+off;
                    const auto hook=pattern+0xE;
                    if(FFXVRuntime::readable(hook,ExpectedHook.size()) &&
                       std::memcmp(reinterpret_cast<const void*>(hook),ExpectedHook.data(),ExpectedHook.size())==0){
                        advanceSite=pattern+0xB;
                        return hook;
                    }
                }
            }
            if(re<=cursor) break;
            cursor=re;
        }
    }
    return 0;
}

bool GameTime::installCapture(std::uintptr_t hook,std::uintptr_t advanceSite){
    if(!hook||!FFXVRuntime::readable(hook,HookLength))return false;
    if(std::memcmp(reinterpret_cast<const void*>(hook),ExpectedHook.data(),ExpectedHook.size())!=0)return false;
    std::memcpy(original_.data(),reinterpret_cast<const void*>(hook),original_.size());

    constexpr std::size_t CaveSize=0x1000;
    constexpr std::size_t SlotOffset=0x800;
    auto* cave=static_cast<std::uint8_t*>(VirtualAlloc(nullptr,CaveSize,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    if(!cave)return false;
    std::memset(cave,0x90,CaveSize);
    const auto slotAddress=reinterpret_cast<std::uintptr_t>(cave+SlotOffset);
    std::memset(cave+SlotOffset,0,8);

    std::vector<std::uint8_t> code;code.reserve(256);
    auto b=[&](std::initializer_list<std::uint8_t> xs){code.insert(code.end(),xs.begin(),xs.end());};
    auto q64=[&](std::uintptr_t v){const auto* p=reinterpret_cast<const std::uint8_t*>(&v);code.insert(code.end(),p,p+8);};

    b({0x50,0x48,0xB8});q64(slotAddress);b({0x48,0x89,0x18,0x58});
    b({0x48,0xB8});q64(reinterpret_cast<std::uintptr_t>(&nativeClimateState_));
    b({0x80,0x38,0x01});
    const std::size_t skipPos=code.size();b({0x0F,0x85,0,0,0,0});

    b({0x9C,0x50,0x51,0x52,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,0x41,0x54});
    b({0x49,0x89,0xE4});
    b({0x48,0x83,0xE4,0xF0});
    b({0x48,0x81,0xEC,0xA0,0x00,0x00,0x00});
    b({0xF3,0x0F,0x7F,0x44,0x24,0x30});b({0xF3,0x0F,0x7F,0x4C,0x24,0x40});
    b({0xF3,0x0F,0x7F,0x54,0x24,0x50});b({0xF3,0x0F,0x7F,0x5C,0x24,0x60});
    b({0xF3,0x0F,0x7F,0x64,0x24,0x70});b({0xF3,0x0F,0x7F,0x6C,0x24,0x80});
    b({0x48,0xB9});q64(reinterpret_cast<std::uintptr_t>(this));
    b({0x48,0xB8});q64(reinterpret_cast<std::uintptr_t>(&GameTime::dispatchWeatherThunk));b({0xFF,0xD0});
    b({0xF3,0x0F,0x6F,0x44,0x24,0x30});b({0xF3,0x0F,0x6F,0x4C,0x24,0x40});
    b({0xF3,0x0F,0x6F,0x54,0x24,0x50});b({0xF3,0x0F,0x6F,0x5C,0x24,0x60});
    b({0xF3,0x0F,0x6F,0x64,0x24,0x70});b({0xF3,0x0F,0x6F,0x6C,0x24,0x80});
    b({0x4C,0x89,0xE4});
    b({0x41,0x5C,0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5A,0x59,0x58,0x9D});

    const std::size_t skipTarget=code.size();
    const auto rel=static_cast<std::int32_t>(skipTarget-(skipPos+6));
    std::memcpy(code.data()+skipPos+2,&rel,4);

    code.insert(code.end(),original_.begin(),original_.end());
    std::array<std::uint8_t,HookLength> back{};writeAbsoluteJump(back.data(),hook+HookLength);code.insert(code.end(),back.begin(),back.end());
    if(code.size()>=SlotOffset){VirtualFree(cave,0,MEM_RELEASE);return false;}
    std::memcpy(cave,code.data(),code.size());

    std::array<std::uint8_t,HookLength> patch{};writeAbsoluteJump(patch.data(),reinterpret_cast<std::uintptr_t>(cave));
    DWORD old{};if(!VirtualProtect(reinterpret_cast<void*>(hook),patch.size(),PAGE_EXECUTE_READWRITE,&old)){VirtualFree(cave,0,MEM_RELEASE);return false;}
    std::memcpy(reinterpret_cast<void*>(hook),patch.data(),patch.size());FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(hook),patch.size());
    DWORD ignored{};VirtualProtect(reinterpret_cast<void*>(hook),patch.size(),old,&ignored);

    hook_=hook;advanceSite_=advanceSite;cave_=cave;pointerSlot_=reinterpret_cast<volatile std::uintptr_t*>(cave+SlotOffset);installed_=true;return true;
}

bool GameTime::resolveClockBridge(){
    clockBridgeReady_=false;clockAccessor_=nullptr;clockSetter_=nullptr;refreshAccessor_=nullptr;refresh_=nullptr;
    const auto base=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));if(!base)return false;
    const auto accessor=base+ClockAccessorOffset, setter=base+ClockSetterOffset, refreshAccessor=base+RefreshAccessorOffset, refresh=base+RefreshOffset;
    if(!prefixMatches(accessor,ClockAccessorPrefix)||!prefixMatches(setter,ClockSetterPrefix)||
       !prefixMatches(refreshAccessor,RefreshAccessorPrefix)||!prefixMatches(refresh,RefreshPrefix))return false;
    clockAccessor_=reinterpret_cast<ClockAccessorFn>(accessor);clockSetter_=reinterpret_cast<ClockSetterFn>(setter);
    refreshAccessor_=reinterpret_cast<RefreshAccessorFn>(refreshAccessor);refresh_=reinterpret_cast<RefreshFn>(refresh);
    clockBridgeReady_=true;return true;
}

bool GameTime::install(){
    if(installed_)return true;
    std::uintptr_t advance{};const auto hook=findPatternSite(advance);if(!hook)return false;
    if(!installCapture(hook,advance))return false;
    const auto base=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    nativeClimateSubmitReady_=imageSize(base)==SupportedImageSize&&prefixMatches(base+WeatherApplyOffset,WeatherApplyPrefix);
    weatherApply_=nativeClimateSubmitReady_?reinterpret_cast<WeatherApplyFn>(base+WeatherApplyOffset):nullptr;
    resolveClockBridge();
    return true;
}

bool GameTime::queueNativeClimate(std::uintptr_t weatherMgr,const std::string& baseName,
                                  std::uint32_t weatherType,float weight,std::uint32_t lane,std::uint8_t extraNotify){
    if(!installed_||!nativeClimateSubmitReady_||!weatherApply_)return false;
    if(!looksPtr(weatherMgr)||baseName.empty()||baseName.size()>=sizeof(nativeClimateRequest_.name))return false;
    if(weatherType>2||lane>1||!std::isfinite(weight))return false;
    if(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&nativeClimateState_),0,0)!=0)return false;
    WeatherApplyRequest req{};req.manager=weatherMgr;req.type=weatherType;req.weight=weight;req.lane=lane;req.notify=extraNotify;
    std::memcpy(req.name,baseName.data(),baseName.size());req.name[baseName.size()]='\0';nativeClimateRequest_=req;
    MemoryBarrier();InterlockedExchange(reinterpret_cast<volatile LONG*>(&nativeClimateState_),1);return true;
}

void __fastcall GameTime::dispatchWeatherThunk(GameTime* self){
    if(!self||!self->weatherApply_||!self->nativeClimateSubmitReady_)return;
    if(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&self->nativeClimateState_),2,1)!=1)return;
    const auto req=self->nativeClimateRequest_;struct NameRef{const char* ptr;} nameRef{req.name};
    if(looksPtr(req.manager)&&req.type<=2&&req.lane<=1&&std::isfinite(req.weight)&&req.name[0]){
        self->weatherApply_(reinterpret_cast<void*>(req.manager),&nameRef,req.type,req.weight,req.lane,req.notify);
    }
    MemoryBarrier();InterlockedExchange(reinterpret_cast<volatile LONG*>(&self->nativeClimateState_),0);
}

bool GameTime::readTicks(std::uint64_t& ticks) const{
    ticks=0;if(!installed_||!pointerSlot_)return false;MemoryBarrier();const auto p=*pointerSlot_;
    if(!looksPtr(p)||!FFXVRuntime::readable(p,sizeof(std::uint64_t)))return false;
    std::memcpy(&ticks,reinterpret_cast<const void*>(p),sizeof(ticks));return true;
}

bool GameTime::readClock(int& hour,int& minute,int& second) const{
    hour=minute=second=0;std::uint64_t ticks{};if(!readTicks(ticks))return false;const auto tod=ticks%OneDayTicks;
    hour=static_cast<int>(tod/OneHourTicks);const auto hr=tod%OneHourTicks;minute=static_cast<int>(hr/OneMinuteTicks);second=static_cast<int>((hr%OneMinuteTicks)/OneSecondTicks);
    return hour>=0&&hour<24&&minute>=0&&minute<60&&second>=0&&second<60;
}

bool GameTime::directWriteTicks(std::uintptr_t target,std::uint64_t ticks) const{
    if(!looksPtr(target))return false;SIZE_T wrote{};return WriteProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(target),&ticks,sizeof(ticks),&wrote)&&wrote==sizeof(ticks);
}

bool GameTime::stepHours(int hours){
    if(hours==0)return true;std::uint64_t ticks{};if(!readTicks(ticks))return false;const auto p=pointerSlot_?*pointerSlot_:0;if(!looksPtr(p))return false;
    const auto magnitude=static_cast<std::uint64_t>(hours>0?hours:-static_cast<long long>(hours))*OneHourTicks;
    std::uint64_t next{};if(hours>0){constexpr auto Max=static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());if(ticks>Max-magnitude)return false;next=ticks+magnitude;}else next=ticks<magnitude?0:ticks-magnitude;
    void* refreshTarget=nullptr;if(clockBridgeReady_&&refreshAccessor_){refreshTarget=refreshAccessor_();if(!looksPtr(reinterpret_cast<std::uintptr_t>(refreshTarget)))refreshTarget=nullptr;}
    bool wrote=false;const auto dayStart=ticks-(ticks%OneDayTicks);const auto nextDayStart=next-(next%OneDayTicks);
    if(clockBridgeReady_&&clockAccessor_&&clockSetter_&&nextDayStart==dayStart){
        void* clock=clockAccessor_();if(clock){const float ratio=static_cast<float>(static_cast<double>(next-dayStart)/static_cast<double>(OneDayTicks));clockSetter_(clock,ratio,false);wrote=true;}
    }
    if(!wrote){if(!directWriteTicks(p,next))return false;wrote=true;}
    if(refreshTarget&&refresh_)refresh_(refreshTarget);
    std::uint64_t actual{};if(!readTicks(actual))return false;
    const auto delta=actual>=next?actual-next:next-actual;return wrote&&delta<=OneSecondTicks/10ull;
}

bool GameTime::setFrozen(bool frozen){
    if(!installed_||!advanceSite_)return false;
    const auto& wanted=frozen?TimeAdvanceFrozen:TimeAdvanceOriginal;
    const auto& expected=frozen?TimeAdvanceOriginal:TimeAdvanceFrozen;
    for(int attempt=0;attempt<3;++attempt){
        if(!FFXVRuntime::readable(advanceSite_,3))return false;
        std::array<std::uint8_t,3> current{};std::memcpy(current.data(),reinterpret_cast<const void*>(advanceSite_),current.size());
        if(current==wanted){frozen_=frozen;return true;}
        if(current!=expected)return false;
        DWORD old{};if(!VirtualProtect(reinterpret_cast<void*>(advanceSite_),wanted.size(),PAGE_EXECUTE_READWRITE,&old))continue;
        std::memcpy(reinterpret_cast<void*>(advanceSite_),wanted.data(),wanted.size());FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(advanceSite_),wanted.size());DWORD ignored{};VirtualProtect(reinterpret_cast<void*>(advanceSite_),wanted.size(),old,&ignored);
        std::array<std::uint8_t,3> verify{};std::memcpy(verify.data(),reinterpret_cast<const void*>(advanceSite_),verify.size());if(verify==wanted){frozen_=frozen;return true;}Sleep(0);
    }
    return false;
}

void GameTime::shutdown(){
    if(installed_&&frozen_)setFrozen(false);
    if(installed_&&hook_){
        DWORD old{};if(VirtualProtect(reinterpret_cast<void*>(hook_),original_.size(),PAGE_EXECUTE_READWRITE,&old)){
            std::memcpy(reinterpret_cast<void*>(hook_),original_.data(),original_.size());FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(hook_),original_.size());
            DWORD ignored{};VirtualProtect(reinterpret_cast<void*>(hook_),original_.size(),old,&ignored);
        }
    }
    if(cave_)VirtualFree(cave_,0,MEM_RELEASE);
    installed_=false;frozen_=false;clockBridgeReady_=false;nativeClimateSubmitReady_=false;hook_=advanceSite_=0;cave_=nullptr;pointerSlot_=nullptr;
    nativeClimateState_=0;nativeClimateRequest_={};clockAccessor_=nullptr;clockSetter_=nullptr;refreshAccessor_=nullptr;refresh_=nullptr;weatherApply_=nullptr;
}

}
