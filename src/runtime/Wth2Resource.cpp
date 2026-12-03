#include "Wth2Resource.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>

namespace ffxv {
namespace {
constexpr char kHeader[]="WEATHER000717";
constexpr std::size_t kHeaderLen=sizeof(kHeader)-1;
template<class T> bool take(const std::vector<std::byte>& d,std::size_t off,T& out){if(off+sizeof(T)>d.size())return false;std::memcpy(&out,d.data()+off,sizeof(T));return true;}
float norm(float h){h=std::fmod(h,24.f);return h<0?h+24.f:h;}
const std::byte* findBytes(const std::byte* p,std::size_t n){
    if(n<kHeaderLen)return nullptr;
    for(std::size_t i=0;i+kHeaderLen<=n;++i)if(std::memcmp(p+i,kHeader,kHeaderLen)==0)return p+i;
    return nullptr;
}
bool safeRead(std::uintptr_t address,void* out,std::size_t bytes){SIZE_T got=0;return bytes&&ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),out,bytes,&got)&&got==bytes;}
}

bool Wth2Resource::readableRegion(const MEMORY_BASIC_INFORMATION& m){return m.State==MEM_COMMIT && !(m.Protect&(PAGE_NOACCESS|PAGE_GUARD));}
std::vector<int> Wth2Resource::fieldCounts(int domain) const {
    // Native General category/parameter coordinates are not always identical to the
    // WEATHER000717 resource layout (Exposure is the important case). Parse the
    // resource by its own coordinates so adding AutoExposure never changes native dispatch.
    std::vector<int> v;
    int maxFamily=-1;
    for(const auto& p:data::kParameters) if(p.domainIndex==domain) maxFamily=std::max(maxFamily,p.resourceFamilyIndex);
    if(maxFamily<0)return v;
    v.assign(static_cast<std::size_t>(maxFamily+1),0);
    for(const auto& p:data::kParameters) if(p.domainIndex==domain&&p.resourceFamilyIndex>=0)
        v[static_cast<std::size_t>(p.resourceFamilyIndex)]=std::max(v[static_cast<std::size_t>(p.resourceFamilyIndex)],p.resourceParameterIndex+1);
    return v;
}

bool Wth2Resource::parseContainer(std::size_t& off,int domain,const std::vector<int>& counts){
    std::uint16_t count{}; if(!take(data_,off,count)||count==0||count>5000)return false;off+=2;
    auto& map=domains_[domain];
    for(unsigned e=0;e<count;++e){
        std::uint32_t id{};if(!take(data_,off,id)||off+68>data_.size())return false;
        const char* s=reinterpret_cast<const char*>(data_.data()+off+4); std::size_t n=0;while(n<64&&s[n])++n; std::string name(s,n);off+=68;
        Entry ent{id,name,{}};ent.families.reserve(counts.size());
        if(domain==0){std::string display=name;std::replace(display.begin(),display.end(),'#','_');weatherOrder_.push_back({id,std::move(display)});}
        for(int fc:counts){std::uint16_t k{};if(!take(data_,off,k))return false;off+=2;std::size_t bytes=static_cast<std::size_t>(k)*static_cast<std::size_t>(fc+1)*4;if(off+bytes>data_.size())return false;ent.families.push_back({off,k,fc,fc+1});off+=bytes;}
        map[id].push_back(std::move(ent));
    }
    return true;
}

bool Wth2Resource::parse(std::vector<std::byte> bytes){
    if(bytes.size()<16||std::memcmp(bytes.data(),kHeader,kHeaderLen)!=0)return false;data_=std::move(bytes);for(auto& d:domains_)d.clear();weatherOrder_.clear();std::size_t off=16;
    for(int d=0;d<4;++d) if(!parseContainer(off,d,fieldCounts(d))){status_="WEATHER000717 parse failed at domain "+std::to_string(d);data_.clear();return false;}
    loaded_=true;status_="WEATHER000717 mirror loaded";return true;
}

bool Wth2Resource::scanAndLoad(){
    loaded_=false;status_="scanning WEATHER000717 mirror";
    SYSTEM_INFO si{};GetSystemInfo(&si);auto p=reinterpret_cast<std::uintptr_t>(si.lpMinimumApplicationAddress);auto max=reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
    constexpr std::size_t minBytes=3*1024*1024,maxRegion=64*1024*1024,maxCopy=8*1024*1024,firstProbe=8192,chunk=1024*1024;
    std::vector<MEMORY_BASIC_INFORMATION> candidates;
    while(p<max){MEMORY_BASIC_INFORMATION mbi{};if(!VirtualQuery(reinterpret_cast<void*>(p),&mbi,sizeof(mbi)))break;auto base=reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);auto size=static_cast<std::size_t>(mbi.RegionSize);
        if(readableRegion(mbi)&&size>=minBytes&&size<=maxRegion)candidates.push_back(mbi);
        auto next=base+size;if(next<=p)break;p=next;
    }
    auto tryCandidate=[&](std::uintptr_t address,const MEMORY_BASIC_INFORMATION& mbi)->bool{
        auto regionBase=reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);auto regionEnd=regionBase+static_cast<std::size_t>(mbi.RegionSize);if(address<regionBase||address>=regionEnd)return false;
        auto remain=regionEnd-address;auto copy=std::min<std::size_t>(remain,maxCopy);if(copy<minBytes)return false;std::vector<std::byte> bytes(copy);if(!safeRead(address,bytes.data(),copy))return false;return parse(std::move(bytes));
    };
    // Fast path: the verified retail mirror is commonly allocation-aligned.
    for(const auto& mbi:candidates){auto base=reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);auto n=std::min<std::size_t>(static_cast<std::size_t>(mbi.RegionSize),firstProbe);std::vector<std::byte> buf(n);if(!safeRead(base,buf.data(),n))continue;auto hit=findBytes(buf.data(),n);if(hit&&tryCandidate(base+static_cast<std::size_t>(hit-buf.data()),mbi))return true;}
    // Conservative full pass over only likely-sized readable regions.
    for(const auto& mbi:candidates){auto base=reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);auto size=static_cast<std::size_t>(mbi.RegionSize);std::size_t off=0;
        while(off<size){auto n=std::min(chunk,size-off);std::vector<std::byte> buf(n);if(!safeRead(base+off,buf.data(),n))break;auto hit=findBytes(buf.data(),n);if(hit&&tryCandidate(base+off+static_cast<std::size_t>(hit-buf.data()),mbi))return true;if(n<=kHeaderLen)break;off+=n-(kHeaderLen-1);}
    }
    status_="WEATHER000717 mirror not found";return false;
}

bool Wth2Resource::value(std::uint32_t id,const data::ParameterDef& p,float hour,float& out)const{
    if(!loaded_||p.domainIndex<0||p.domainIndex>3)return false;auto it=domains_[p.domainIndex].find(id);if(it==domains_[p.domainIndex].end()||it->second.empty())return false;
    auto aliasPenalty=[](const Entry&e){return e.name.find("_#")!=std::string::npos?10:0;};
    auto best=std::min_element(it->second.begin(),it->second.end(),[&](const Entry&a,const Entry&b){int pa=aliasPenalty(a),pb=aliasPenalty(b);if(pa!=pb)return pa<pb;if(a.name.size()!=b.name.size())return a.name.size()<b.name.size();return a.name<b.name;});auto& e=*best;
    if(p.resourceFamilyIndex<0||static_cast<std::size_t>(p.resourceFamilyIndex)>=e.families.size())return false;auto s=e.families[p.resourceFamilyIndex];if(!s.keyframes||p.resourceParameterIndex<0||p.resourceParameterIndex>=s.fieldCount)return false;
    struct Pt{float t,v;};std::vector<Pt> pts;pts.reserve(s.keyframes);
    for(unsigned k=0;k<s.keyframes;++k){std::size_t ko=s.offset+static_cast<std::size_t>(k)*s.floatsPerKeyframe*4;float t{},v{};if(!take(data_,ko,t)||!take(data_,ko+(p.resourceParameterIndex+1)*4,v))continue;if(std::isfinite(t)&&std::isfinite(v))pts.push_back({norm(t),v});}
    if(pts.empty())return false;std::sort(pts.begin(),pts.end(),[](auto&a,auto&b){return a.t<b.t;});std::vector<Pt> u;for(auto q:pts){if(!u.empty()&&std::fabs(u.back().t-q.t)<=1e-5f)u.back()=q;else u.push_back(q);}if(u.size()==1){out=u[0].v;return true;}
    float h=norm(hour);auto lerp=[](float a,float b,float t){return a+(b-a)*t;};auto factor=[](float x,float a,float b){float s=b-a;if(std::fabs(s)<=1e-6f)return 0.f;return std::clamp((x-a)/s,0.f,1.f);};
    for(std::size_t i=0;i<u.size();++i){if(std::fabs(u[i].t-h)<=1e-5f){out=u[i].v;return true;}if(u[i].t<=h)continue;Pt next=u[i];Pt prev=i==0?Pt{u.back().t-24.f,u.back().v}:u[i-1];out=lerp(prev.v,next.v,factor(h,prev.t,next.t));return std::isfinite(out);}
    Pt last=u.back(),first{u.front().t+24.f,u.front().v};out=lerp(last.v,first.v,factor(h,last.t,first.t));return std::isfinite(out);
}

bool Wth2Resource::name(std::uint32_t id,std::string& out)const{
    out.clear();
    if(!loaded_)return false;
    const auto& map=domains_[0];
    auto aliasPenalty=[](const Entry&e){return e.name.find("_#")!=std::string::npos?10:0;};
    auto preferred=[&](const std::vector<Entry>& entries){
        if(entries.empty())return std::string{};
        auto best=std::min_element(entries.begin(),entries.end(),[&](const Entry&a,const Entry&b){int pa=aliasPenalty(a),pb=aliasPenalty(b);if(pa!=pb)return pa<pb;if(a.name.size()!=b.name.size())return a.name.size()<b.name.size();return a.name<b.name;});
        std::string n=best->name;std::replace(n.begin(),n.end(),'#','_');return n;
    };
    auto it=map.find(id);if(it==map.end()||it->second.empty())return false;
    const std::string base=preferred(it->second);if(base.empty())return false;
    std::vector<std::uint32_t> duplicates;
    for(const auto& [otherId,entries]:map)if(preferred(entries)==base)duplicates.push_back(otherId);
    std::sort(duplicates.begin(),duplicates.end());
    out=base;
    if(duplicates.size()>1){
        const auto pos=std::find(duplicates.begin(),duplicates.end(),id);
        if(pos!=duplicates.end()){char suffix[24]{};std::snprintf(suffix,sizeof(suffix)," preset%02zu",static_cast<std::size_t>(pos-duplicates.begin())+1);out+=suffix;}
    }
    return true;
}

bool Wth2Resource::weatherKeyAtResourceIndex(std::uint32_t index,WeatherKeyEntry& out) const{
    out={};if(!loaded_||index>=weatherOrder_.size())return false;out=weatherOrder_[index];return !out.name.empty();
}

bool Wth2Resource::weatherKeyByName(const std::string& name,WeatherKeyEntry& out) const{
    out={};if(!loaded_||name.empty())return false;
    auto eqAscii=[](const std::string&a,const std::string&b){if(a.size()!=b.size())return false;for(std::size_t i=0;i<a.size();++i){unsigned char ca=static_cast<unsigned char>(a[i]),cb=static_cast<unsigned char>(b[i]);if(ca>='A'&&ca<='Z')ca=static_cast<unsigned char>(ca-'A'+'a');if(cb>='A'&&cb<='Z')cb=static_cast<unsigned char>(cb-'A'+'a');if(ca!=cb)return false;}return true;};
    for(const auto& e:weatherOrder_)if(eqAscii(e.name,name)){out=e;return true;}
    // Fall back to the player-facing deduplicated names (presetNN suffixes included).
    const auto keys=weatherKeys();for(const auto& e:keys)if(eqAscii(e.name,name)){out=e;return true;}
    return false;
}

std::vector<Wth2Resource::WeatherKeyEntry> Wth2Resource::weatherKeys() const{
    std::vector<WeatherKeyEntry> out;
    if(!loaded_)return out;
    out.reserve(domains_[0].size());
    auto aliasPenalty=[](const Entry&e){return e.name.find("_#")!=std::string::npos?10:0;};
    for(const auto& [id,entries]:domains_[0]){
        if(entries.empty())continue;
        auto best=std::min_element(entries.begin(),entries.end(),[&](const Entry&a,const Entry&b){int pa=aliasPenalty(a),pb=aliasPenalty(b);if(pa!=pb)return pa<pb;if(a.name.size()!=b.name.size())return a.name.size()<b.name.size();return a.name<b.name;});
        std::string n=best->name;std::replace(n.begin(),n.end(),'#','_');
        if(!n.empty())out.push_back({id,std::move(n)});
    }
    auto foldAscii=[](std::string v){for(char& c:v){const unsigned char u=static_cast<unsigned char>(c);if(u>='A'&&u<='Z')c=static_cast<char>(u-'A'+'a');}return v;};
    // Player-facing WeatherKey browser is alphabetical A -> Z, case-insensitive.
    // The original resource order is intentionally not used for presentation.
    std::sort(out.begin(),out.end(),[&](const auto&a,const auto&b){
        const auto af=foldAscii(a.name),bf=foldAscii(b.name);
        if(af!=bf)return af<bf;
        if(a.name!=b.name)return a.name<b.name;
        return a.id<b.id;
    });
    for(std::size_t first=0;first<out.size();){
        std::size_t last=first+1;while(last<out.size()&&out[last].name==out[first].name)++last;
        if(last-first>1){
            const std::string base=out[first].name;
            for(std::size_t i=first;i<last;++i){char suffix[24]{};std::snprintf(suffix,sizeof(suffix)," preset%02zu",i-first+1);out[i].name=base+suffix;}
        }
        first=last;
    }
    return out;
}

}
