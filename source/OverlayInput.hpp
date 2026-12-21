#pragma once
#include <Windows.h>
struct IDXGISwapChain;
struct IDirect3DDevice9;
// In-game settings overlay (source/Overlay.cpp), Debug builds only
namespace MP3Overlay
{
#ifdef ASI_OVERLAY
    void Present9(IDirect3DDevice9* device);
    void BeforeReset();
    void AttachWindow(HWND window);
    void Present(IDXGISwapChain* swapchain);
    bool BlocksInput();
    void Shutdown();
#else
    inline void AttachWindow(HWND) {}
    inline void Present(IDXGISwapChain*) {}
    constexpr bool BlocksInput() { return false; }
    inline void Shutdown() {}
#endif
}
