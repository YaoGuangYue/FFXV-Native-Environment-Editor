#include "HotkeyManager.h"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace ffxv {
namespace {
bool keyDown(int vk) { return vk && (GetAsyncKeyState(vk) & 0x8000) != 0; }
std::string upper(std::string s) { for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); return s; }
int tokenVk(const std::string& t) {
    if (t.size()==1 && ((t[0]>='A'&&t[0]<='Z')||(t[0]>='0'&&t[0]<='9'))) return t[0];
    if (t.rfind("F",0)==0) { try { int n=std::stoi(t.substr(1)); if(n>=1&&n<=24) return VK_F1+n-1; } catch(...){} }
    if (t=="PAGEUP"||t=="PGUP") return VK_PRIOR; if (t=="PAGEDOWN"||t=="PGDN") return VK_NEXT;
    if (t=="HOME") return VK_HOME; if (t=="END") return VK_END; if (t=="INSERT") return VK_INSERT; if (t=="DELETE"||t=="DEL") return VK_DELETE;
    if (t=="UP") return VK_UP; if (t=="DOWN") return VK_DOWN; if (t=="LEFT") return VK_LEFT; if (t=="RIGHT") return VK_RIGHT;
    if (t=="NUM+") return VK_ADD; if (t=="NUM-") return VK_SUBTRACT; if (t=="SPACE") return VK_SPACE; if (t=="TAB") return VK_TAB;
    if (t=="~"||t=="`") return VK_OEM_3; if (t=="[") return VK_OEM_4; if (t=="]") return VK_OEM_6; if (t==";") return VK_OEM_1; if (t=="'") return VK_OEM_7;
    return 0;
}
}

KeyChord HotkeyManager::parse(std::string text) {
    KeyChord c{}; c.text=text; std::stringstream ss(upper(text)); std::string tok;
    while(std::getline(ss,tok,'+')) {
        tok.erase(std::remove_if(tok.begin(),tok.end(),[](unsigned char ch){return std::isspace(ch)!=0;}),tok.end());
        if(tok=="CTRL"||tok=="CONTROL") c.ctrl=true; else if(tok=="ALT") c.alt=true; else if(tok=="SHIFT") c.shift=true; else c.vk=tokenVk(tok);
    }
    return c;
}
std::string HotkeyManager::keyName(int vk) {
    if(vk>=VK_F1&&vk<=VK_F24) return "F"+std::to_string(vk-VK_F1+1);
    if(vk>='A'&&vk<='Z') return std::string(1,char(vk));
    if(vk>='0'&&vk<='9') return std::string(1,char(vk));
    switch(vk){case VK_PRIOR:return"PageUp";case VK_NEXT:return"PageDown";case VK_HOME:return"Home";case VK_END:return"End";case VK_INSERT:return"Insert";case VK_DELETE:return"Delete";case VK_UP:return"Up";case VK_DOWN:return"Down";case VK_LEFT:return"Left";case VK_RIGHT:return"Right";case VK_ADD:return"Num+";case VK_SUBTRACT:return"Num-";case VK_SPACE:return"Space";case VK_TAB:return"Tab";case VK_OEM_3:return"~";case VK_OEM_4:return"[";case VK_OEM_6:return"]";case VK_OEM_1:return";";case VK_OEM_7:return"'";default:return"Key"+std::to_string(vk);} }
void HotkeyManager::beginCapture(const std::string& id){
    capturing_=id;clearCaptureConflict();
    // Flush old low-bit key transitions so text/number input used before clicking
    // “bind” cannot become the shortcut on the next frame.
    for(int vk=1;vk<256;++vk)(void)GetAsyncKeyState(vk);
}
bool HotkeyManager::add(std::string id, std::string label, std::string chord, std::function<void()> cb) {
    if(id.empty()||!cb) return false; KeyChord k=parse(chord); if(!k.vk){k={};k.text="Unbound";}
    for(auto& a:actions_) if(a.id==id){a.label=std::move(label);a.chord=k;a.callback=std::move(cb);a.wasDown=false;return true;}
    actions_.push_back({std::move(id),std::move(label),k,std::move(cb),false}); return true;
}
void HotkeyManager::tick(bool suppressGameActions) {
    for(auto& a:actions_){ bool ctrl=keyDown(VK_CONTROL),alt=keyDown(VK_MENU),shift=keyDown(VK_SHIFT); bool d=keyDown(a.chord.vk)&&(ctrl==a.chord.ctrl)&&(alt==a.chord.alt)&&(shift==a.chord.shift);
        if(d&&!a.wasDown&&capturing_.empty()&&(!suppressGameActions||a.id=="core.overlay")) a.callback(); a.wasDown=d; }
}
bool HotkeyManager::unbind(const std::string& id){
    for(auto& a:actions_)if(a.id==id){a.chord={};a.chord.text="Unbound";a.wasDown=false;if(capturing_==id)capturing_.clear();return true;}return false;
}
bool HotkeyManager::remove(const std::string& id){
    const auto old=actions_.size();
    actions_.erase(std::remove_if(actions_.begin(),actions_.end(),[&](const HotkeyAction& a){return a.id==id;}),actions_.end());
    if(capturing_==id)capturing_.clear();
    return actions_.size()!=old;
}
void HotkeyManager::removePrefix(const std::string& prefix){ actions_.erase(std::remove_if(actions_.begin(),actions_.end(),[&](const HotkeyAction& a){return a.id.rfind(prefix,0)==0;}),actions_.end()); }
std::optional<HotkeyCaptureResult> HotkeyManager::captureTick(){
    if(capturing_.empty()) return std::nullopt;
    for(int vk=1;vk<256;vk++){
        if(vk==VK_LBUTTON||vk==VK_RBUTTON||vk==VK_MBUTTON||vk==VK_XBUTTON1||vk==VK_XBUTTON2||vk==VK_CONTROL||vk==VK_SHIFT||vk==VK_MENU||vk==VK_LCONTROL||vk==VK_RCONTROL||vk==VK_LSHIFT||vk==VK_RSHIFT||vk==VK_LMENU||vk==VK_RMENU) continue;
        if((GetAsyncKeyState(vk)&1)==0) continue;
        KeyChord candidate{};candidate.vk=vk;candidate.ctrl=keyDown(VK_CONTROL);candidate.alt=keyDown(VK_MENU);candidate.shift=keyDown(VK_SHIFT);
        std::string chord;if(candidate.ctrl)chord+="Ctrl+";if(candidate.alt)chord+="Alt+";if(candidate.shift)chord+="Shift+";chord+=keyName(vk);candidate.text=chord;
        // Ctrl+F10 is a permanent recovery chord and may never be reassigned.
        std::string conflictId;
        if(candidate.vk==VK_F10&&candidate.ctrl&&!candidate.alt&&!candidate.shift) conflictId="core.emergency_reset";
        if(conflictId.empty())for(const auto& a:actions_){
            if(a.id==capturing_||!a.chord.vk)continue;
            if(a.chord.vk==candidate.vk&&a.chord.ctrl==candidate.ctrl&&a.chord.alt==candidate.alt&&a.chord.shift==candidate.shift){conflictId=a.id;break;}
        }
        if(!conflictId.empty()){
            lastConflictChord_=chord;lastConflictId_=conflictId;
            return HotkeyCaptureResult{false,capturing_,chord,conflictId};
        }
        std::string changed=capturing_;
        for(auto& a:actions_)if(a.id==capturing_){a.chord=candidate;a.wasDown=true;break;}
        capturing_.clear();clearCaptureConflict();
        return HotkeyCaptureResult{true,std::move(changed),std::move(chord),{}};
    }
    return std::nullopt;
}
}
