#include "D3D11Hook.h"
#include "../core/App.h"
#include <MinHook.h>
#include <imgui.h>
#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <cstdio>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace ffxv {
namespace { D3D11Hook* g_hook=nullptr;
bool mouseMessage(UINT m){return (m>=WM_MOUSEFIRST&&m<=WM_MOUSELAST);}
bool keyboardMessage(UINT m){return (m>=WM_KEYFIRST&&m<=WM_KEYLAST)||m==WM_CHAR||m==WM_SYSCHAR;}
}
bool D3D11Hook::createDummyTargets(void*& present,void*& resize){
    present=nullptr;resize=nullptr;
    HINSTANCE hi=GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc),CS_CLASSDC,DefWindowProcW,0,0,hi,nullptr,nullptr,nullptr,nullptr,L"FFXVNativeDummy",nullptr};
    RegisterClassExW(&wc);
    HWND w=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,100,100,nullptr,nullptr,hi,nullptr);
    if(!w){UnregisterClassW(wc.lpszClassName,hi);return false;}
    DXGI_SWAP_CHAIN_DESC sd{};sd.BufferCount=1;sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.OutputWindow=w;sd.SampleDesc.Count=1;sd.Windowed=TRUE;sd.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,D3D_FEATURE_LEVEL_10_0},got{};
    IDXGISwapChain* swap=nullptr;ID3D11Device* dev=nullptr;ID3D11DeviceContext* ctx=nullptr;
    HRESULT hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,3,D3D11_SDK_VERSION,&sd,&swap,&dev,&got,&ctx);
    if(FAILED(hr))hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,levels,3,D3D11_SDK_VERSION,&sd,&swap,&dev,&got,&ctx);
    if(SUCCEEDED(hr)&&swap){void** vt=*reinterpret_cast<void***>(swap);present=vt[8];resize=vt[13];}
    if(ctx)ctx->Release();if(dev)dev->Release();if(swap)swap->Release();DestroyWindow(w);UnregisterClassW(wc.lpszClassName,hi);
    return present&&resize;
}

bool D3D11Hook::install(){
    if(hooksReady_)return true;void* p=nullptr;void* r=nullptr;if(!createDummyTargets(p,r))return false;
    auto st=MH_Initialize();if(st!=MH_OK&&st!=MH_ERROR_ALREADY_INITIALIZED)return false;
    g_hook=this;presentTarget_=p;resizeTarget_=r;
    if(MH_CreateHook(p,reinterpret_cast<void*>(&hookPresent),reinterpret_cast<void**>(&originalPresent_))!=MH_OK)return false;
    if(MH_CreateHook(r,reinterpret_cast<void*>(&hookResize),reinterpret_cast<void**>(&originalResize_))!=MH_OK){MH_RemoveHook(p);return false;}
    if(MH_EnableHook(p)!=MH_OK){MH_RemoveHook(p);MH_RemoveHook(r);return false;}
    if(MH_EnableHook(r)!=MH_OK){MH_DisableHook(p);MH_RemoveHook(p);MH_RemoveHook(r);return false;}
    hooksReady_=true;return true;
}

void D3D11Hook::createRenderTarget(IDXGISwapChain* swap){
    releaseRenderTarget();if(!device_||!swap)return;ID3D11Texture2D* back=nullptr;if(SUCCEEDED(swap->GetBuffer(0,IID_PPV_ARGS(&back)))){device_->CreateRenderTargetView(back,nullptr,&rtv_);back->Release();}
}
void D3D11Hook::releaseRenderTarget(){if(rtv_){rtv_->Release();rtv_=nullptr;}}

bool D3D11Hook::buildFontAtlas(float pixelSize){
    if(!ImGui::GetCurrentContext())return false;auto&io=ImGui::GetIO();io.Fonts->Clear();
    pixelSize=std::max(12.0f,std::round(pixelSize));
    const char* zhFont="C:\\Windows\\Fonts\\msyh.ttc";const char* jaFont="C:\\Windows\\Fonts\\meiryo.ttc";
    ImFontConfig baseCfg{};baseCfg.SizePixels=pixelSize;baseCfg.PixelSnapH=true;baseCfg.OversampleH=3;baseCfg.OversampleV=2;
    ImFont* base=nullptr;if(std::filesystem::exists(zhFont))base=io.Fonts->AddFontFromFileTTF(zhFont,pixelSize,&baseCfg,io.Fonts->GetGlyphRangesChineseFull());
    if(!base&&std::filesystem::exists(jaFont))base=io.Fonts->AddFontFromFileTTF(jaFont,pixelSize,&baseCfg,io.Fonts->GetGlyphRangesJapanese());
    if(!base)base=io.Fonts->AddFontDefault(&baseCfg);
    if(base&&std::filesystem::exists(jaFont)){ImFontConfig cfg=baseCfg;cfg.MergeMode=true;io.Fonts->AddFontFromFileTTF(jaFont,pixelSize,&cfg,io.Fonts->GetGlyphRangesJapanese());}
    io.FontDefault=base;io.FontGlobalScale=1.0f;
    return base!=nullptr&&io.Fonts->Build();
}

void D3D11Hook::requestTextScale(float scale){pendingTextScale_=std::clamp(scale,0.75f,2.50f);}

bool D3D11Hook::applyPendingFontScale(){
    if(!imguiReady_||pendingTextScale_<=0.0f)return true;
    const float requested=pendingTextScale_;pendingTextScale_=0.0f;
    if(std::abs(requested-loadedTextScale_)<0.001f)return true;
    const float previous=loadedTextScale_;
    app_.log("RELEASE_LOG font_rebuild_begin requested="+std::to_string(requested)+" previous="+std::to_string(previous));
    ImGui_ImplDX11_InvalidateDeviceObjects();
    const bool atlasOk=buildFontAtlas(18.0f*requested);
    const bool deviceOk=atlasOk&&ImGui_ImplDX11_CreateDeviceObjects();
    if(deviceOk){
        loadedTextScale_=requested;lastFontRebuildTick_=GetTickCount64();
        app_.log("RELEASE_LOG font_rebuild_ok loaded="+std::to_string(loadedTextScale_));
        return true;
    }
    app_.log(std::string("RELEASE_LOG font_rebuild_failed stage=")+(atlasOk?"device_objects":"font_atlas")+" action=rollback");
    ImGui_ImplDX11_InvalidateDeviceObjects();
    if(buildFontAtlas(18.0f*previous)&&ImGui_ImplDX11_CreateDeviceObjects()){
        loadedTextScale_=previous;lastFontRebuildTick_=GetTickCount64();
        app_.log("RELEASE_LOG font_rebuild_rollback_ok");
        return true;
    }
    app_.log("RELEASE_LOG font_rebuild_rollback_failed");
    return false;
}

bool D3D11Hook::guardedApplyPendingFontScale(){
#if defined(_MSC_VER)
    __try { return applyPendingFontScale(); }
    __except(EXCEPTION_EXECUTE_HANDLER) { lastSehException_=GetExceptionCode(); return false; }
#else
    return applyPendingFontScale();
#endif
}

bool D3D11Hook::guardedRenderFrame(){
#if defined(_MSC_VER)
    __try {
#endif
        ImGui_ImplDX11_NewFrame();ImGui_ImplWin32_NewFrame();ImGui::NewFrame();app_.onFrame();
        ImGui::Render();
        if(rtv_){context_->OMSetRenderTargets(1,&rtv_,nullptr);ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());}
        return true;
#if defined(_MSC_VER)
    } __except(EXCEPTION_EXECUTE_HANDLER) { lastSehException_=GetExceptionCode(); return false; }
#endif
}

bool D3D11Hook::initImGui(IDXGISwapChain* swap){
    if(imguiReady_)return true;if(!swap)return false;
    auto cleanup=[this]{
        releaseRenderTarget();
        if(hwnd_&&oldWndProc_){SetWindowLongPtrW(hwnd_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(oldWndProc_));oldWndProc_=nullptr;}
        if(ImGui::GetCurrentContext())ImGui::DestroyContext();
        if(context_){context_->Release();context_=nullptr;}if(device_){device_->Release();device_=nullptr;}hwnd_=nullptr;
    };
    if(FAILED(swap->GetDevice(IID_PPV_ARGS(&device_)))||!device_)return false;device_->GetImmediateContext(&context_);if(!context_){cleanup();return false;}
    DXGI_SWAP_CHAIN_DESC desc{};if(FAILED(swap->GetDesc(&desc))||!desc.OutputWindow){cleanup();return false;}hwnd_=desc.OutputWindow;
    SetLastError(0);oldWndProc_=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(&hookWndProc)));if(!oldWndProc_&&GetLastError()!=0){cleanup();return false;}
    IMGUI_CHECKVERSION();ImGui::CreateContext();auto&io=ImGui::GetIO();io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    iniPath_="FFXVNative/imgui.ini";io.IniFilename=iniPath_.c_str();
    ImGui::StyleColorsDark();auto&style=ImGui::GetStyle();style.WindowRounding=5.f;style.ChildRounding=3.f;style.FrameRounding=2.f;style.FrameBorderSize=0.f;style.WindowBorderSize=1.f;style.ItemSpacing=ImVec2(7,5);style.FramePadding=ImVec2(6,4);
    loadedTextScale_=std::clamp(app_.config.textScale,0.75f,2.50f);if(!buildFontAtlas(18.0f*loadedTextScale_)){app_.log("RELEASE_LOG imgui_init_failed stage=font_atlas");cleanup();return false;}lastFontRebuildTick_=GetTickCount64();
    if(!ImGui_ImplWin32_Init(hwnd_)){cleanup();return false;}
    if(!ImGui_ImplDX11_Init(device_,context_)){ImGui_ImplWin32_Shutdown();cleanup();return false;}
    createRenderTarget(swap);if(!rtv_){ImGui_ImplDX11_Shutdown();ImGui_ImplWin32_Shutdown();cleanup();return false;}
    imguiReady_=true;app_.log("RELEASE_LOG imgui_ready text_scale="+std::to_string(loadedTextScale_));return true;
}

HRESULT __stdcall D3D11Hook::hookPresent(IDXGISwapChain* swap,UINT sync,UINT flags){
    auto*self=g_hook;if(!self||!self->originalPresent_)return E_FAIL;
    if(!self->imguiReady_&&!self->renderFaulted_)self->initImGui(swap);
    if(self->imguiReady_&&!self->renderFaulted_){
        self->lastSehException_=0;
        if(!self->guardedApplyPendingFontScale()){
            char code[24]{};std::snprintf(code,sizeof(code),"0x%08lX",static_cast<unsigned long>(self->lastSehException_));
            self->app_.log(std::string("RELEASE_LOG renderer_exception stage=font_rebuild code=")+code);
            self->renderFaulted_=true;self->app_.overlayVisible=false;
        }else if(!self->guardedRenderFrame()){
            char code[24]{};std::snprintf(code,sizeof(code),"0x%08lX",static_cast<unsigned long>(self->lastSehException_));
            self->app_.log(std::string("RELEASE_LOG renderer_exception stage=frame code=")+code);
            self->renderFaulted_=true;self->app_.overlayVisible=false;
        }
    }
    return self->originalPresent_(swap,sync,flags);
}

HRESULT __stdcall D3D11Hook::hookResize(IDXGISwapChain* swap,UINT count,UINT width,UINT height,DXGI_FORMAT format,UINT flags){
    auto*self=g_hook;if(!self||!self->originalResize_)return E_FAIL;
    if(self->imguiReady_&&!self->renderFaulted_){ImGui_ImplDX11_InvalidateDeviceObjects();self->releaseRenderTarget();}
    HRESULT hr=self->originalResize_(swap,count,width,height,format,flags);
    if(SUCCEEDED(hr)&&self->imguiReady_&&!self->renderFaulted_){self->createRenderTarget(swap);if(!ImGui_ImplDX11_CreateDeviceObjects())self->app_.log("RELEASE_LOG renderer_resize font_device_recreate=failed");}
    else if(FAILED(hr))self->app_.log("RELEASE_LOG renderer_resize result=failed");
    return hr;
}

LRESULT CALLBACK D3D11Hook::hookWndProc(HWND h,UINT m,WPARAM w,LPARAM l){
    auto*self=g_hook;if(self&&self->imguiReady_){
        ImGui_ImplWin32_WndProcHandler(h,m,w,l);
        // v0.4.5: FFXV keeps ownership of cursor capture/raw input.  This overlay no
        // longer releases ClipCursor, forces a software cursor, swallows WM_INPUT,
        // or intercepts F1.  Use FFXV's own F1 behavior when mouse release is needed.
        if(self->app_.overlayVisible){
            auto&io=ImGui::GetIO();
            if(mouseMessage(m)&&io.WantCaptureMouse)return 1;
            if(keyboardMessage(m)&&io.WantCaptureKeyboard)return 1;
        }
    }
    if(self&&self->oldWndProc_)return CallWindowProcW(self->oldWndProc_,h,m,w,l);return DefWindowProcW(h,m,w,l);
}

void D3D11Hook::shutdown(){
    if(imguiReady_){if(hwnd_&&oldWndProc_)SetWindowLongPtrW(hwnd_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(oldWndProc_));ImGui_ImplDX11_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext();imguiReady_=false;}
    releaseRenderTarget();if(context_){context_->Release();context_=nullptr;}if(device_){device_->Release();device_=nullptr;}
    if(hooksReady_){if(presentTarget_)MH_DisableHook(presentTarget_);if(resizeTarget_)MH_DisableHook(resizeTarget_);if(presentTarget_)MH_RemoveHook(presentTarget_);if(resizeTarget_)MH_RemoveHook(resizeTarget_);MH_Uninitialize();hooksReady_=false;}if(g_hook==this)g_hook=nullptr;
}
}
