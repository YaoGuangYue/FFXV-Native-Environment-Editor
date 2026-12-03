#include "FFXVRuntime.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace ffxv {
namespace {
constexpr std::uintptr_t RootOffset = 0xA8E4A3F;
constexpr std::uintptr_t BuildOffset   = 0x16DCCD0;
constexpr std::uintptr_t ApplyOffset     = 0x765F080;
constexpr std::uintptr_t CancelOffset    = 0x086E370;
constexpr int kWeatherPointerOffset = 0x160;
constexpr int kWeatherCountOffset   = 0x168;

bool looksPtr(std::uintptr_t p) { return p >= 0x10000ull && p < 0x0000800000000000ull; }
void write32(std::byte* p, int off, std::int32_t v) { std::memcpy(p+off,&v,4); }
void writeF32(std::byte* p, int off, float v) { std::memcpy(p+off,&v,4); }
void writePtr(std::byte* p, int off, const void* v) { std::memcpy(p+off,&v,sizeof(v)); }
}

bool FFXVRuntime::readable(std::uintptr_t address, std::size_t bytes) {
    if(!address || !bytes) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if(!VirtualQuery(reinterpret_cast<const void*>(address), &mbi, sizeof(mbi))) return false;
    if(mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS|PAGE_GUARD))) return false;
    auto end=address+bytes; auto regionEnd=reinterpret_cast<std::uintptr_t>(mbi.BaseAddress)+mbi.RegionSize;
    return end>=address && end<=regionEnd;
}

bool FFXVRuntime::validatePrefix(std::uintptr_t address, const unsigned char* bytes, std::size_t n) {
    if(!readable(address,n) || std::memcmp(reinterpret_cast<void*>(address),bytes,n)!=0){ status_="unsupported game version"; return false; }
    return true;
}

bool FFXVRuntime::validateHookablePrefix(std::uintptr_t address, const unsigned char* bytes, std::size_t n) {
    if(!readable(address,n)){ status_="runtime operation unavailable"; return false; }
    const auto* cur=reinterpret_cast<const unsigned char*>(address);
    if(std::memcmp(cur,bytes,n)==0)return true;
    // An already-installed runtime patch may replace the entry with a jump.
    const bool absIndirectJump=n>=6 && cur[0]==0xFF && cur[1]==0x25;
    const bool relJump=n>=5 && cur[0]==0xE9;
    if(absIndirectJump||relJump)return true;
    status_="unsupported game version";
    return false;
}

bool FFXVRuntime::resolve() {
    ready_=false; ctx_={};
    auto base=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if(!base){status_="game module unavailable";return false;}
    const std::array<int,20> sig={0x48,0x8B,0x05,-1,-1,-1,-1,0x48,0x89,0xCB,0x48,0x89,0xD7,0x48,0x8B,0xB0,0x20,0x03,0x00,0x00};
    auto s=base+RootOffset;
    if(!readable(s,sig.size())){status_="unsupported game state";return false;}
    auto* b=reinterpret_cast<const unsigned char*>(s);
    for(std::size_t i=0;i<sig.size();++i) if(sig[i]>=0 && b[i]!=sig[i]){status_="unsupported game version";return false;}
    std::int32_t rel{}; std::memcpy(&rel,b+3,4);
    auto global=s+7+static_cast<std::intptr_t>(rel);
    auto root=read<std::uintptr_t>(global); if(!root||!looksPtr(*root)){status_="runtime unavailable";return false;}
    auto wm=read<std::uintptr_t>(*root+0x320); auto gm=read<std::uintptr_t>(*root+0x328);
    if(!wm||!looksPtr(*wm)){status_="weather service unavailable";return false;} if(!gm||!looksPtr(*gm)){status_="environment service unavailable";return false;}
    const unsigned char builder[]={0x40,0x57,0x41,0x56,0x41,0x57,0x48,0x83,0xEC,0x40};
    const unsigned char apply[]={0x57,0x48,0x83,0xEC,0x40,0x48,0xC7,0x44,0x24,0x20};
    const unsigned char cancel[]={0x41,0x56,0x48,0x83,0xEC,0x50};
        if(!validatePrefix(base+BuildOffset,builder,sizeof(builder)))return false;
    // Revalidate the fixed runtime operations once per session.
    if(!operationLayoutValidated_){
        if(!validateHookablePrefix(base+ApplyOffset,apply,sizeof(apply))||
           !validateHookablePrefix(base+CancelOffset,cancel,sizeof(cancel)))return false;
        operationLayoutValidated_=true;
    }
    auto id=read<std::uint32_t>(*wm+0xA4); auto gen=read<std::uint8_t>(*wm+0xE0); auto count=read<int>(*gm+0x70);
    if(!id||!gen||!count||*count<0||*count>100000){status_="runtime validation failed";return false;}
    ctx_={base,global,*root,*wm,*gm,*id,*gen,*count}; ready_=true; status_="ready"; return true;
}

bool FFXVRuntime::refresh(){
    if(!ready_) return resolve();
    auto root=read<std::uintptr_t>(ctx_.globalSlot); if(!root||!looksPtr(*root)) return resolve();
    auto wm=read<std::uintptr_t>(*root+0x320); auto gm=read<std::uintptr_t>(*root+0x328); if(!wm||!gm||!looksPtr(*wm)||!looksPtr(*gm)) return resolve();
    ctx_.serviceRoot=*root;ctx_.weatherMgr=*wm;ctx_.generalMgr=*gm;
    if(auto v=read<std::uint32_t>(*wm+0xA4))ctx_.currentWeatherId=*v; if(auto v=read<std::uint8_t>(*wm+0xE0))ctx_.weatherGeneration=*v; if(auto v=read<int>(*gm+0x70))ctx_.generalActiveCount=*v;
    return true;
}

bool FFXVRuntime::applyParameter(int domain,int family,int parameter,float value,float transition,int& outHandle){
    outHandle=-1; if(!ready_&&!resolve())return false; if(!refresh())return false;
    if(domain<0||domain>3||family<0||parameter<0||!std::isfinite(value)||!std::isfinite(transition)||transition<0||transition>30){status_="invalid parameters";return false;}
    alignas(16) std::array<std::byte,0x240> fake{};
    alignas(16) std::array<std::byte,0x20> entry{};
    void* entryPtr=entry.data();
    int ptrOff=0,countOff=0; switch(domain){case 0:ptrOff=0x160;countOff=0x168;break;case 1:ptrOff=0x170;countOff=0x178;break;case 2:ptrOff=0x180;countOff=0x188;break;case 3:ptrOff=0x190;countOff=0x198;break;default:return false;}
    writePtr(fake.data(),ptrOff,&entryPtr); write32(fake.data(),countOff,1);
    write32(entry.data(),0x08,0); write32(entry.data(),0x0C,parameter); writeF32(entry.data(),0x10,value); write32(entry.data(),0x18,family);
    using BuilderFn=void*(__fastcall*)(void*); using ApplyFn=int(__fastcall*)(void*,void*,float);
    auto builder=reinterpret_cast<BuilderFn>(ctx_.moduleBase+BuildOffset); auto apply=reinterpret_cast<ApplyFn>(ctx_.moduleBase+ApplyOffset);
    void* command=builder(fake.data()); if(!command){status_="environment operation failed";return false;}
    int h=apply(reinterpret_cast<void*>(ctx_.generalMgr),command,transition); if(h<0){status_="environment apply failed";return false;}
    outHandle=h; status_="ready"; refresh(); return true;
}


bool FFXVRuntime::applyBatch(const std::vector<RuntimeParameterOverride>& items,float transition,int& outHandle){
    outHandle=-1;
    if(items.empty()||items.size()>4096||!std::isfinite(transition)||transition<0||transition>30)return false;
    if(!ready_&&!resolve())return false;if(!refresh())return false;

    struct Group { int domain{}; std::vector<const RuntimeParameterOverride*> items; std::size_t pointerOffset{}; };
    std::array<Group,4> groups{};for(int d=0;d<4;++d)groups[d].domain=d;
    for(const auto& item:items){
        if(item.domain<0||item.domain>3||item.family<0||item.parameter<0||item.operationMode<0||item.operationMode>2||!std::isfinite(item.value))return false;
        groups[item.domain].items.push_back(&item);
    }

    std::size_t cursor=0x240;
    for(auto& g:groups){if(g.items.empty())continue;cursor=(cursor+7u)&~std::size_t(7u);g.pointerOffset=cursor;cursor+=g.items.size()*sizeof(void*);}
    cursor=(cursor+15u)&~std::size_t(15u);
    struct EntryLoc { const RuntimeParameterOverride* item{}; std::size_t offset{}; };
    std::vector<EntryLoc> entries;entries.reserve(items.size());
    for(auto& g:groups)for(auto* item:g.items){entries.push_back({item,cursor});cursor+=0x20;}
    std::vector<std::byte> block(cursor+0x20);
    auto* base=block.data();

    auto offsets=[](int domain)->std::pair<int,int>{switch(domain){case 0:return{0x160,0x168};case 1:return{0x170,0x178};case 2:return{0x180,0x188};case 3:return{0x190,0x198};default:return{0,0};}};
    for(auto& g:groups){
        if(g.items.empty())continue;
        const auto [ptrOff,countOff]=offsets(g.domain);
        void* ptrArray=base+g.pointerOffset;writePtr(base,ptrOff,ptrArray);write32(base,countOff,static_cast<int>(g.items.size()));
        for(std::size_t i=0;i<g.items.size();++i){
            const auto* item=g.items[i];auto loc=std::find_if(entries.begin(),entries.end(),[&](const EntryLoc& e){return e.item==item;});if(loc==entries.end())return false;
            void* entryPtr=base+loc->offset;std::memcpy(base+g.pointerOffset+i*sizeof(void*),&entryPtr,sizeof(entryPtr));
            write32(base,static_cast<int>(loc->offset+0x08),item->operationMode);write32(base,static_cast<int>(loc->offset+0x0C),item->parameter);writeF32(base,static_cast<int>(loc->offset+0x10),item->value);write32(base,static_cast<int>(loc->offset+0x18),item->family);
        }
    }
    using BuilderFn=void*(__fastcall*)(void*);using ApplyFn=int(__fastcall*)(void*,void*,float);
    auto builder=reinterpret_cast<BuilderFn>(ctx_.moduleBase+BuildOffset);auto apply=reinterpret_cast<ApplyFn>(ctx_.moduleBase+ApplyOffset);
    void* command=builder(base);if(!command){status_="environment operation failed";return false;}
    const int h=apply(reinterpret_cast<void*>(ctx_.generalMgr),command,transition);if(h<0){status_="environment apply failed";return false;}
    outHandle=h;status_="ready";refresh();return true;
}

bool FFXVRuntime::cancelHandle(int handle,float transition){
    if(handle<0||!std::isfinite(transition)||transition<0||transition>30)return false; if(!ready_&&!resolve())return false; if(!refresh())return false;
    using CancelFn=void(__fastcall*)(void*,int,float); auto cancel=reinterpret_cast<CancelFn>(ctx_.moduleBase+CancelOffset);
    cancel(reinterpret_cast<void*>(ctx_.generalMgr),handle,transition); refresh(); return true;
}
}
