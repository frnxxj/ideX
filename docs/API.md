# ideX API overview

A map of the public API: what each module is for, its main types, and where to read the details.
The headers under [`include/ideX`](../include/ideX) are the reference; each one starts with a usage
comment. Everything lives in namespace `ideX` (UI in `ideX::ui`, Direct3D 11 in `ideX::dx11`, Direct3D 12 in
`ideX::dx12`, Win32 in `ideX::win32`). `#include <ideX/ideX.h>` pulls in the platform-independent parts.

Which entry point to use:

| You have | Use |
|---|---|
| nothing yet, want a window with UI | [`Application`](#application) |
| your own Win32 + D3D11 / D3D12 app or game | [ImGui-style backends](#imgui-style-integration) (`ImplWin32_*`, `ImplDX11_*` / `ImplDX12_*`) |
| your own loop, want full control | [`ui::Context`](#ui) + [`Renderer`](#renderer-and-backends) + [`dx11::Backend`](#direct3d-11) / [`dx12::Backend`](#direct3d-12) |
| only 2D drawing, no widgets | [`DrawList`](#drawing) + `Renderer` + a backend |

## Core

[`core/Base.h`](../include/ideX/core/Base.h), [`core/Math.h`](../include/ideX/core/Math.h),
[`core/Color.h`](../include/ideX/core/Color.h), [`core/Input.h`](../include/ideX/core/Input.h)

- `Vec2`, `Rect` (x, y, w, h), `CornerRadii`, `Transform2D` (2x3 affine). All positions are DIPs
  (device-independent pixels); the pixel scale is applied by the renderer.
- `Color`: float RGBA, straight alpha, sRGB. `Color::Hex(0xRRGGBB)`, `Colors::*`, conversions to and from
  linear RGB, HSV, HSL, Oklab and Oklch, `Color::Mix(a, b, t, ColorSpace)`.
- `Key`, `MouseButton`, `KeyMods`, `Cursor`: input types shared by the platform layers and the UI.

## Drawing

[`render/DrawList.h`](../include/ideX/render/DrawList.h), [`render/Paint.h`](../include/ideX/render/Paint.h),
[`render/Path.h`](../include/ideX/render/Path.h), [`render/Font.h`](../include/ideX/render/Font.h),
[`render/Svg.h`](../include/ideX/render/Svg.h)

- `DrawList` records one frame of 2D drawing:
  - shapes: `FillRect`, `FillRect4` (corner colors), `StrokeRect`, `FillCircle`, `StrokeCircle`,
    `FillEllipse`, `StrokeEllipse`, `Line`, `Arc`, `Polyline`, `FillPolygon`, `Bezier`, `FillPath`,
    `StrokePath`;
  - effects: `Shadow` (drop / inner), `BackdropBlur`, `Noise`, `Image`, `Text`, `Svg`;
  - state stacks: `PushClipRect` (optionally rounded), `PushTransform`, `PushOpacity`, `PushLayer`
    (`LayerDesc`: opacity, `BlendMode`, blur).
- `Paint`: `Solid`, `Linear`, `Radial`, `Angular`, `Diamond` gradients (up to 8 stops, interpolated in a
  chosen `ColorSpace`), plus helpers `Vertical`, `Horizontal`, `LinearAngle`.
- `Path` (move / line / quad / cubic / arc / close, `FillRule` non-zero or even-odd) and `StrokeStyle`
  (width, joins, caps, dashes, trimming, alignment).
- `TextSpacing` (Figma-style text properties): `LineHeight` (`Auto`, `Px`, `Percent`, `Multiple`), `LetterSpacing`
  (`Px`, `Percent`), `paragraphSpacing`. Accepted by `TextLayout`, `TextOptions::spacing`, `DrawList::Text`,
  `Font::Measure` / `MeasureWidth` / `BreakLines` / `CaretOffset` / `HitTest`, `Label::spacing`, `TextBox::spacing`
  and `Theme::textSpacing` (default for Label and TextBox).
- `Font`: `LoadFromFile`, `LoadFromMemory`, `SetDefault`, `AddFallback`, measuring (`MeasureWidth`,
  `BreakLines`, `GetMetrics`). Glyphs are rasterized on demand into a shared atlas.
  Adding a fallback advances a shared revision, including for nested fallback chains. Reused
  layouts refresh on `Update`. On-demand contexts request a new layout on the next redraw poll.
- `SvgImage`: `LoadFromFile` / `LoadFromMemory`, drawn with `DrawList::Svg`. See the README for the
  supported SVG subset.

## Images

[`render/Texture.h`](../include/ideX/render/Texture.h)

- `ImageData`: decoded RGBA8 pixels (straight alpha). `FromFile(utf8Path, options, &error)`,
  `FromMemory(bytes, size, ...)`, `FromPixels(w, h, rgba, pitch)`. Decoding uses WIC on Windows: PNG, JPEG,
  GIF (first frame), BMP, TIFF, ICO, JPEG XR, DDS, plus WebP / HEIF / AVIF when the codecs are installed.
  `ImageDecodeOptions`: `maxSize` (downscale the longest side), `applyOrientation` (EXIF rotation).
  `FromPixels(w, h, std::span<const u8> rgba, pitch)` checks the supplied byte count, including
  row padding (the final row needs only its visible pixels). The raw pointer overload requires
  a readable buffer of that size. File decoding reads from a Windows file handle after checking size.
- `Texture`: a backend-independent texture (`FromFile`, `FromMemory`, `FromPixels`, `FromImage`,
  `SetImage`). Draw it like any `ITexture` (`DrawList::Image`, `ui::Image`); each `Renderer` uploads its own
  GPU copy on first use and frees it with the Texture, so it works in every integration mode, in several
  windows and across device losses.

## Renderer and backends

[`render/Renderer.h`](../include/ideX/render/Renderer.h), [`render/RenderBackend.h`](../include/ideX/render/RenderBackend.h)

- `Renderer` merges DrawLists into one `RenderFrame` and hands it to an `IRenderBackend`. It owns the GPU
  copies of the font atlas and the gradient LUT. `Render(lists, width, height, pixelScale, clear)`.
  `InvalidateDeviceObjects()` after a device loss (atlas and LUT are re-uploaded on the next frame).
  The LUT holds 256 distinct stop sets per frame. Additional uncached gradients use their first
  stop multiplied by the paint tint. `LastStats().gradientFallbacks` counts affected primitives.
  `lutRowsChanged`, `lutRowsUploaded` and `lutUploadCalls` track incremental uploads. Adjacent
  dirty rows share an upload, and gaps of 32 or more clean rows split the range.
- `IRenderBackend` is the contract every backend implements (D3D11 and D3D12 so far): `CreateTexture`,
  `UpdateTexture`, `Execute`. Where a frame goes (target, command list, frame pacing) is backend-specific API.
  `RenderBackend.h` documents the vertex / primitive / command encoding (`DrawVertex`, `GpuPrim`,
  `DrawCmd`).
- `ITexture` / `TexturePtr`: textures for `DrawList::Image` and `ui::Image`, either a backend's own or an
  `ideX::Texture` (`ITexture::AsTexture()`), which the Renderer swaps for its GPU copy before the frame
  reaches the backend. Pixels are given with straight alpha. `TextureDesc::keepCpuCopy = false` tells a
  backend not to keep a copy for device-loss recovery (the owner uploads again).

## Direct3D 11

[`backends/dx11/DX11Backend.h`](../include/ideX/backends/dx11/DX11Backend.h),
[`backends/dx11/DX11SwapChain.h`](../include/ideX/backends/dx11/DX11SwapChain.h)

- `dx11::CreateDevice(DeviceOptions, ...)`: hardware device (debug layer optional), WARP fallback or
  `forceWarp`.
- `dx11::Backend(device, context, BackendOptions)`: the D3D11 `IRenderBackend`. It never owns the device or
  the target: `SetRenderTarget(rtv, w, h)` before each frame. Works on typeless, sRGB-view, typed `_SRGB`
  and MSAA targets; `preserveState` saves and restores the host's pipeline state (overlay use).
  - Textures: `CreateTexture` (RGBA8 stored premultiplied, images get mipmaps), `WrapTexture(srv, w, h,
    format, premultiplied)` for host views.
  - Device loss: `IsDeviceLost()`, `InvalidateDeviceObjects()`, `CreateDeviceObjects(newDevice, context)`;
    textures from `CreateTexture` survive.
  - `LastStats()`: draw calls, blur passes, layers, layer texture memory.
  - Shaders are precompiled; `BackendOptions::debugShaders` compiles them at runtime with debug info
    (loads `d3dcompiler_47.dll` on demand).
- `dx11::SwapChain`: flip-model swap chain with a frame-latency waitable object, tearing support,
  occlusion detection. `Present()` returns false when the device was removed.

## Direct3D 12

[`backends/dx12/DX12Backend.h`](../include/ideX/backends/dx12/DX12Backend.h)

- `dx12::CreateDevice(DeviceOptions, &device)`: default hardware adapter (debug layer optional), WARP
  fallback or `forceWarp`.
- `dx12::Backend(device, queue, BackendOptions)`: the D3D12 `IRenderBackend`, with the same features and
  output as the D3D11 one (it runs the same precompiled shaders). It never owns the device, the queue or the
  target, and records into the host's command list. Per frame: `BeginFrame()` (rotates the per-frame upload
  ring and descriptors over `framesInFlight` slots), `SetCommandList(list)`, `SetRenderTarget(resource, w, h,
  viewFormat, state)`, then `Execute` (through `Renderer::Render`). Works on typeless, sRGB-view, typed
  `_SRGB` and MSAA targets in any resource state (left as it was).
  - Synchronization: with a `queue` the backend fences its own per-frame memory; without one the host's
    frame fences must cover `framesInFlight` frames.
  - Descriptors: own shader-visible heaps, or a range of the host's heap (`BackendOptions::srvHeap`,
    `srvHeapFirst`, `srvHeapCount`).
  - Textures: `CreateTexture` / `UpdateTexture` copy the pixels; the GPU copies are recorded at the start of
    the next `Execute`. RGBA8 is stored premultiplied, images get mipmaps (built on the CPU).
    `WrapTexture(resource, format, premultiplied)` for host textures; `NativeHandle()` is the
    `ID3D12Resource*`.
  - Device loss: `IsDeviceLost()`, `InvalidateDeviceObjects()`, `CreateDeviceObjects(newDevice, newQueue
    [, options])`; textures from `CreateTexture` survive.
  - `LastStats()`: draw calls, blur passes, layers, layer texture memory, uploaded texture regions.
  - `BackendOptions::debugShaders` as for D3D11.

## Platform (GLFW)

[`platform/glfw/GlfwPlatform.h`](../include/ideX/platform/glfw/GlfwPlatform.h)

Enable `IDEX_PLATFORM_GLFW` in CMake or compile `src/ideX_glfw.cpp` and link GLFW 3.4+.
Create the binding on the GLFW main thread after installing your own callbacks. It chains
existing handlers and leaves the window user pointer alone. Keep the callbacks installed
until detaching. Use one binding per window and context.

```cpp
// window is a GLFWwindow* owned by the application.
ideX::ui::Context ctx;
auto platform = ideX::glfw::Platform::Attach(window, ctx);
if (!platform) return;  // null window or duplicate binding
while (!glfwWindowShouldClose(window)) {
    glfwPollEvents();
    ctx.Update(deltaSeconds());  // supplied by the host
    const auto& list = ctx.Render();
    drawAndPresent(list, ctx.PixelScale());  // supplied by the host
}
platform.reset();  // before destroying ctx or window, and before glfwTerminate()
```

The adapter supplies mouse, scroll, keyboard, committed Unicode input, file drops, focus loss,
cursor shapes, clipboard and timing. It converts window coordinates and framebuffer dimensions
to DIPs using the window content scale. Call `SyncViewport()` to refresh it manually.
GLFW delivers file paths on release only. IME pre-edit and the Win32 eyedropper are unavailable
through this adapter. Supply fonts and a renderer separately.

## Platform (Win32)

[`platform/win32/Win32Platform.h`](../include/ideX/platform/win32/Win32Platform.h),
[`platform/win32/Win32Fonts.h`](../include/ideX/platform/win32/Win32Fonts.h)

- `win32::Window`: a DPI-aware window that translates messages into ui::Context input
  (`SetInputTarget`), with `onResize`, `onPaint` and `onMessage` hooks.
- `win32::PlatformServices`: cursor, clipboard, time and the eyedropper (`win32::PickScreenColor`) for the UI. `win32::LoadSystemFonts()` makes
  Segoe UI (with icon and symbol fallbacks) the default font.
- `win32::RegisterDropTarget(hwnd, sink)` / `RevokeDropTarget`: OLE drop target for files and text dragged
  from other applications (with the Windows drag image), forwarded to `IInputSink::OnDragEnter` /
  `OnDragOver` / `OnDragLeave` / `OnDrop`. `win32::Window` registers itself (`WindowDesc::acceptDrops`).

## UI

[`ui/Context.h`](../include/ideX/ui/Context.h), [`ui/Widget.h`](../include/ideX/ui/Widget.h),
[`ui/Layout.h`](../include/ideX/ui/Layout.h), [`ui/Theme.h`](../include/ideX/ui/Theme.h),
[`ui/Style.h`](../include/ideX/ui/Style.h), [`ui/Widgets.h`](../include/ideX/ui/Widgets.h)

- `ui::Context` owns the widget tree (`Root()`, `Overlay()`), takes input (`OnMouseMove`, `OnKey`,
  `OnTextInput`, ...), and per frame runs `Update(dt)` then `Render()`, which returns the UI's DrawList.
  `NeedsRedraw()` / `TimeUntilNextRedraw()` let a host render only when something changes.
- `ui::Widget`: retained widgets. `parent->Add<T>(args...)` creates children; `layout` (flex-like rows and
  columns, `Length::Fill()`, gaps, padding), style, animations and the virtual hooks `OnMeasure`,
  `OnPaint`, `OnUpdate` and input handlers for custom widgets (see "Custom widgets" in the README).
- Widgets ([`ui/widgets/`](../include/ideX/ui/widgets)): `Button`, `Checkbox`, `Toggle`, `Slider`,
  `ProgressBar`, `TextBox`, `ComboBox`, `Tabs`, `ScrollView`, `Panel`, `Window` (glass, draggable),
  `Label`, `Image`, `Separator`, `SvgIcon`, `Tooltip`.
- `Theme` (dark and light) supplies colors, radii and fonts; widgets animate state changes.
- `TextBox` shares `undoLimit` (200 steps) and `undoByteLimit` (32 MiB of UTF-8 snapshot text)
  across undo and redo. Changes apply on the next edit, Undo or Redo. Zero disables history.
  An edit whose previous text exceeds the budget clears the history. Increase the budget for
  larger documents. Unwrapped multiline fields use measured line widths for horizontal scrolling.
- `Table::SortBy` preserves selection even before the first frame. Numeric columns accept finite
  values with surrounding whitespace. Missing, partial and non-finite values stay last in input
  order in both directions. A custom comparator takes precedence.
- `TreeView::ExpandAll(false)` moves a hidden selection to the remaining visible ancestor and
  calls `onNodeSelect` once if it changed. Adding or clearing children invalidates cached rows.
- `VirtualList` hides the thumb when the row viewport is at most 24 DIPs high. Wheel and keyboard
  scrolling remain available.
- `ColorPicker` ([`ui/widgets/ColorPicker.h`](../include/ideX/ui/widgets/ColorPicker.h)): square, hue and alpha
  bars, eyedropper, `SetFormat(ColorFormat)` for the value field, a right-click copy / paste menu. The free
  functions `FormatColor(color, format, withAlpha, css)` and `ParseColor(text, out, assumed)` convert colors
  to and from HEX / RGB / HSL / HSV / OKLCH text (CSS functions or bare lists).
- Drag and drop ([`ui/DragDrop.h`](../include/ideX/ui/DragDrop.h)): sources set `Widget::onDragStart`
  (fill a `DragData`: `type`, `text`, `files`, `value` as `std::any`, optional `preview`), targets
  `onDragOver` (return a `DropEffect`) and `onDrop`; the source gets `onDragEnd(data, effect)`.
  `IsDragged()` / `IsDragOver()` for feedback, `Widget::dropHighlight` for the default outline,
  `Theme::dragThreshold`. `Context::IsDragging`, `CurrentDrag`, `DropTarget`, `BeginDrag`, `CancelDrag`;
  drags from other applications arrive through `Context::OnExternalDragEnter` / `Over` / `Leave` / `Drop`
  with `type` `"files"` or `"text"`.

### Docking

[`ui/widgets/DockSpace.h`](../include/ideX/ui/widgets/DockSpace.h)

```cpp
using namespace ideX::ui;
auto* dock = root->Add<DockSpace>();
dock->layout.height = Length::Fill();
auto* editor = dock->AddPanel("Editor");
editor->Add<TextBox>()->multiline = true;
auto* files = dock->AddPanel("Files");
files->Add<TreeView>();
dock->Dock(files, editor, DockSpace::Side::Left, 0.3f);
```

`AddPanel` returns a column container in the first group. Use `Activate(panel)` to select
a tab, `panel->Remove()` to close it and `TabRect(panel)` for its header in layout coordinates.
Drag a tab to the center of another pane to group them, or to an edge to split the group.
Drag the divider to resize, double-click it to reset the split, or press Escape to cancel
a drag. Closing the last tab in a group collapses its split. Moving a tab keeps the same
child widgets. Docking is local to one workspace, without separate native windows or saved layouts.

## Animation

Timeline callbacks run in traversal order across every iteration crossed by a tick. A Yoyo turn
fires its shared endpoint once. Explicit `Seek` stays silent. Replacing a label can extend the
timeline and moving it earlier preserves the existing duration.

[`anim/Anim.h`](../include/ideX/anim/Anim.h) and the headers next to it

- `Animated<T>`: a value that moves to its target with a `Spring` or a tween (`Easing`), for any type with
  `AnimTraits` (floats, `Vec2`, `Color`, `Rect`, ...).
- `Tween`, `Keyframes`, `Timeline` for scripted sequences; `Animator` drives them and reports whether
  anything is still running.

## ImGui-style integration

[`Integration.h`](../include/ideX/Integration.h), [`impl/ideX_impl_win32.h`](../include/ideX/impl/ideX_impl_win32.h),
[`impl/ideX_impl_dx11.h`](../include/ideX/impl/ideX_impl_dx11.h),
[`impl/ideX_impl_dx12.h`](../include/ideX/impl/ideX_impl_dx12.h)

- Frame API around a global context: `CreateContext`, `DestroyContext`, `GetRoot`, `NewFrame`, `Render`,
  `GetDrawData`, `GetIO` (`FrameIO`: `deltaTime`, `displaySize`, `pixelScale`, `wantCaptureMouse`,
  `wantCaptureKeyboard`, `needsRedraw`), `GetBackgroundDrawList` / `GetForegroundDrawList`.
  `GetDrawData()` is null until `Render()` for the current context, and is invalidated by
  `NewFrame()` or a context switch.
- Win32: `ImplWin32_EnableDpiAwareness`, `ImplWin32_Init(hwnd)`, `ImplWin32_NewFrame`,
  `ImplWin32_WndProcHandler`, `ImplWin32_Shutdown`. `ImplWin32Options::acceptDrops` registers the window
  for drops from other applications.
- D3D11: `ImplDX11_Init(device, context)`, `ImplDX11_NewFrame`, `ImplDX11_RenderDrawData(drawData, rtv)`,
  `ImplDX11_Shutdown`, `ImplDX11_CreateTexture`, `ImplDX11_WrapTexture`, and for device loss
  `ImplDX11_IsDeviceLost`, `ImplDX11_InvalidateDeviceObjects`, `ImplDX11_CreateDeviceObjects`.
- D3D12: `ImplDX12_Init(device, numFramesInFlight, rtvFormat, queue)` or `ImplDX12_Init(ImplDX12_InitInfo)`
  (adds an optional descriptor range of the host's heap), `ImplDX12_NewFrame`,
  `ImplDX12_RenderDrawData(drawData, commandList, renderTarget, state)`, `ImplDX12_Shutdown`,
  `ImplDX12_CreateTexture`, `ImplDX12_WrapTexture`, `ImplDX12_IsDeviceLost`, `ImplDX12_InvalidateDeviceObjects`,
  `ImplDX12_CreateDeviceObjects`.
- Complete examples: [`examples/dropin_dx11/main.cpp`](../examples/dropin_dx11/main.cpp),
  [`examples/dropin_dx12/main.cpp`](../examples/dropin_dx12/main.cpp).

## Application

[`app/Application.h`](../include/ideX/app/Application.h)

- `Application(AppDesc)`: window + D3D11 device + swap chain + Renderer + ui::Context in one object.
  `Root()`, `Context()`, `onUpdate(dt)`, `onDraw(background, foreground)`, `Run()`, `Quit()`,
  `RequestRedraw()`. Renders on demand (an idle app uses no CPU or GPU) and recreates the device after a
  device loss (`SimulateDeviceLoss()` tests that path). CMake builds this helper only when Win32
  and DX11 are enabled (`IDEX_HAS_APPLICATION=1`).
- Complete example: [`examples/demo/main.cpp`](../examples/demo/main.cpp).
