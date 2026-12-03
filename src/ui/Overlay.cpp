#include "Overlay.h"
#include "LocalizedNames.h"
#include "../core/App.h"
#include "../runtime/WeatherApi.h"
#include "../render/D3D11Hook.h"
#include "../../data/weather_catalog.generated.h"
#include <imgui.h>
#include <Windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace ffxv {
namespace {
constexpr const char* kProduct="FFXV Native Environment Editor";
constexpr const char* kVersion="v1.1.1";
constexpr const char* kAuthor="YaoGuangyue@X";
constexpr const wchar_t* kAuthorUrl=L"https://x.com/Yaoguangyue";
std::string upper(std::string s){for(char&c:s)c=static_cast<char>(std::toupper(static_cast<unsigned char>(c)));return s;}
bool containsInsensitive(const char* value,const char* query){if(!query||!*query)return true;return upper(value?value:"").find(upper(query))!=std::string::npos;}
const char* sectionKey(int s){switch(s){case 1:return "Cloud";case 2:return "Rain";case 3:return "Wind";case 4:return "Atmosphere";case 5:return "Sky";case 6:return "Lighting";case 7:return "PostProcess";case 8:return "CameraLight";default:return "";}}
std::string displayDecimal(float v){
    if(!std::isfinite(v))return "--";
    std::ostringstream ss;ss<<std::fixed<<std::setprecision(2)<<v;auto s=ss.str();
    while(s.size()>1&&s.back()=='0')s.pop_back();if(!s.empty()&&s.back()=='.')s.pop_back();if(s=="-0")s="0";return s;
}
std::string displayFixed2(float v){
    if(!std::isfinite(v))return "--";
    std::ostringstream ss;ss<<std::fixed<<std::setprecision(2)<<v;return ss.str();
}
std::string referenceRange(const data::ParameterDef& p){
    // sliderMin/sliderMax are the robust p01/p99 statistics generated from the
    // user-supplied WTH2B dataset. Display only; this helper never changes writes.
    return displayFixed2(p.sliderMin)+" ~ "+displayFixed2(p.sliderMax);
}
std::string weatherName(const App& app){
    std::uint32_t nativeId{};std::string nativeName;
    if(app.nativeWeatherSelection(nativeId,nativeName)&&!nativeName.empty())return nativeName;
    std::string n;if(app.weather.currentWeatherName(n))return n;
    return app.config.language==0?"识别中...":(app.config.language==2?"認識中...":"Detecting...");
}
std::string clockText(const App& app){int h{},m{},s{};char b[32]{};if(app.gameTime.readClock(h,m,s)){std::snprintf(b,sizeof(b),"%02d:%02d:%02d",h,m,s);return b;}return "--:--:--";}
int weatherKeyIndex(const std::vector<Wth2Resource::WeatherKeyEntry>& keys,std::uint32_t id,const std::string& name){
    if(!name.empty())for(int i=0;i<static_cast<int>(keys.size());++i)if(keys[i].name==name)return i;
    if(id)for(int i=0;i<static_cast<int>(keys.size());++i)if(keys[i].id==id)return i;
    return -1;
}
std::string pathUtf8(const std::filesystem::path& p){
    const auto& w=p.native();if(w.empty())return {};
    const int n=WideCharToMultiByte(CP_UTF8,0,w.c_str(),static_cast<int>(w.size()),nullptr,0,nullptr,nullptr);if(n<=0)return p.string();
    std::string out(static_cast<std::size_t>(n),'\0');WideCharToMultiByte(CP_UTF8,0,w.c_str(),static_cast<int>(w.size()),out.data(),n,nullptr,nullptr);return out;
}
void rangeFor(const data::ParameterDef& p,float& mn,float& mx){
    mn=p.sliderMin;mx=p.sliderMax;
    if(!std::isfinite(mn)||!std::isfinite(mx)||!(mx>mn)){mn=p.observedMin;mx=p.observedMax;}
    if(!std::isfinite(mn)||!std::isfinite(mx)||!(mx>mn)){mn=0.0f;mx=1.0f;}
}
ImVec4 color4(const std::array<float,4>& c,float alphaMul=1.0f){return ImVec4(c[0],c[1],c[2],std::clamp(c[3]*alphaMul,0.0f,1.0f));}
void openAuthorPage(){ShellExecuteW(nullptr,L"open",kAuthorUrl,nullptr,nullptr,SW_SHOWNORMAL);}
float textPreviewRatio(const App& app){
    if(!app.renderer)return 1.0f;
    const float loaded=app.renderer->loadedTextScale();
    if(!std::isfinite(loaded)||loaded<0.10f)return 1.0f;
    return std::clamp(app.config.textScale/loaded,0.50f,3.50f);
}

std::size_t parameterCountForSection(const char* section){
    std::size_t count=0;
    for(const auto& p:data::kParameters)if(std::strcmp(p.section,section)==0)++count;
    return count;
}
std::size_t chineseLocalizedParameterCount(){
    std::size_t count=0;
    for(const auto& p:data::kParameters)if(ui_names::hasChineseParameterName(p.name))++count;
    return count;
}

void fullCellText(const char* id,const std::string& text,ImU32 color){
    const ImVec2 pos=ImGui::GetCursorScreenPos();
    const float width=std::max(1.0f,ImGui::GetContentRegionAvail().x);
    const float height=std::max(ImGui::GetFrameHeight(),ImGui::GetTextLineHeightWithSpacing());
    ImGui::InvisibleButton(id,ImVec2(width,height));
    const float y=pos.y+std::max(0.0f,(height-ImGui::GetTextLineHeight())*0.5f);
    ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x,y),color,text.c_str());
}
void applyConfiguredStyle(App& app){
    // Text scale is baked into the font atlas. Never stretch an already-rasterized
    // atlas with FontGlobalScale: that causes blur after scaling.
    ImGui::GetIO().FontGlobalScale=1.0f;
    static bool captured=false;static ImGuiStyle base{};if(!captured){base=ImGui::GetStyle();captured=true;}
    ImGuiStyle s=base;s.ScaleAllSizes(app.config.uiScale);
    const auto bg=color4(app.config.backgroundColor);const auto accent=color4(app.config.accentColor);auto accentHover=accent;accentHover.w=0.90f;auto accentActive=accent;accentActive.w=1.0f;
    // Background RGB is independent from opacity. Child windows remain transparent so
    // the configured main background remains visually continuous across the layout.
    s.Colors[ImGuiCol_WindowBg]=ImVec4(bg.x,bg.y,bg.z,app.config.overlayOpacity);
    s.Colors[ImGuiCol_PopupBg]=ImVec4(bg.x,bg.y,bg.z,std::min(1.0f,app.config.overlayOpacity+0.04f));
    s.Colors[ImGuiCol_Header]=ImVec4(accent.x,accent.y,accent.z,0.48f);
    s.Colors[ImGuiCol_HeaderHovered]=ImVec4(accent.x,accent.y,accent.z,0.68f);
    s.Colors[ImGuiCol_HeaderActive]=ImVec4(accent.x,accent.y,accent.z,0.82f);
    s.Colors[ImGuiCol_Button]=ImVec4(accent.x,accent.y,accent.z,0.58f);
    s.Colors[ImGuiCol_ButtonHovered]=accentHover;s.Colors[ImGuiCol_ButtonActive]=accentActive;
    s.Colors[ImGuiCol_SliderGrab]=accent;s.Colors[ImGuiCol_SliderGrabActive]=accentActive;
    s.Colors[ImGuiCol_CheckMark]=accentActive;s.Colors[ImGuiCol_ResizeGrip]=ImVec4(accent.x,accent.y,accent.z,0.35f);
    s.Colors[ImGuiCol_ResizeGripHovered]=ImVec4(accent.x,accent.y,accent.z,0.75f);s.Colors[ImGuiCol_ResizeGripActive]=accentActive;
    ImGui::GetStyle()=s;
}
}

const char* Overlay::tr(const char* zh,const char* en,const char* ja) const {switch(app_.config.language){case 1:return en;case 2:return ja;default:return zh;}}

void Overlay::draw(){
    applyConfiguredStyle(app_);const float u=app_.config.uiScale;
    ImGui::SetNextWindowSize(ImVec2(1080*u,700*u),ImGuiCond_FirstUseEver);ImGui::SetNextWindowSizeConstraints(ImVec2(760*u,450*u),ImVec2(FLT_MAX,FLT_MAX));
    if(!ImGui::Begin("FFXV Native Environment Editor  v1.1.1##Main",&app_.overlayVisible,ImGuiWindowFlags_MenuBar)){ImGui::End();return;}
    // During text-scale dragging we preview with the already-loaded atlas. The
    // expensive CJK atlas rebuild happens once, only after the slider is released.
    // This avoids the repeated GPU/font destruction that could crash the game.
    ImGui::SetWindowFontScale(textPreviewRatio(app_));

    {
        const auto wp=ImGui::GetWindowPos(),ws=ImGui::GetWindowSize();const auto ts=ImGui::CalcTextSize(kAuthor);const float titleH=ImGui::GetFrameHeight();
        const float x=wp.x+ws.x-ts.x-titleH*2.35f;const float y=wp.y+std::max(1.0f,(titleH-ts.y)*0.5f);
        // Foreground draw list keeps the author handle visible above the title-bar fill.
        ImGui::GetForegroundDrawList()->AddText(ImVec2(x,y),ImGui::GetColorU32(ImGuiCol_Text),kAuthor);
    }

    if(ImGui::BeginMenuBar()){
        if(ImGui::BeginMenu(tr("视图","View","表示"))){
            float oldUi=app_.config.uiScale;ImGui::SetNextItemWidth(170*u);ImGui::SliderFloat(tr("UI 缩放##ui","UI scale##ui","UI スケール##ui"),&app_.config.uiScale,0.75f,2.00f,"%.2fx");if(oldUi!=app_.config.uiScale)app_.config.saveUi();
            ImGui::SetNextItemWidth(170*u);ImGui::SliderFloat(tr("文字缩放##text","Text scale##text","文字スケール##text"),&app_.config.textScale,0.75f,2.50f,"%.2fx");
            if(ImGui::IsItemDeactivatedAfterEdit()){
                if(app_.renderer){
                    app_.log("RELEASE_LOG text_scale_commit requested="+displayFixed2(app_.config.textScale)+" previous="+displayFixed2(app_.renderer->loadedTextScale()));
                    app_.renderer->requestTextScale(app_.config.textScale);
                }
                app_.config.saveUi();
            }
            bool hud=app_.config.xyzVisible;if(ImGui::MenuItem(tr("左上角信息","Info HUD","情報表示"),nullptr,&hud)){app_.config.xyzVisible=hud;app_.config.saveUi();}
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu(tr("语言","Language","言語"))){if(ImGui::MenuItem("简体中文",nullptr,app_.config.language==0)){app_.config.language=0;app_.config.saveUi();}if(ImGui::MenuItem("English",nullptr,app_.config.language==1)){app_.config.language=1;app_.config.saveUi();}if(ImGui::MenuItem("日本語",nullptr,app_.config.language==2)){app_.config.language=2;app_.config.saveUi();}ImGui::EndMenu();}
        if(ImGui::MenuItem(tr("快捷键","Hotkeys","ホットキー"),nullptr,section_==9))section_=9;
        if(ImGui::BeginMenu(tr("个性化","Personalization","カスタマイズ"))){
            bool dirty=false;ImGui::SetNextItemWidth(170*u);dirty|=ImGui::SliderFloat(tr("透明度","Opacity","透明度"),&app_.config.overlayOpacity,0.35f,1.0f,"%.2f");
            dirty|=ImGui::ColorEdit3(tr("背景颜色","Background color","背景色"),app_.config.backgroundColor.data(),ImGuiColorEditFlags_NoInputs);
            dirty|=ImGui::ColorEdit3(tr("主题色","Accent color","アクセント色"),app_.config.accentColor.data(),ImGuiColorEditFlags_NoInputs);
            dirty|=ImGui::ColorEdit3(tr("覆盖参数颜色","Override color","上書き色"),app_.config.overrideColor.data(),ImGuiColorEditFlags_NoInputs);
            if(ImGui::MenuItem(tr("恢复默认外观","Reset appearance","外観をリセット"))){app_.config.overlayOpacity=0.94f;app_.config.backgroundColor={0.06f,0.06f,0.06f,1.0f};app_.config.accentColor={0.20f,0.46f,0.78f,1.0f};app_.config.overrideColor={0.55f,0.90f,0.62f,1.0f};dirty=true;}
            if(dirty)app_.config.saveUi();ImGui::EndMenu();
        }
        if(ImGui::MenuItem(tr("关于","About","このツールについて")))aboutOpenRequested_=true;
        ImGui::EndMenuBar();
    }
    // Open outside the menu-bar/menu ID stack so BeginPopupModal resolves the same ID.
    if(aboutOpenRequested_){ImGui::OpenPopup("##about_modal");aboutOpenRequested_=false;}
    drawAbout();

    if(app_.hotkeys.capturing()){
        ImGui::PushStyleColor(ImGuiCol_Text,color4(app_.config.accentColor));
        ImGui::TextUnformatted(tr("正在绑定快捷键：请直接按下组合键","Binding shortcut: press the key combination now","ホットキー設定中：キーを入力してください"));
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if(ImGui::SmallButton(tr("取消##capture","Cancel##capture","キャンセル##capture")))app_.hotkeys.cancelCapture();
        ImGui::Separator();
    }

    const float navW=190.0f*u;ImGui::BeginChild("##nav",ImVec2(navW,0),false);
    struct Nav{int id;const char* zh;const char* en;const char* ja;const char* section;};
    const Nav navs[]={{0,"概览","Overview","概要",nullptr},{1,"云层","Cloud","雲","Cloud"},{2,"雨 / 湿润","Rain / Wetness","雨 / ウェット","Rain"},{3,"风","Wind","風","Wind"},{4,"大气 / 雾","Atmosphere / Fog","大気 / 霧","Atmosphere"},{5,"天空","Sky","空","Sky"},{6,"光照","Lighting","ライティング","Lighting"},{7,"后期效果","Post Process","ポスト処理","PostProcess"},{8,"相机灯光","Camera Light","カメラライト","CameraLight"}};
    for(auto&n:navs){
        std::string label=tr(n.zh,n.en,n.ja);
        if(n.section)label+="  "+std::to_string(parameterCountForSection(n.section));
        label+="##nav"+std::to_string(n.id);
        if(ImGui::Selectable(label.c_str(),section_==n.id))section_=n.id;
    }
    ImGui::EndChild();ImGui::SameLine();ImGui::BeginChild("##content",ImVec2(0,0),false);
    if(section_==0)drawHome();else if(section_>=1&&section_<=8)drawWeather();else if(section_==9)drawHotkeys();else {section_=0;drawHome();}
    ImGui::EndChild();

    // Compact release watermark in the lower-left corner of the main editor.
    {
        const ImVec2 wp=ImGui::GetWindowPos(),ws=ImGui::GetWindowSize();
        const float pad=10.0f*u;
        const float lineH=ImGui::GetTextLineHeight();
        const ImU32 col=ImGui::GetColorU32(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const float y=wp.y+ws.y-pad-lineH*2.0f-3.0f*u;
        auto* dl=ImGui::GetWindowDrawList();
        dl->AddText(ImVec2(wp.x+pad,y),col,"FFXVNEE V1.1.1");
        dl->AddText(ImVec2(wp.x+pad,y+lineH+3.0f*u),col,tr("作者：YaoGuangyue@X","Author: YaoGuangyue@X","作者：YaoGuangyue@X"));
    }

    ImGui::End();
}

void Overlay::drawHud(){
    applyConfiguredStyle(app_);if(!app_.config.xyzVisible)return;
    ImGui::SetNextWindowPos(ImVec2(16,16),ImGuiCond_Always);ImGui::SetNextWindowBgAlpha(0.0f);ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.0f);ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
    constexpr auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoBackground;
    if(ImGui::Begin("##FFXV_INFO_TEXT",nullptr,flags)){
        ImGui::SetWindowFontScale(textPreviewRatio(app_));
        const auto wn=weatherName(app_);const auto tm=clockText(app_);
        ImGui::Text("%s  %s",tr("当前天气","WEATHER","天候"),wn.c_str());
        ImGui::Text("%s  %s",tr("时间","TIME","時刻"),tm.c_str());
        ImGui::TextDisabled("%s",kAuthor);
    }
    ImGui::End();ImGui::PopStyleVar(2);
}

void Overlay::refreshPresets(){presetFiles_.clear();if(app_.presets)presetFiles_=app_.presets->list();if(selectedPreset_>=static_cast<int>(presetFiles_.size()))selectedPreset_=std::max(0,static_cast<int>(presetFiles_.size())-1);presetsScanned_=true;}
void Overlay::exportPreset(){if(!app_.presets)return;std::filesystem::path saved;std::string msg;if(app_.presets->exportActive(app_.weather,saved,msg)){refreshPresets();app_.notify(msg);}else app_.notify(msg);}
void Overlay::importSelectedPreset(){if(!app_.presets)return;if(!presetsScanned_)refreshPresets();if(selectedPreset_<0||selectedPreset_>=static_cast<int>(presetFiles_.size())){app_.notify("No preset selected");return;}std::vector<std::pair<std::string,float>> values;std::string msg;if(!app_.presets->load(presetFiles_[selectedPreset_],values,msg)){app_.notify(msg);return;}if(app_.weather.replaceOverrides(values,0.0f))app_.notify("Preset applied: current WeatherKey + selected overrides");else app_.notify("Preset apply failed");}
void Overlay::openPresetFolder(){if(!app_.presets)return;app_.presets->ensure();ShellExecuteW(nullptr,L"open",app_.presets->directory().c_str(),nullptr,nullptr,SW_SHOWNORMAL);}

void Overlay::refreshWeatherKeys(){
    weatherKeys_=app_.weather.weatherKeys();weatherKeysScanned_=true;selectedWeatherKey_=-1;
    std::uint32_t current=app_.weather.currentWeatherId();std::string currentName;
    {std::uint32_t nativeId{};std::string nativeName;if(app_.nativeWeatherSelection(nativeId,nativeName)){current=nativeId;currentName=std::move(nativeName);}}
    selectedWeatherKey_=weatherKeyIndex(weatherKeys_,current,currentName);
}

void Overlay::drawWeatherKeyPicker(){
    const float u=app_.config.uiScale;if(!weatherKeysScanned_&&app_.weather.resourceLoaded())refreshWeatherKeys();
    if(!app_.weather.resourceLoaded()){ImGui::TextDisabled("%s",tr("天气列表加载中...","Loading weather list...","天候リスト読込中..."));return;}
    if(weatherKeys_.empty()){ImGui::TextDisabled("%s",tr("没有可用天气","No weather entries available","利用可能な天候がありません"));return;}
    if(selectedWeatherKey_<0||selectedWeatherKey_>=static_cast<int>(weatherKeys_.size()))selectedWeatherKey_=0;

    const char* preview=weatherKeys_[selectedWeatherKey_].name.c_str();
    const float available=ImGui::GetContentRegionAvail().x;
    const float buttonW=60.0f*u,restoreW=60.0f*u,gap=ImGui::GetStyle().ItemSpacing.x;
    const float keyWidth=std::clamp(available-buttonW-restoreW-gap*2.0f,460.0f*u,650.0f*u);
    const std::string buttonText=std::string(preview)+"##weather_key_button";
    if(ImGui::Button(buttonText.c_str(),ImVec2(keyWidth,0)))ImGui::OpenPopup("##weather_key_popup");
    const ImVec2 keyMin=ImGui::GetItemRectMin(),keyMax=ImGui::GetItemRectMax();

    // A custom fixed-size popup avoids BeginCombo's auto-fit/scrollbar size changes.
    // Requested production minimum: 460 px wide x 550 px high (before UI scaling).
    const float popupW=std::max(460.0f*u,keyWidth);
    const float desiredH=550.0f*u;
    const auto* vp=ImGui::GetMainViewport();
    const float roomBelow=vp?std::max(260.0f*u,vp->WorkPos.y+vp->WorkSize.y-keyMax.y-12.0f*u):desiredH;
    const float popupH=std::min(desiredH,roomBelow);
    ImGui::SetNextWindowPos(ImVec2(keyMin.x,keyMax.y),ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(popupW,popupH),ImGuiCond_Always);
    if(ImGui::BeginPopup("##weather_key_popup",ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove)){
        ImGui::SetNextItemWidth(-1);ImGui::InputTextWithHint("##weather_key_search",tr("搜索天气...","Search weather...","天候を検索..."),weatherKeySearch_,sizeof(weatherKeySearch_));
        ImGui::Separator();
        ImGui::BeginChild("##weather_key_list",ImVec2(0,0),false,ImGuiWindowFlags_AlwaysVerticalScrollbar);
        for(int i=0;i<static_cast<int>(weatherKeys_.size());++i){
            const auto& e=weatherKeys_[i];if(!containsInsensitive(e.name.c_str(),weatherKeySearch_))continue;
            const bool selected=i==selectedWeatherKey_;
            if(ImGui::Selectable((e.name+"##wk"+std::to_string(i)).c_str(),selected)){selectedWeatherKey_=i;ImGui::CloseCurrentPopup();}
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }

    ImGui::SameLine();
    const bool blocked=app_.gameTime.nativeClimatePending()||!app_.gameTime.nativeClimateQueueReady();
    if(blocked)ImGui::BeginDisabled();
    if(ImGui::Button(tr("切换","Switch","切替"),ImVec2(buttonW,0))){
        const auto& e=weatherKeys_[selectedWeatherKey_];
        if(!app_.submitNativeWeatherKey(e.id,e.name))app_.notify("Native weather switch failed: "+e.name);
    }
    if(blocked)ImGui::EndDisabled();
    ImGui::SameLine();
    const bool restoreBlocked=blocked||!app_.canRestoreNativeWeather();
    if(restoreBlocked)ImGui::BeginDisabled();
    if(ImGui::Button(tr("恢复","Restore","復元"),ImVec2(restoreW,0))){if(!app_.restoreNativeWeather())app_.notify("Native weather restore failed");}
    if(restoreBlocked)ImGui::EndDisabled();
}

void Overlay::drawHome(){
    const float u=app_.config.uiScale;
    if(ImGui::BeginTable("##overview_top",2,ImGuiTableFlags_SizingStretchProp|ImGuiTableFlags_BordersInnerV)){
        ImGui::TableSetupColumn(tr("天气","Weather","天候"),ImGuiTableColumnFlags_WidthStretch,1.0f);
        ImGui::TableSetupColumn(tr("时间","Time","時刻"),ImGuiTableColumnFlags_WidthFixed,255.0f*u);ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        ImGui::SeparatorText(tr("天气","Weather","天候"));
        const auto wn=weatherName(app_);ImGui::Text("%s: %s",tr("当前天气","Current weather","現在の天候"),wn.c_str());
        drawWeatherKeyPicker();

        ImGui::TableSetColumnIndex(1);
        ImGui::SeparatorText(tr("时间","Time","時刻"));
        const auto tm=clockText(app_);const bool locked=app_.gameTime.frozen();const std::string timeText=tm+(locked?tr("  [已锁定]","  [LOCKED]","  [ロック]"):"");
        const ImVec2 timePos=ImGui::GetCursorScreenPos();const ImVec2 timeSize(std::max(1.0f,ImGui::GetContentRegionAvail().x),ImGui::GetFrameHeight()*1.25f);ImGui::InvisibleButton("##time_lock_hit",timeSize);
        const bool timeHover=ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);if(locked||timeHover){const auto col=locked?ImGui::GetColorU32(color4(app_.config.accentColor,0.42f)):ImGui::GetColorU32(ImGuiCol_HeaderHovered);ImGui::GetWindowDrawList()->AddRectFilled(timePos,ImVec2(timePos.x+timeSize.x,timePos.y+timeSize.y),col,2.0f*u);}ImGui::GetWindowDrawList()->AddText(ImVec2(timePos.x+7.0f*u,timePos.y+(timeSize.y-ImGui::GetTextLineHeight())*0.5f),ImGui::GetColorU32(ImGuiCol_Text),timeText.c_str());
        if(timeHover&&ImGui::IsMouseClicked(ImGuiMouseButton_Left)){if(!app_.toggleGameTimePause())app_.notify("Time lock failed");}
        if(ImGui::Button(tr("+1 小时##time+","+1 hour##time+","+1 時間##time+"),ImVec2(105*u,0))){if(!app_.stepGameTime(+1))app_.notify("Time +1h: clock not ready");}ImGui::SameLine();
        if(ImGui::Button(tr("-1 小时##time-","-1 hour##time-","-1 時間##time-"),ImVec2(105*u,0))){if(!app_.stepGameTime(-1))app_.notify("Time -1h: clock not ready");}
        ImGui::EndTable();
    }

    ImGui::Spacing();ImGui::SeparatorText(tr("环境预设","Environment presets","環境プリセット"));
    if(!presetsScanned_)refreshPresets();
    if(presetFiles_.empty())ImGui::TextDisabled("%s",tr("暂无预设","No presets","プリセットなし"));
    else{
        std::vector<const char*> names;std::vector<std::string> labels;labels.reserve(presetFiles_.size());
        for(auto&p:presetFiles_)labels.push_back(p.filename().string());for(auto&s:labels)names.push_back(s.c_str());
        ImGui::SetNextItemWidth(360*u);ImGui::Combo("##presets",&selectedPreset_,names.data(),static_cast<int>(names.size()));
    }
    if(ImGui::Button(tr("导入","Import","読込"),ImVec2(90*u,0)))importSelectedPreset();ImGui::SameLine();
    if(ImGui::Button(tr("保存","Save","保存"),ImVec2(90*u,0)))exportPreset();ImGui::SameLine();
    if(ImGui::Button(tr("刷新","Refresh","更新"),ImVec2(90*u,0)))refreshPresets();ImGui::SameLine();
    if(app_.presets&&ImGui::SmallButton(tr("打开文件夹","Open folder","フォルダー")))openPresetFolder();

    ImGui::Spacing();ImGui::SeparatorText(tr("参数","Parameters","パラメータ"));
    const auto localized=chineseLocalizedParameterCount();
    ImGui::Text("%s: %zu / %zu",tr("已解析并可调","Parsed and adjustable","解析・調整可能"),data::kParameters.size(),data::kParameters.size());
    if(app_.config.language==0)ImGui::Text("中文命名: %zu / %zu",localized,data::kParameters.size());
    ImGui::Text("%s: %zu",tr("当前覆盖","Active overrides","有効な上書き"),app_.weather.activeCount());

    ImGui::Spacing();ImGui::SeparatorText(tr("使用声明","Usage notice","利用上の注意"));
    ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s",tr(
        "本模组为《最终幻想15》天气与大气控制工具（含361个参数），完全免费，仅供 MOD 创作者及个人玩家非商业使用。禁止盗卖、商业转售、牟利及未经作者同意的二次分发。\n整合进其他 MOD 前请联系作者授权。",
        "This Final Fantasy XV weather and atmosphere control tool contains 361 adjustable parameters and is completely free for non-commercial MOD creation and personal use. Resale, commercial redistribution, profiteering, and unauthorized redistribution are prohibited.\nContact the author before integrating it into another MOD.",
        "本ツールは FINAL FANTASY XV の天候・大気制御ツール（361 パラメータ）です。完全無料で、非商用 MOD 制作および個人利用に限ります。無断販売、商用転売、営利利用、作者の許可のない再配布を禁止します。\n他の MOD へ統合する場合は事前に作者へ連絡してください。"));
    ImGui::PopStyleColor();
    ImGui::TextUnformatted(tr("作者：YaoGuangyue@X","Author: YaoGuangyue@X","作者：YaoGuangyue@X"));ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text,color4(app_.config.accentColor));
    ImGui::TextUnformatted(tr("[与我联系]","[Contact me]","[連絡する]"));
    ImGui::PopStyleColor();
    if(ImGui::IsItemHovered()){ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);if(ImGui::IsMouseClicked(ImGuiMouseButton_Left))openAuthorPage();}
}

void Overlay::drawWeather(){
    const float u=app_.config.uiScale;const char* key=sectionKey(section_);const auto wn=weatherName(app_);
    const auto count=parameterCountForSection(key);
    ImGui::Text("%s / %s  ·  %zu",tr("环境参数","Environment","環境パラメータ"),key,count);
    ImGui::SameLine();ImGui::SetNextItemWidth(250*u);ImGui::InputTextWithHint("##search",tr("搜索参数...","Search parameters...","パラメータ検索..."),search_,sizeof(search_));
    ImGui::SameLine();ImGui::TextDisabled("%s",wn.c_str());
    if(!app_.weather.resourceLoaded())ImGui::TextDisabled("%s",tr("正在读取当前天气参数...","Reading current weather parameters...","現在の天候パラメータを読込中..."));

    std::string lastFamily;const ImGuiTableFlags tf=ImGuiTableFlags_SizingStretchProp|ImGuiTableFlags_ScrollY|ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable|ImGuiTableFlags_Reorderable;
    if(!ImGui::BeginTable("##parameters",7,tf,ImVec2(0,-1)))return;
    ImGui::TableSetupScrollFreeze(0,1);
    ImGui::TableSetupColumn(tr("参数名","Parameter","パラメータ"),ImGuiTableColumnFlags_WidthStretch,2.15f);
    ImGui::TableSetupColumn(tr("当前值","Current","現在値"),ImGuiTableColumnFlags_WidthFixed,88*u);
    ImGui::TableSetupColumn(tr("覆盖值","Override","上書き値"),ImGuiTableColumnFlags_WidthFixed,150*u);
    ImGui::TableSetupColumn(tr("滑块","Adjust","スライダー"),ImGuiTableColumnFlags_WidthStretch,1.65f);
    ImGui::TableSetupColumn(tr("参考范围","Reference","参考範囲"),ImGuiTableColumnFlags_WidthFixed,128*u);
    ImGui::TableSetupColumn(tr("输入","Input","入力"),ImGuiTableColumnFlags_WidthFixed,112*u);
    ImGui::TableSetupColumn(tr("应用","Apply","適用"),ImGuiTableColumnFlags_WidthFixed,68*u);ImGui::TableHeadersRow();

    for(const auto&p:data::kParameters){
        const auto shownName=ui_names::parameter(p.name,app_.config.language);
        if(std::strcmp(p.section,key)!=0||(!containsInsensitive(p.name,search_)&&!containsInsensitive(shownName.c_str(),search_)))continue;
        if(lastFamily!=p.family){
            lastFamily=p.family;ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);auto fam=ui_names::family(p.family,app_.config.language);ImGui::TextDisabled("%s",fam.c_str());
            for(int c=1;c<7;c++){ImGui::TableSetColumnIndex(c);ImGui::TextUnformatted("");}
        }
        float mn{},mx{};rangeFor(p,mn,mx);float base{};bool haveBase=app_.weather.baseline(p,base);float active{};bool haveActive=app_.weather.overrideValue(p.key,active);
        auto[it,inserted]=edits_.try_emplace(p.key,haveActive?active:(haveBase?base:mn));if(!editTouched_.contains(p.key)){if(haveActive)it->second=active;else if(haveBase)it->second=base;}float& edit=it->second;
        ImGui::TableNextRow();if(haveActive)ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0,ImGui::GetColorU32(color4(app_.config.overrideColor,0.16f)));
        ImGui::PushID(p.key);
        auto contextHit=[&](){if(ImGui::IsItemHovered()&&ImGui::IsMouseClicked(ImGuiMouseButton_Right))ImGui::OpenPopup("##parameter_menu");};
        ImGui::TableSetColumnIndex(0);
        {const ImU32 col=ImGui::GetColorU32(haveActive?color4(app_.config.overrideColor):ImGui::GetStyleColorVec4(ImGuiCol_Text));fullCellText("##name_hit",shownName,col);contextHit();if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",p.key);}
        ImGui::TableSetColumnIndex(1);{const std::string text=haveBase?displayDecimal(base):"--";const ImU32 col=ImGui::GetColorU32(haveBase?ImGui::GetStyleColorVec4(ImGuiCol_Text):ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));fullCellText("##current_hit",text,col);contextHit();}
        ImGui::TableSetColumnIndex(2);{const std::string text=haveActive?displayDecimal(active):"--";const ImU32 col=ImGui::GetColorU32(haveActive?color4(app_.config.overrideColor):ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));fullCellText("##override_hit",text,col);contextHit();}
        if(ImGui::BeginPopup("##parameter_menu")){
            if(ImGui::MenuItem(tr("取消覆盖","Reset override","上書き解除"),nullptr,false,haveActive)){
                const bool ok=app_.weather.reset(p.key,0.0f);app_.log(std::string("RELEASE_LOG parameter_reset name=")+p.key+" result="+(ok?"ok":"failed"));if(ok)editTouched_.erase(p.key);
            }
            ImGui::EndPopup();
        }
        ImGui::TableSetColumnIndex(3);ImGui::SetNextItemWidth(-1);if(ImGui::SliderFloat("##slider",&edit,mn,mx,"",ImGuiSliderFlags_AlwaysClamp))editTouched_.insert(p.key);
        ImGui::TableSetColumnIndex(4);{const std::string text=referenceRange(p);const ImU32 col=ImGui::GetColorU32(ImGuiCol_TextDisabled);fullCellText("##range_hit",text,col);}
        ImGui::TableSetColumnIndex(5);ImGui::SetNextItemWidth(-1);if(ImGui::InputFloat("##input",&edit,0,0,"%.2f"))editTouched_.insert(p.key);
        ImGui::TableSetColumnIndex(6);if(ImGui::Button(tr("应用","Apply","適用"),ImVec2(-1,0))){
            const bool ok=app_.weather.set(p.key,edit,0.0f);app_.log(std::string("RELEASE_LOG parameter_apply name=")+p.key+" value="+displayFixed2(edit)+" result="+(ok?"ok":"failed"));
            if(ok)editTouched_.erase(p.key);else app_.notify(std::string("Apply failed: ")+p.key);
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

std::string Overlay::hotkeyLabel(const std::string& id,const std::string& fallback) const{
    if(id=="core.overlay")return tr("显示 / 隐藏编辑器（~）","Toggle editor (~)","エディター表示切替（~）");
    if(id=="core.info")return tr("显示 / 隐藏 F9 信息","Toggle F9 info","F9 情報表示切替");
    if(id=="weather.cloud_altitude.increase")return tr("云层高度 +1000","Cloud altitude +1000","雲高度 +1000");
    if(id=="weather.cloud_altitude.decrease")return tr("云层高度 -1000","Cloud altitude -1000","雲高度 -1000");
    if(id=="time.hour.increase")return tr("时间 +1 小时","Time +1 hour","時刻 +1 時間");
    if(id=="time.hour.decrease")return tr("时间 -1 小时","Time -1 hour","時刻 -1 時間");
    if(id=="time.pause")return tr("暂停 / 继续时间","Pause / resume time","時間の一時停止 / 再開");
    if(const auto* spec=app_.parameterHotkey(id)){
        const auto name=ui_names::parameter(spec->parameter.c_str(),app_.config.language);
        return name+" · "+(spec->delta<0.0f?tr("减少","Decrease","減少"):tr("增加","Increase","増加"));
    }
    return fallback;
}

void Overlay::drawAbout(){
    const float u=app_.config.uiScale;
    ImGui::SetNextWindowSize(ImVec2(820.0f*u,640.0f*u),ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(620.0f*u,420.0f*u),ImVec2(1100.0f*u,900.0f*u));
    if(!ImGui::BeginPopupModal("##about_modal",nullptr,ImGuiWindowFlags_None))return;
    ImGui::Text("%s  %s",kProduct,kVersion);
    ImGui::Separator();
    const float footer=ImGui::GetFrameHeight()+ImGui::GetStyle().ItemSpacing.y*3.0f;
    ImGui::BeginChild("##about_scroll",ImVec2(0,-footer),true,ImGuiWindowFlags_AlwaysVerticalScrollbar);
    if(app_.config.language==0){
        ImGui::TextWrapped("本模组为《最终幻想15》（Final Fantasy XV）个人制作工具，用于控制游戏内天气与大气效果，包含 361 个可调参数。");
        ImGui::Spacing();
        ImGui::TextWrapped("本模组完全免费，仅面向 MOD 创作者及个人玩家，供非商业创作与个人学习、娱乐使用。");
        ImGui::TextWrapped("禁止任何形式的盗卖、商业转售、以本模组牟利，或未经授权用于商业用途。");
        ImGui::TextWrapped("未经作者本人明确同意，禁止任何二次分发（包括但不限于上传至其他网站、论坛、网盘、整合包等）。");
        ImGui::TextWrapped("如需将本模组（或其参数、效果）整合进其他 MOD 或项目，请事先联系作者取得授权。");
        ImGui::Spacing();
        ImGui::TextUnformatted("作者：YaoGuangyue@X");ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text,color4(app_.config.accentColor));ImGui::TextUnformatted("[与我联系]");ImGui::PopStyleColor();
        if(ImGui::IsItemHovered()){ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);if(ImGui::IsMouseClicked(ImGuiMouseButton_Left))openAuthorPage();}
        ImGui::Spacing();ImGui::SeparatorText("免责条款");
        ImGui::TextWrapped("1. 本模组由作者个人独立制作，按“现状”提供，不提供任何明示或暗示的保证（包括但不限于兼容性、稳定性、无错误、持续可用或对游戏版本的完全适配等）。");
        ImGui::Spacing();
        ImGui::TextWrapped("2. 使用者因使用、修改、安装或分发本模组而产生的任何直接、间接、偶然、特殊或后果性损害（包括但不限于游戏崩溃、存档损坏、画面异常、性能下降、账号问题等），作者概不负责。");
        ImGui::Spacing();
        ImGui::TextWrapped("3. 使用者应自行承担使用本模组的全部风险，并确保遵守 Square Enix 相关服务条款、平台规定及当地法律法规。使用第三方模组可能存在风险，请自行备份存档。");
        ImGui::Spacing();
        ImGui::TextWrapped("4. 作者保留对本模组的最终解释权与修改权。未经授权的二次分发、商业使用、转售或牟利行为，作者有权追究相应责任。");
        ImGui::Spacing();
        ImGui::TextWrapped("使用本模组即视为您已阅读、理解并同意上述全部条款。");
    }else{
        ImGui::TextWrapped("FFXV Native Environment Editor is a free, independently made Final Fantasy XV weather and atmosphere control tool with 361 adjustable parameters. It is provided for non-commercial MOD creation, personal learning, and personal entertainment only.");
        ImGui::Spacing();
        ImGui::TextWrapped("Resale, commercial redistribution, profiteering, unauthorized commercial use, and redistribution without the author's explicit permission are prohibited. Contact the author before integrating this tool, its parameters, or its effects into another MOD or project.");
        ImGui::Spacing();
        ImGui::TextUnformatted("Author: YaoGuangyue@X");ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text,color4(app_.config.accentColor));ImGui::TextUnformatted("[Contact]");ImGui::PopStyleColor();
        if(ImGui::IsItemHovered()){ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);if(ImGui::IsMouseClicked(ImGuiMouseButton_Left))openAuthorPage();}
        ImGui::Spacing();ImGui::SeparatorText("Disclaimer");
        ImGui::TextWrapped("The tool is provided as-is without express or implied warranties. You use, modify, install, or distribute it at your own risk. The author is not liable for direct, indirect, incidental, special, or consequential damage, including crashes, save corruption, visual issues, performance loss, or account-related problems.");
        ImGui::Spacing();
        ImGui::TextWrapped("Users are responsible for complying with Square Enix terms, platform rules, and applicable law, and should back up save data before using third-party MODs. The author reserves the right to modify the tool and address unauthorized redistribution or commercial exploitation.");
        ImGui::Spacing();ImGui::TextWrapped("By using this tool, you acknowledge that you have read, understood, and accepted these terms.");
    }
    ImGui::EndChild();
    ImGui::Separator();
    if(ImGui::Button(tr("关闭","Close","閉じる"),ImVec2(110.0f*u,0)))ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void Overlay::drawHotkeys(){
    const float u=app_.config.uiScale;
    ImGui::TextUnformatted(tr("快捷键","Hotkeys","ホットキー"));
    ImGui::SameLine();ImGui::TextDisabled("%s",tr("Ctrl+F10：重置全部参数和快捷键","Ctrl+F10: reset parameters and hotkeys","Ctrl+F10：パラメータとキーをリセット"));
    ImGui::Separator();

    if(!app_.hotkeys.lastConflictChord().empty()){
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(1.0f,0.52f,0.42f,1.0f));
        ImGui::Text("%s: %s  (%s: %s)",tr("快捷键冲突，请换一个组合键","Shortcut conflict; choose another chord","キー競合：別の組み合わせを選択"),app_.hotkeys.lastConflictChord().c_str(),tr("已被占用","Used by","使用中"),app_.hotkeys.lastConflictId().c_str());
        ImGui::PopStyleColor();
    }

    ImGui::SeparatorText(tr("添加参数快捷键","Add parameter shortcut","パラメータキーを追加"));
    if(hotkeyParameterIndex_<0||hotkeyParameterIndex_>=static_cast<int>(data::kParameters.size()))hotkeyParameterIndex_=0;
    const auto& selected=data::kParameters[static_cast<std::size_t>(hotkeyParameterIndex_)];
    const auto selectedName=ui_names::parameter(selected.name,app_.config.language);
    ImGui::SetNextItemWidth(330.0f*u);
    if(ImGui::BeginCombo("##hotkey_parameter",selectedName.c_str())){
        ImGui::SetNextItemWidth(-1);ImGui::InputTextWithHint("##hotkey_parameter_search",tr("搜索参数...","Search parameters...","パラメータ検索..."),hotkeyParameterSearch_,sizeof(hotkeyParameterSearch_));
        ImGui::Separator();
        for(int i=0;i<static_cast<int>(data::kParameters.size());++i){
            const auto& p=data::kParameters[static_cast<std::size_t>(i)];const auto friendly=ui_names::parameter(p.name,app_.config.language);
            if(!containsInsensitive(p.name,hotkeyParameterSearch_)&&!containsInsensitive(friendly.c_str(),hotkeyParameterSearch_))continue;
            if(ImGui::Selectable((friendly+"##hp"+std::to_string(i)).c_str(),i==hotkeyParameterIndex_)){
                hotkeyParameterIndex_=i;hotkeyParameterAmount_=(std::isfinite(p.step)&&p.step>0.0f)?std::max(0.01f,p.step):1.0f;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();ImGui::RadioButton(tr("增加","Increase","増加"),&hotkeyParameterDirection_,1);ImGui::SameLine();ImGui::RadioButton(tr("减少","Decrease","減少"),&hotkeyParameterDirection_,-1);
    ImGui::SameLine();ImGui::SetNextItemWidth(110.0f*u);ImGui::InputFloat("##hotkey_amount",&hotkeyParameterAmount_,0,0,"%.2f");hotkeyParameterAmount_=std::abs(hotkeyParameterAmount_);
    ImGui::SameLine();
    const bool canAdd=std::isfinite(hotkeyParameterAmount_)&&hotkeyParameterAmount_>0.0f;
    if(!canAdd)ImGui::BeginDisabled();
    if(ImGui::Button(tr("添加并绑定","Add & bind","追加して設定"),ImVec2(110.0f*u,0))){
        const auto& p=data::kParameters[static_cast<std::size_t>(hotkeyParameterIndex_)];const float delta=hotkeyParameterDirection_<0?-hotkeyParameterAmount_:hotkeyParameterAmount_;
        if(!app_.upsertParameterHotkey(p.key,delta))app_.notify(std::string("Parameter hotkey create failed: ")+p.key);
    }
    if(!canAdd)ImGui::EndDisabled();

    ImGui::Spacing();ImGui::SeparatorText(tr("已绑定快捷键","Bound shortcuts","設定済みキー"));
    std::string removeId;
    if(ImGui::BeginTable("##hotkeys",5,ImGuiTableFlags_SizingStretchProp|ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable)){
        ImGui::TableSetupColumn(tr("动作","Action","アクション"),ImGuiTableColumnFlags_WidthStretch,2.2f);
        ImGui::TableSetupColumn(tr("数值","Amount","値"),ImGuiTableColumnFlags_WidthFixed,110*u);
        ImGui::TableSetupColumn(tr("按键","Shortcut","キー"),ImGuiTableColumnFlags_WidthStretch,1.1f);
        ImGui::TableSetupColumn("##unbind",ImGuiTableColumnFlags_WidthFixed,78*u);
        ImGui::TableSetupColumn("##remove",ImGuiTableColumnFlags_WidthFixed,72*u);ImGui::TableHeadersRow();
        for(auto&a:app_.hotkeys.actions()){
            ImGui::TableNextRow();ImGui::PushID(a.id.c_str());
            ImGui::TableSetColumnIndex(0);const auto label=hotkeyLabel(a.id,a.label);ImGui::TextUnformatted(label.c_str());
            ImGui::TableSetColumnIndex(1);
            if(const auto* spec=app_.parameterHotkey(a.id)){
                float magnitude=std::abs(spec->delta);ImGui::SetNextItemWidth(-1);
                if(ImGui::InputFloat("##amount",&magnitude,0,0,"%.2f")&&std::isfinite(magnitude)&&magnitude>0.0f)app_.updateParameterHotkeyDelta(a.id,magnitude);
            }else ImGui::TextDisabled("--");
            ImGui::TableSetColumnIndex(2);
            const std::string shortcut=app_.hotkeys.isCapturing(a.id)?tr("请按组合键...","Press keys...","キーを入力..."):(a.chord.vk?a.chord.text:tr("点击绑定","Click to bind","クリックして設定"));
            if(ImGui::Button((shortcut+"##shortcut").c_str(),ImVec2(-1,0)))app_.hotkeys.beginCapture(a.id);
            ImGui::TableSetColumnIndex(3);if(ImGui::Button(tr("解绑","Unbind","解除"),ImVec2(70*u,0))){if(app_.hotkeys.unbind(a.id))app_.config.saveHotkey(a.id,"");}
            ImGui::TableSetColumnIndex(4);if(app_.parameterHotkey(a.id)){if(ImGui::Button(tr("删除","Remove","削除"),ImVec2(64*u,0)))removeId=a.id;}else ImGui::TextDisabled("--");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if(!removeId.empty())app_.removeParameterHotkey(removeId);
}


}
