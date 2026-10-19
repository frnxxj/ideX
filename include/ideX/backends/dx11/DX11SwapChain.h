#pragma once

#include "ideX/core/Base.h"

#include <memory>

struct HWND__;  // HWND without <windows.h>
struct ID3D11Device;
struct ID3D11RenderTargetView;

namespace ideX::dx11 {

struct SwapChainDesc {
    HWND__* hwnd = nullptr;
    int width = 0;    // back buffer size in device px; 0 = window client size
    int height = 0;
    bool vsync = true;
    u32 bufferCount = 2;
    u32 maxFrameLatency = 1;  // frames the CPU may queue ahead of the display
};

// ===========================================================================
// Flip-model swap chain (DXGI_SWAP_EFFECT_FLIP_DISCARD, B8G8R8A8_UNORM) with a frame-latency
// waitable object. Usage per frame:
//
//     swapChain.WaitForNextFrame();          // blocks until DXGI can take a new frame
//     backend.SetRenderTarget(swapChain.RenderTargetView(), swapChain.Width(), swapChain.Height());
//     ...render...
//     swapChain.Present();
//
// With vsync off, presents use DXGI_PRESENT_ALLOW_TEARING when the system supports it.
// ===========================================================================
class SwapChain : NonCopyable {
public:
    SwapChain(ID3D11Device* device, const SwapChainDesc& desc);
    ~SwapChain();

    bool IsValid() const;

    // Resizes the back buffers (no-op when the size is unchanged or zero, e.g. minimized).
    // Returns false if DXGI failed. Unbinds the context's render targets first.
    bool Resize(int width, int height);

    // Waits on the frame-latency waitable object. Returns false on timeout.
    bool WaitForNextFrame(u32 timeoutMs = 1000);
    // HANDLE of the waitable object (for MsgWaitForMultipleObjects). Owned by the swap chain.
    void* FrameLatencyWaitable() const;

    ID3D11RenderTargetView* RenderTargetView() const;
    int Width() const;
    int Height() const;

    // Presents the back buffer. Returns false when the device was removed / reset.
    bool Present();
    // True when the last Present reported the window as fully occluded (skip rendering until it changes).
    bool IsOccluded() const;

    void SetVSync(bool on);
    bool VSync() const;
    bool TearingSupported() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ideX::dx11
