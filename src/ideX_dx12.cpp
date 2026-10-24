// ideX drop-in build: Direct3D 12 renderer and the ImGui-style backend (ideX/impl/ideX_impl_dx12.h).
// Uses the precompiled shaders of the DX11 backend (src/backends/dx11/shaders/*.inl), so keep that folder.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "backends/dx12/DX12Backend.cpp"
#include "impl/ideX_impl_dx12.cpp"

#if defined(_MSC_VER)
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#endif
