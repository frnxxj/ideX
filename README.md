# ideX

**Noncommercial use only.** The [ideX Noncommercial License 1.0](LICENSE) permits use,
modification and redistribution for noncommercial purposes. Include the license and copyright
notices when redistributing source or binaries. [Third-party libraries](third_party/README.md)
retain their own licenses.

A C++20 framework for 2D rendering and UI. It is as convenient as Dear ImGui but more flexible: a
retained widget tree, Figma-level drawing (gradients, background blur, shadows, noise, arbitrary
paths) and an engine for smooth animations.

The first target is **Win32 with Direct3D 11 or Direct3D 12**. The core is platform-independent: rendering
goes through the `IRenderBackend` contract (the DX12 backend proved it: it needed no change to the contract
or to UI code), so Vulkan, OpenGL, Linux and macOS can be added as new backends the same way.

Documentation: this README (building, integration, examples), the [API overview](docs/API.md) (every
module and where its reference header is) and the [changelog](CHANGELOG.md).

**Design to UI.** [Port a Figma frame to ideX](docs/Figma.md) with an optional local
exporter, C++ generator and layout checker. Try the interactive sound settings example
without a Figma account. Coding agents can start with [AGENTS.md](AGENTS.md)
or the [idex-ui skill](.agents/skills/idex-ui/SKILL.md).

![backend_test: primitives, gradients, shadows, text, noise, backdrop blur and blend modes](docs/images/backend_test.png)

## Features

- **DrawList.** Rectangles with per-corner radii, ellipses, arcs, lines, polylines, Bezier curves and paths (convex, concave, with holes, non-zero or even-odd fill rule). Strokes with miter/round/bevel joins, butt/round/square caps, dashes and trimming. Basic shapes are anti-aliased analytically with SDFs in the shader.
- **Figma-style fills.** Solid, plus linear / radial / angular / diamond gradients. Gradient stops can blend in sRGB, Linear, HSV, HSL, Oklab or Oklch.
- **Effects.** Background blur (Dual Kawase), Gaussian drop and inner shadows, noise, layers with opacity, blur and 17 blend modes, rounded clips.
- **Colors.** `Color` plus separate `RGBA8`, `HSV`, `HSL`, `Oklab` and `Oklch` structs, and hex literals.
- **Images.** `Texture::FromFile` decodes PNG, JPEG, GIF, BMP, TIFF, WebP and more (WIC, EXIF orientation, optional downscale); one `Texture` draws in every window and integration mode and survives device loss.
- **SVG.** Load SVG files and draw them through DrawList with cached meshes, fit modes and tinting; `SvgIcon` widget for themed icons.
- **Text.** HarfBuzz shaping (ligatures, GPOS kerning, marks, Arabic / Hebrew / Indic scripts), bidirectional text, COLR color emoji, FreeType rasterization into a shared glyph atlas with LRU eviction, subpixel positioning, word wrapping and ellipsis, Figma-style line height / letter spacing / paragraph spacing, fallback fonts, cached layouts (`TextLayout`).
- **Animation.** Analytically solved springs (stable at any dt), easing and cubic-bezier curves, `Animated<T>`, `Tween`, `Keyframes`, `Timeline`.
- **UI.** Widget tree, flex layout, themes, tooltips, popups, modal dialogs, focus with Tab and arrow-key (spatial) navigation, UI Automation for screen readers on Windows, group opacity (fading containers composite as one layer), drag and drop (between widgets, and files / text from Explorer and other apps), RTTI-free type queries (works with `/GR-`). Widgets: Panel, Label, Button, Checkbox, Toggle, RadioButton / RadioGroup, Slider, NumberBox (numeric input, drag value, spin box), ProgressBar, Spinner, TextBox (single / multi-line, undo / redo, password, IME composition), ScrollView, ComboBox, Tabs, Window, Dialog, MenuBar / Menu / context menus, ColorPicker (eyedropper, HEX / RGB / HSL / HSV / OKLCH, copy / paste menu), TreeView, Table (resizable, sortable columns), VirtualList (millions of rows), Splitter, Image, SvgIcon, Separator. DockSpace supports draggable tabs, nested splits and resizable dividers within a window.
- **Direct3D 11 and Direct3D 12.** A standalone window with its own device, or embedding into someone else's `ID3D11Device` / `ID3D12Device` on top of their frame (overlay). In embedded D3D11 mode the pipeline state is saved and restored; the D3D12 backend records into the host's command list with frames in flight, upload rings and its own (or the host's) descriptor heap. Both run the same precompiled shaders and produce the same pixels.
- **Low resource use.** Nothing is rendered while nothing changes. Animations run on vsync through a waitable swap chain.

## Adding ideX to your project

**C++20 or newer is required for consumers and library sources**, including drop-in builds.
The public API uses concepts and `std::span`. Linking the CMake target `ideX` propagates
`cxx_std_20`. For manual builds use `/std:c++20` (MSVC) or `-std=c++20` (Clang/GCC).
Compiling the library separately does not enable C++17 clients to include these headers.

The Windows examples use Windows 10/11 and MSVC 17.x (Visual Studio 2022). Default dependencies
(FreeType, HarfBuzz, earcut, nanosvg) are vendored in `third_party/`, so nothing is downloaded or installed.

### Option 1: copy the sources (like Dear ImGui)

Copy the `ideX` folder into your project and add these files to your build (Visual Studio project,
premake, Makefile, anything):

| File | What it contains |
|---|---|
| `src/ideX.cpp` | core, DrawList, fonts, SVG, animation, UI widgets |
| `src/ideX_freetype.c` | the FreeType subset ideX uses |
| `src/ideX_harfbuzz.cpp` | HarfBuzz text shaping (single-file amalgamation) |
| `src/ideX_win32.cpp` | Win32 platform layer + `ImplWin32_*` |
| `src/ideX_glfw.cpp` | optional alternative platform adapter, requires linking GLFW 3.4+ |
| `src/ideX_dx11.cpp` | Direct3D 11 renderer + `ImplDX11_*` |
| `src/ideX_dx12.cpp` | Direct3D 12 renderer + `ImplDX12_*` (uses the shaders in `src/backends/dx11/shaders`) |
| `src/ideX_app.cpp` | optional: `ideX::Application` (ready-made window + device) |

Include directories: `ideX/include` and `ideX/third_party/freetype/include`. Language standard: C++20.
For the default Windows build no defines or linker settings are needed: the system libraries are linked with `#pragma comment(lib, ...)`.
The DX11 shaders are compiled ahead of time (the bytecode is committed in
`src/backends/dx11/shaders/dx11_shaders_bytecode.inl`; the DX12 backend runs the same shader model 5.0
bytecode), so no shader compiler or `d3dcompiler_47.dll` is needed. `examples/dropin_dx11` and
`examples/dropin_dx12` are built exactly this way. Add only the backend files you use.

### Option 2: CMake

```cmake
add_subdirectory(ideX)
target_link_libraries(your_app PRIVATE ideX)
```

Examples and tests are enabled by default only when building ideX as the top-level project.
Use `IDEX_BUILD_EXAMPLES=ON` and/or `IDEX_BUILD_TESTS=ON` to opt in when embedding. Each native
example requires its matching platform and renderer. CMake exposes `IDEX_HAS_APPLICATION` as
`1` only when both the Win32 platform and DX11 backend are enabled; otherwise it is `0`.
The standalone `Application` helper is not part of a DX12-only or headless build.

### Optional GLFW host

Use `-DIDEX_PLATFORM_GLFW=ON` with an installed GLFW 3.4 CMake package or an existing
`glfw` target. The [GLFW adapter](docs/API.md#platform-glfw) connects an existing window to
`ui::Context`. The host supplies the graphics backend. The bundled renderers still require Windows.

### Building the examples and tests

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```bash
cmake --build build --config Release
```

```bash
ctest --test-dir build -C Release
```

Besides the unit tests, ctest checks that the drop-in unity files list every source file, that the committed
shader bytecode matches the `.hlsl` files, and (label `gpu`, on the WARP software rasterizer) that
`backend_test` matches the reference image `examples/backend_test/golden/backend_test_warp.png` (rendered
through D3D11 and, with `--dx12`, through D3D12) and that `dropin_dx11` / `dropin_dx12` run. `ctest -LE gpu` skips the ones that open a window. After an intended visual change,
regenerate the reference with `backend_test --warp --scale 1 --screenshot examples/backend_test/golden/backend_test_warp.png`.
The [retained UI visual tests](tests/visual/README.md) additionally check widget/text geometry on any
platform and final pixels against an analytic reference on DX11 WARP using a fixed embedded fixture font.

GitHub Actions ([`.github/workflows/ci.yml`](.github/workflows/ci.yml)) runs all of this for x64 and x86,
Debug and Release, compiles the drop-in files directly with `cl /W4 /WX` (x64 and x86), and runs `backend_test` under the
D3D11 and D3D12 debug layers when Windows Graphics Tools is installed. It also builds and tests the
platform-independent core on Linux and checks the `add_subdirectory` defaults.

On Linux, build and test the core (no native GPU renderer is bundled):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure -LE gpu
```

Examples after the build:

- `build/examples/demo/Release/ideX_demo.exe`: a showcase of widgets, DrawList, effects, animations and SVG (`--tab <n>` opens a page, `--screenshot <file.png>` saves a rendered frame and quits, `--novsync` uncaps the frame rate).
- `build/examples/backend_test/Release/backend_test.exe`: every primitive and effect without UI. `--screenshot file.png` saves a frame as PNG, `--warp` renders with the WARP software rasterizer, `--device-loss` (with `--screenshot`) recreates the device and checks that the frame comes out the same, `--embedded-out dir` also saves the embedded-mode host targets (typeless, MSAA, typed sRGB) there. `--dx12` (with `--screenshot`) renders the same checks through the Direct3D 12 backend into an offscreen target.
- `build/examples/dropin_dx11/Release/dropin_dx11.exe`: a plain Win32 + D3D11 app with ideX added through the ImGui-style backends (`--frames N`, `--warp`, `--simulate-device-loss N`, `--screenshot file.png`).
- `build/examples/dropin_dx12/Release/dropin_dx12.exe`: the same as a plain Win32 + D3D12 app (frames in flight, its own command list; `--host-heap` gives ideX a range of the app's descriptor heap).

## Quick start

```cpp
#include <ideX/ideX.h>

using namespace ideX;
using namespace ideX::ui;

int main() {
    AppDesc desc;
    desc.title = "Hello ideX";
    Application app(desc);
    if (!app.IsValid()) return 1;

    Widget* root = app.Root();
    root->layout.padding = EdgeInsets(24.0f);
    root->layout.gap = 12.0f;

    root->Add<Label>("Hello, ideX!", Label::Role::Title);

    auto* row = root->Add<Widget>();
    row->layout.Row().Gap(8.0f);
    auto* volume = row->Add<Slider>(0.0f, 100.0f, 40.0f);
    volume->layout.width = Length::Fill();
    auto* save = row->Add<Button>("Save", ButtonVariant::Primary);
    save->onClick = [] { /* ... */ };

    root->Add<Toggle>("Dark theme", true);

    return app.Run();
}
```

## Drawing with DrawList

There are three places to draw with a DrawList: the `app.onDraw` callback (layers below and above the UI),
the `onPaint` callback of any widget, or `OnPaint` in your own widget class.

```cpp
app.onDraw = [](DrawList& bg, DrawList& fg) {
    Rect card{40, 40, 320, 180};

    // Shadow, background blur, translucent fill, grain and outline: "glass".
    bg.Shadow(card, 16.0f, {.offset = {0, 12}, .blur = 32, .color = Color::Black(0.35f)});
    bg.BackdropBlur(card, 24.0f, 16.0f);
    bg.FillRect(card, Paint::Vertical(Color::White(0.12f), Color::White(0.04f)), 16.0f);
    bg.Noise(card, {.opacity = 0.03f}, 16.0f);
    bg.StrokeRect(card, Color::White(0.18f), 1.0f, 16.0f);

    // Gradients: coordinates in pixels, or relative (0..1 of the shape).
    bg.FillCircle({480, 130}, 60, Paint::Angular({480, 130}, 0.0f,
        {{0.0f, Colors::Violet}, {0.5f, Colors::Sky}, {1.0f, Colors::Violet}}));

    // Arc, polyline and an arbitrary path.
    fg.Arc({620, 130}, 40, -kPi / 2, kPi * 1.5f, Colors::Emerald, 6.0f);
    Vec2 pts[] = {{40, 300}, {120, 260}, {200, 320}, {280, 270}};
    fg.Polyline(pts, Colors::Amber, StrokeStyle(3.0f, LineCap::Round, LineJoin::Round));

    Path star;
    star.AddStar({400, 300}, 5, 50, 22);
    fg.FillPath(star, Paint::Radial({400, 300}, 50, Colors::Yellow, Colors::Orange));

    fg.Text(Font::Default(), 18.0f, {40, 360}, "Gradient text",
            Paint::Horizontal(Colors::Sky, Colors::Fuchsia));
};
```

DrawList state lives on stacks: `PushClipRect`, `PushTransform`, `PushOpacity` and `PushLayer`.
`PushLayer` renders its contents into a separate layer, which then gets opacity, blur and a blend mode applied.

## Colors

Every format converts implicitly to `Color`, and `Color` converts to `Paint`. So wherever a color is accepted,
you can pass any of them:

```cpp
using namespace ideX::literals;

dl.FillRect(r, Color(1.0f, 0.5f, 0.0f));           // float RGBA 0..1
dl.FillRect(r, RGBA8{255, 128, 0});                 // 8 bits per channel
dl.FillRect(r, HSV{30, 1.0f, 1.0f});                // hue in degrees
dl.FillRect(r, HSL{210, 0.8f, 0.6f, 0.5f});         // with alpha
dl.FillRect(r, Oklch{0.75f, 0.15f, 250});           // perceptual space
dl.FillRect(r, Color::Hex(0xFF8000));
dl.FillRect(r, "#ff8000cc"_hex);
dl.FillRect(r, 0xFF8000_rgb);

Color c = Colors::Blue.Lighten(0.1f).RotateHue(20).WithAlpha(0.8f);
Color mid = Color::Mix(Colors::Red, Colors::Blue, 0.5f, ColorSpace::Oklab);
```

## SVG

SVG files are parsed with nanosvg, converted into ideX paths and paints, and tessellated once. The meshes are
cached inside the image and rebuilt only when the device-pixel scale changes noticeably, so drawing an SVG
every frame costs no parsing or curve flattening.

```cpp
auto logo = SvgImage::FromFile("assets/logo.svg");          // or SvgImage::FromMemory(svgText)
dl.Svg(*logo, {20, 20, 64, 64});                             // original colors, aspect ratio kept
dl.Svg(*logo, {100, 20, 24, 24}, {.tint = Colors::White});   // single-color icon
dl.Svg(*logo, {140, 20, 200, 80}, {.fit = SvgFit::Cover});   // fill the box, clip the overflow

auto* icon = row->Add<SvgIcon>(logo, 20.0f);   // color follows the theme
icon->hoverColor = Colors::Sky;                // animated color change on hover
```

Supported: paths and basic shapes, solid fills, linear and radial gradients (with `gradientTransform`),
`fill-rule`, stroke width / caps / joins / miter / dashes, opacity, `paint-order` and `currentColor`.

## Images

`ideX::Texture` holds decoded pixels on the CPU. Every `Renderer` uploads it to its own GPU backend the first
time it is drawn (premultiplied, with mipmaps) and frees that copy when the `Texture` is destroyed, so you
load an image once and draw it anywhere, without access to the device.

```cpp
std::string error;
auto photo = ideX::Texture::FromFile("assets/photo.jpg", {.maxSize = 1024}, &error);   // nullptr + error on failure
dl.Image(photo.get(), {20, 20, 320, 200}, {0, 0, 1, 1}, ideX::Colors::White, 12.0f);     // DrawList
root->Add<ui::Image>(photo, ui::Image::Fit::Cover);                                      // widget
root->Add<ui::Image>("assets/logo.png");                                                 // widget, loads the file

ideX::ImageData img = ideX::ImageData::FromMemory(bytes, size);   // decode only (RGBA8, straight alpha)
auto generated = ideX::Texture::FromPixels(w, h, rgba);            // your own pixels
generated->SetImage(std::move(img));                                // replace; re-uploaded by every renderer
```

Prefer the size-checked overload of `FromPixels` taking `std::span<const u8>` when the buffer
size is known. Invalid dimensions, a row pitch smaller than the visible row, or an undersized
span return an empty image / null texture. The raw pointer overload still requires a sufficiently
large readable buffer. On Windows, `FromFile` opens the image once, checks its encoded size and
decodes from the file handle instead of copying the entire compressed file into memory.

Decoding uses the Windows Imaging Component: PNG, JPEG, GIF (first frame), BMP, TIFF, ICO, JPEG XR and DDS,
plus WebP, HEIF and AVIF when their codecs are installed. Photos are turned upright by their EXIF orientation,
and `maxSize` downscales large images (D3D11 textures are limited to 16384 px). Backend textures
(`ImplDX11_CreateTexture`, `ImplDX11_WrapTexture`) can still be drawn directly.

## Drag and drop

Any widget can be a drag source or a drop target. The dragged widget follows the mouse as a translucent ghost,
the target under the mouse gets an accent outline, Escape cancels.

```cpp
card->onDragStart = [card](ui::DragData& d) {
    d.type = "app/card";        // your own type
    d.value = card;             // any payload (std::any)
    return true;
};
card->onDragEnd = [card](const ui::DragData&, DropEffect effect) {
    if (effect == DropEffect::Move) card->Remove();
};
column->onDragOver = [](const ui::DragEvent& e) {
    if (!e.data.Is("app/card")) return DropEffect::None;            // not accepted here
    return e.mods.ctrl ? DropEffect::Copy : DropEffect::Move;
};
column->onDrop = [column](const ui::DragEvent& e) { /* e.pos: where, in the column's coordinates */ };
```

Files and text dragged from Explorer, a browser or an editor arrive the same way, with `e.external` set and
`data.type` equal to `ui::kDragFiles` (`data.files`, UTF-8 paths) or `ui::kDragText` (`data.text`):

```cpp
zone->onDragOver = [](const ui::DragEvent& e) { return e.data.HasFiles() ? DropEffect::Copy : DropEffect::None; };
zone->onDrop = [](const ui::DragEvent& e) {
    for (const std::string& path : e.data.files) gallery->Add<ui::Image>(ideX::Texture::FromFile(path, {.maxSize = 512}));
};
```

`ideX::Application` and `ImplWin32_Init` register the window for these drops (`AppDesc::acceptDrops`,
`ImplWin32Options::acceptDrops`). A drag starts after the mouse moves `Theme::dragThreshold` DIPs with the
button held, from the pressed widget or the nearest ancestor with `onDragStart`, but never above a widget that
took the press itself: a slider or button inside a draggable card keeps working. `IsDragged()` and
`IsDragOver()` let widgets draw their own feedback (`dropHighlight = false` hides the default outline),
`DragData::preview` replaces the ghost. The demo's "Drag & drop" page has a task board and an image drop zone.

## Text

Text is shaped with HarfBuzz and rasterized with FreeType into one shared R8 glyph atlas:
ligatures, GPOS kerning, combining marks, Arabic / Hebrew / Indic shaping and bidirectional text
(mixed left-to-right and right-to-left lines are drawn in visual order, carets and hit testing work
per cluster). Fonts added with `AddFallback` cover missing characters, including color emoji from
Segoe UI Emoji (COLR / CPAL layers).

```cpp
ideX::FontPtr font = ideX::Font::LoadFromFile(utf8Path);        // UTF-8 path, any characters
font->AddFallback(ideX::Font::LoadFromFile("C:/Windows/Fonts/seguiemj.ttf"));

dl.Text(font, 16.0f, {20, 20}, "Hello, שלום, مرحبا 👋", ideX::Colors::White);  // immediate

ideX::TextLayout layout;                       // cached: shaped and broken once
layout.Update(font, 14.0f, text, wrapWidth);   // cheap when nothing changed
dl.Text(layout, box, color, {.align = ideX::TextAlign::Center});
float caret = layout.CaretX(byteIndex);        // cluster-aware, RTL aware
```

![Text: GPOS kerning, ligatures, Cyrillic, Hebrew, Arabic, mixed bidi, Indic, color emoji, RTL ellipsis](docs/images/text_shaping.png)

`build/tests/render/<Config>/ideX_text_shot.exe out.png` regenerates this picture without a GPU.

### Line height, letter spacing, paragraph spacing

`TextSpacing` works like Figma's text properties. Line height can be `Auto` (the font's own),
fixed pixels, or a percentage of the font size; the glyphs sit centered in each line box. Letter spacing is
in pixels or a percentage of the font size (optional ligatures are turned off while it is not zero).
Paragraph spacing adds space after every `'\n'`.

```cpp
ideX::TextSpacing spacing;
spacing.lineHeight = ideX::LineHeight::Percent(150);       // or Px(24), Multiple(1.5), Auto()
spacing.letterSpacing = ideX::LetterSpacing::Percent(2);   // or Px(0.5); negative tightens
spacing.paragraphSpacing = 12.0f;

dl.Text(font, 16.0f, {20, 20}, text, color, spacing);                  // immediate
dl.Text(font, 16.0f, box, text, color, {.wrap = true, .spacing = spacing});
layout.Update(font, 14.0f, text, wrapWidth, spacing);                  // TextLayout carries its spacing
font->Measure(text, 14.0f, wrapWidth, spacing);                        // same numbers for measuring

label->spacing = spacing;                // per widget (Label, TextBox)...
theme.textSpacing = spacing;             // ...or the default for every Label and TextBox
```

`TextBox` uses the line height and letter spacing (its rows keep a uniform height, so paragraph spacing
does not apply there). Other controls (buttons, menus, tabs) keep the font's metrics. The Controls page of
the demo has a "Typography" card with live sliders.

## Animation

```cpp
// A value that smoothly follows its target. Changing the target mid-flight keeps the velocity.
Animated<float> glow{0.0f, Spring::Snappy()};
glow = 1.0f;                                                  // spring
glow.Set(0.0f, Transition(0.3f, Easing::Bezier(0.2f, 0.8f, 0.2f, 1.0f)));

// One-shot tween of a widget property (cancelled automatically if the widget is removed).
button->Animate(&button->opacity, 0.0f, 0.25f, Easing::OutCubic());

// Sequences and parallel animations.
Timeline tl;
tl.Then(Tween<float>(0.0f, 1.0f, 0.3f).Bind(&a))
  .With(Tween<Color>(Colors::Red, Colors::Blue, 0.5f).Bind(&color))
  .Call([] { /* done */ });
tl.Play();
```

Spring presets: `Default`, `Gentle`, `Snappy`, `Bouncy`, `Stiff`, `Slow`. You can also define a spring with
`Spring::FromResponse(response, dampingRatio)`, as in SwiftUI.

## Custom widgets

```cpp
class ProgressRing : public ui::Widget {
public:
    ProgressRing() { layout.Size(Length::Px(64), Length::Px(64)); }

    void SetValue(float v) { value_ = v; }   // animated with a spring

private:
    Animated<float> value_{0.0f, Spring::Gentle()};
    Animated<float> hover_{0.0f, Spring::Snappy()};

    void OnUpdate(float) override { hover_ = IsHovered() ? 1.0f : 0.0f; }

    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        Vec2 c = Bounds().Center();
        float r = Bounds().w * 0.5f - 6.0f;
        dl.StrokeCircle(c, r, t.border, 6.0f);
        dl.Arc(c, r, -kPi / 2, kTau * value_, Paint::Angular(c, -kPi / 2,
               {{0.0f, t.accent}, {1.0f, t.accent.RotateHue(60)}}), 6.0f + 2.0f * hover_);
    }
};

auto* ring = root->Add<ProgressRing>();
ring->SetValue(0.7f);
```

If you don't want to subclass, a callback is enough: `widget->onPaint = [](DrawList& dl, const Rect& r) { ... };`.
To make a custom widget recognisable at run time without RTTI, declare `IDEX_WIDGET_TYPE(ProgressRing, ui::Widget)`
in its public section; `ui::WidgetCast<ProgressRing>(w)` and `root->FindById<ProgressRing>("id")` then work with `/GR-`.
A rectangle's look, like a Figma frame, is described with `BoxStyle` (`widget->style` or `DrawBox(dl, rect, style)`).

## Embedding into an existing application (ImGui-style backends)

If your app or game already has a window and a D3D11 device (D3D12: see below), add ideX the same way you
would add Dear ImGui. The full program is in [`examples/dropin_dx11/main.cpp`](examples/dropin_dx11/main.cpp).

```cpp
#include <ideX/ideX.h>
#include <ideX/impl/ideX_impl_win32.h>
#include <ideX/impl/ideX_impl_dx11.h>

// Setup
ideX::CreateContext();
ideX::ImplWin32_Init(hwnd);
ideX::ImplDX11_Init(device, deviceContext);
ideX::GetRoot()->Add<ideX::ui::Button>("Hello");   // build the retained UI once

// WndProc: let ideX see every message first
if (ideX::ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;

// Every frame
ideX::ImplDX11_NewFrame();
ideX::ImplWin32_NewFrame();
ideX::NewFrame();
// ... optional immediate drawing: ideX::GetForegroundDrawList().FillRect(...);
ideX::Render();
// ... your own rendering ...
ideX::ImplDX11_RenderDrawData(ideX::GetDrawData());   // into the bound render target, on top

// Shutdown
ideX::ImplDX11_Shutdown();
ideX::ImplWin32_Shutdown();
ideX::DestroyContext();
```

- `ideX::GetIO().wantCaptureMouse` / `wantCaptureKeyboard` tell your app when the UI is using the input.
- The host's D3D11 pipeline state is saved and restored around ideX rendering.
- Background blur blurs the host's scene, so "glass" menus work on top of a game.
- Images: `ideX::ImplDX11_CreateTexture(w, h, rgba)` (straight alpha in; stored premultiplied with mipmaps, so
  scaled images have no dark fringes and no shimmer) or `ImplDX11_WrapTexture(srv, w, h, premultiplied)` for your
  own textures.
- Device loss (TDR, driver update, GPU switch): when `Present` returns `DXGI_ERROR_DEVICE_REMOVED` / `_RESET`
  or `ideX::ImplDX11_IsDeviceLost()` is true, call `ideX::ImplDX11_InvalidateDeviceObjects()`, recreate your
  device and swap chain, then `ideX::ImplDX11_CreateDeviceObjects(newDevice, newContext)`. The UI and textures
  made with `ImplDX11_CreateTexture` survive; wrapped views are yours, wrap the new ones again.
  `dropin_dx11 --simulate-device-loss 60` shows the sequence. `ideX::Application` does all of this by itself.

### Direct3D 12

With a D3D12 renderer the setup is the same, with `ideX_impl_dx12.h` instead (full program:
[`examples/dropin_dx12/main.cpp`](examples/dropin_dx12/main.cpp)). ideX records into your command list,
on top of what you have recorded into the back buffer:

```cpp
#include <ideX/impl/ideX_impl_dx12.h>

// Setup: frames in flight and the format of your back-buffer views, as for ImGui's DX12 backend. The queue
// is optional; with it ideX fences its own per-frame memory instead of relying on your frame fences.
ideX::ImplDX12_Init(device, kFramesInFlight, DXGI_FORMAT_R8G8B8A8_UNORM, commandQueue);

// Every frame, after waiting for the frame context's fence as usual
ideX::ImplDX12_NewFrame();
ideX::ImplWin32_NewFrame();
ideX::NewFrame();
ideX::Render();
// ... reset your allocator / command list, PRESENT -> RENDER_TARGET barrier, your own rendering ...
ideX::ImplDX12_RenderDrawData(ideX::GetDrawData(), commandList, backBuffer);   // back buffer in RENDER_TARGET
// ... RENDER_TARGET -> PRESENT barrier, Close, ExecuteCommandLists, Present ...
```

- `ImplDX12_RenderDrawData` leaves its root signature, pipeline state, descriptor heap, viewport and render
  target bound: set your own again if you record more after it. The back buffer is left in the state you
  pass (`RENDER_TARGET` by default).
- Texture uploads (font atlas, `ImplDX12_CreateTexture` images) are recorded at the start of the next
  `ImplDX12_RenderDrawData` into the same command list: no extra queue or command list.
- Descriptors: by default ideX uses shader-visible heaps of its own. If your app must keep its own heap bound,
  give ideX a range of it with `ImplDX12_InitInfo::srvDescriptorHeap / srvDescriptorFirst / srvDescriptorCount`
  (`dropin_dx12 --host-heap`).
- Device loss works as with D3D11: `ImplDX12_InvalidateDeviceObjects()`, recreate the device, queue and swap
  chain, `ImplDX12_CreateDeviceObjects(newDevice, newQueue)`.

For full control you can also use the lower-level pieces directly: `ideX::ui::Context`,
`ideX::Renderer` and `ideX::dx11::Backend` / `ideX::dx12::Backend` (see `src/impl/` for how the backends
combine them).

## Layout

```
include/ideX/
  core/        Math (Vec2, Rect, Transform2D, ...), Color, Input
  render/      DrawList, Paint, Path, Font, Renderer, RenderBackend (the backend contract)
  anim/        Easing, Spring, Animated, Tween, Keyframes, Timeline
  ui/          Widget, Layout, Context, Theme, Style (BoxStyle), widgets/*
  backends/    dx11/  (Backend, SwapChain), dx12/ (Backend)
  platform/    win32/ (window, input, DPI, fonts), glfw/ (optional host adapter)
  impl/        ImGui-style backends: ideX_impl_win32.h, ideX_impl_dx11.h, ideX_impl_dx12.h
  app/         Application: window + device + renderer + UI in one object
  Integration.h  CreateContext / NewFrame / Render / GetDrawData / GetIO
src/           implementation; HLSL shaders in src/backends/dx11/shaders, shared by DX11 and DX12 (CMake
               recompiles them with the Windows SDK's fxc.exe into the committed .inl files when a .hlsl
               changes)
  ideX*.cpp, ideX_freetype.c   drop-in build files (one per module, ideX_harfbuzz.cpp = HarfBuzz)
third_party/   freetype (subset), harfbuzz (amalgamation), earcut, nanosvg, with their licenses
examples/      demo, backend_test, dropin_dx11, dropin_dx12
tests/         render, anim (+ ui)
```

## Status and limitations

The project is at an early stage, and the API may still change. Known limitations:

- Text: bidi follows UAX #9 without explicit embeddings / isolates (LRE, RLI, ... are ignored) and
  without bracket pairing; bidi classes come from a compact table (exact for Latin, Cyrillic, Greek,
  Hebrew, Arabic, digits and common punctuation). Color glyphs support COLR v0 layers only (no COLR v1
  gradients, no CBDT / sbix bitmaps). Line breaking is at spaces (no UAX #14, no hyphenation).
- No ClearType / subpixel anti-aliasing: text is grayscale. Subpixel AA needs the background color at
  rasterization time, breaks under transforms, layers, blur and translucent surfaces (all common in
  ideX), and ties glyphs to the monitor's pixel layout; grayscale with subpixel positioning is what GPU
  UI toolkits generally use.
- Threading: ideX is single-threaded. Use contexts, widgets, fonts, DrawLists and Renderers from one thread.
- The ImGui-style backends (`ImplWin32` / `ImplDX11` / `ImplDX12`) drive one window. For several windows use one
  `ui::Context` and one `Renderer` per window (they share the glyph atlas).
- Images are decoded with WIC, which exists only on Windows (other platforms will need their own decoder;
  `ImageData::FromPixels` works everywhere). Animated GIFs show their first frame; ICC color profiles are
  ignored (pixels are taken as sRGB).
- Drag and drop: dragging out of ideX into other applications (OLE drag source) is not implemented, and drags
  are started with the mouse only (no keyboard drag and drop yet).
- SVG: `<text>`, `<image>`, `<use>`/`<symbol>`, clipPath, mask, filters, patterns and markers are not supported, nor gradient `spreadMethod` reflect/repeat and radial focus (`fx`/`fy`). Group opacity is applied per shape, and gradients with more than 8 stops are reduced to 8.
