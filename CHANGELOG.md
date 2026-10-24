# Changelog

All notable changes to ideX. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/) (before 1.0 the API may change in minor
versions). Releases are tagged `vX.Y.Z` (the version is also in the root `CMakeLists.txt`).

## [Unreleased]

### Added
- Direct3D 12 backend (issue #15): `dx12::Backend` (`backends/dx12/DX12Backend.h`) with the same features
  and output as the DX11 one (SDF primitives, gradients, text, backdrop blur, layers with opacity / blur /
  17 blend modes, region-sized pooled layer targets, typeless / sRGB-view / typed `_SRGB` / MSAA host targets
  in any resource state, premultiplied mipmapped images, device-loss recovery, stats). It records into the
  host's command list, rotates per-frame upload memory and descriptors over `framesInFlight` slots (fenced
  on the optional queue), records texture uploads into the next frame's commands, and can allocate its
  descriptors from a range of the host's heap. It runs the DX11 shader bytecode unchanged (shader model 5.0
  with root signatures), so no new precompiled shaders. `dx12::CreateDevice`.
- ImGui-style D3D12 backend `ideX/impl/ideX_impl_dx12.h`: `ImplDX12_Init` (also with `ImplDX12_InitInfo`),
  `ImplDX12_NewFrame`, `ImplDX12_RenderDrawData(drawData, commandList, renderTarget, state)`,
  `ImplDX12_Shutdown`, `ImplDX12_CreateTexture`, `ImplDX12_WrapTexture`, `ImplDX12_IsDeviceLost`,
  `ImplDX12_InvalidateDeviceObjects`, `ImplDX12_CreateDeviceObjects`. Drop-in file `src/ideX_dx12.cpp`,
  CMake option `IDEX_BACKEND_DX12` (on by default on Windows).
- `examples/dropin_dx12`: a plain Win32 + D3D12 app with the ImGui-style backends (`--frames N`, `--warp`,
  `--simulate-device-loss N`, `--screenshot file.png`, `--host-heap`). backend_test `--dx12`: the same scene
  and checks through the D3D12 backend, compared with the same WARP reference image. ctest:
  `backend_test_dx12_warp`, `dropin_dx12_smoke`, `dropin_dx12_host_heap`; CI compiles the drop-in files for
  x64 and x86 and runs backend_test under the D3D12 debug layer.
- Text spacing like Figma: `TextSpacing` with `LineHeight` (Auto / Px / Percent / Multiple), `LetterSpacing`
  (Px / Percent) and paragraph spacing, used by `TextLayout`, `DrawList::Text` (`TextOptions::spacing`),
  `Font` measuring, `Label::spacing`, `TextBox::spacing` and `Theme::textSpacing`. `TextLine::top`,
  `TextLayout::LineAtY()`. Demo: "Typography" card with live sliders on the Controls page.
- Direct3D 11 device-loss recovery: `dx11::Backend::IsDeviceLost()`, `InvalidateDeviceObjects()`,
  `CreateDeviceObjects()`; `Renderer::InvalidateDeviceObjects()`; `ImplDX11_IsDeviceLost()`,
  `ImplDX11_InvalidateDeviceObjects()`, `ImplDX11_CreateDeviceObjects()`. Textures made by the backend keep a
  CPU copy and survive. `Application` recreates its device and swap chain instead of quitting
  (`Application::SimulateDeviceLoss()` for testing).
- `dx11::DeviceOptions::forceWarp`; `Backend::Stats::layerTextureBytes`.
- `WrapTexture(..., premultiplied)` / `ImplDX11_WrapTexture(..., premultiplied)` for premultiplied host views.
- backend_test: `--warp`, `--device-loss`, `--debug-shaders`, `--embedded-out <dir>`, typed-sRGB host target
  checks, scaled-image and nested-layer cases. dropin_dx11: `--warp`, `--simulate-device-loss N`,
  `--screenshot file.png`.
- CMake checks: the configure step fails when a `src/**/*.cpp` is missing from the drop-in unity files
  (`ideX_unity_files` test); `ideX_shader_bytecode` fails when the committed shader bytecode is stale.
- GitHub Actions CI, `.gitattributes`, this changelog and the [API overview](docs/API.md).

### Changed
- `IRenderBackend` contract (`RenderBackend.h`), proven by the second backend: unchanged in code; its comments
  now state that a frame's destination (target, command list, frame pacing) is backend-specific API, that
  texture uploads may be deferred until the next `Execute()`, and that `Execute()` may run several times per
  frame. `ITexture::NativeHandle()` is the `ID3D12Resource*` on D3D12.
- DX11 shaders are compiled at build time with fxc into the committed
  `src/backends/dx11/shaders/dx11_shaders_bytecode.inl`; `d3dcompiler_47.dll` is no longer linked and is
  loaded only for `BackendOptions::debugShaders`. Start-up to the first frame went from ~0.37 s to ~0.20 s.
- RGBA8 textures are stored premultiplied and images get mipmaps: no dark fringes at transparent edges,
  no shimmering when drawn small.
- Layer render targets are sized to the layer's region and pooled by size instead of covering the whole
  target per nesting depth (backend_test at 3840x2700: 80.6 MB -> 1.8 MB).
- Host render targets typed `_SRGB` are rendered through an intermediate UNORM target (colors were
  encoded twice).

## [0.1.0] - not tagged yet

First version: DrawList with SDF shapes, gradients, shadows, backdrop blur, layers and blend modes;
FreeType text; SVG; animation engine; retained UI toolkit; Win32 platform layer; Direct3D 11 backend;
ImGui-style drop-in integration and `ideX::Application`.
