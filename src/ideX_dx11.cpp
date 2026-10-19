// ideX drop-in build: Direct3D 11 renderer and the ImGui-style backend (ideX/impl/ideX_impl_dx11.h).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "backends/dx11/DX11Backend.cpp"
#include "backends/dx11/DX11SwapChain.cpp"
#include "impl/ideX_impl_dx11.cpp"

#if defined(_MSC_VER)
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")
#endif
