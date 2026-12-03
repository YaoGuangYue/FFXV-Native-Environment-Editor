#pragma once
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <string>
#include <cstdint>

namespace ffxv { class App;
class D3D11Hook {
public:
    explicit D3D11Hook(App& app):app_(app){}
    ~D3D11Hook()=default;
    bool install();
    void shutdown();
    bool initialized() const { return imguiReady_; }
    void requestTextScale(float scale);
    float loadedTextScale() const { return loadedTextScale_; }
private:
    using PresentFn=HRESULT(__stdcall*)(IDXGISwapChain*,UINT,UINT);
    using ResizeFn=HRESULT(__stdcall*)(IDXGISwapChain*,UINT,UINT,UINT,DXGI_FORMAT,UINT);
    static HRESULT __stdcall hookPresent(IDXGISwapChain*,UINT,UINT);
    static HRESULT __stdcall hookResize(IDXGISwapChain*,UINT,UINT,UINT,DXGI_FORMAT,UINT);
    static LRESULT CALLBACK hookWndProc(HWND,UINT,WPARAM,LPARAM);
    bool initImGui(IDXGISwapChain* swap);
    void createRenderTarget(IDXGISwapChain* swap);
    void releaseRenderTarget();
    bool createDummyTargets(void*& present,void*& resize);
    bool buildFontAtlas(float pixelSize);
    bool applyPendingFontScale();
    bool guardedApplyPendingFontScale();
    bool guardedRenderFrame();
    App& app_;
    PresentFn originalPresent_{};
    ResizeFn originalResize_{};
    void* presentTarget_{};
    void* resizeTarget_{};
    HWND hwnd_{};
    WNDPROC oldWndProc_{};
    ID3D11Device* device_{};
    ID3D11DeviceContext* context_{};
    ID3D11RenderTargetView* rtv_{};
    bool imguiReady_{};
    bool hooksReady_{};
    std::string iniPath_;
    float pendingTextScale_{};
    float loadedTextScale_=1.0f;
    std::uint64_t lastFontRebuildTick_{};
    DWORD lastSehException_{};
    bool renderFaulted_{};
}; }
