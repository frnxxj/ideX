# ideX

A C++20 framework for 2D rendering and UI. It is as convenient as Dear ImGui but more flexible: a
retained widget tree, Figma-level drawing (gradients, background blur, shadows, noise, arbitrary
paths) and an engine for smooth animations.

The first target is **Direct3D 11 + Win32**. The core is platform-independent: rendering goes
through the `IRenderBackend` contract, so DX12, Vulkan, OpenGL, Linux and macOS can be added as new
backends without touching UI code.

![backend_test: primitives, gradients, shadows, text, noise, backdrop blur and blend modes](docs/images/backend_test.png)

## Features

- **DrawList.** Rectangles with per-corner radii, ellipses, arcs, lines, polylines, Bezier curves and paths (convex, concave, with holes, non-zero or even-odd fill rule). Strokes with miter/round/bevel joins, butt/round/square caps, dashes and trimming. Basic shapes are anti-aliased analytically with SDFs in the shader.
- **Figma-style fills.** Solid, plus linear / radial / angular / diamond gradients. Gradient stops can blend in sRGB, Linear, HSV, HSL, Oklab or Oklch.
- **Effects.** Background blur (Dual Kawase), Gaussian drop and inner shadows, noise, layers with opacity, blur and 17 blend modes, rounded clips.
- **Colors.** `Color` plus separate `RGBA8`, `HSV`, `HSL`, `Oklab` and `Oklch` structs, and hex literals.
- **SVG.** Load SVG files and draw them through DrawList with cached meshes, fit modes and tinting; `SvgIcon` widget for themed icons.
- **Text.** FreeType, a shared glyph atlas, subpixel positioning, word wrapping and ellipsis, fallback fonts. Cyrillic and other non-Latin scripts work.
- **Animation.** Analytically solved springs (stable at any dt), easing and cubic-bezier curves, `Animated<T>`, `Tween`, `Keyframes`, `Timeline`.
- **UI.** Widget tree, flex layout, themes, tooltips, popups, focus and Tab navigation. Widgets: Panel, Label, Button, Checkbox, Toggle, Slider, ProgressBar, Spinner, TextBox, ScrollView, ComboBox, Tabs, Window, Image, SvgIcon, Separator.
- **Two DX11 modes.** A standalone window with its own device, or embedding into someone else's `ID3D11Device` on top of their frame (overlay). In embedded mode the D3D11 state is saved and restored.
- **Low resource use.** Nothing is rendered while nothing changes. Animations run on vsync through a waitable swap chain.

## Building

Requirements: Windows 10/11, Visual Studio 2022 or Build Tools (MSVC 17.x), CMake ≥ 3.24, git.
CMake downloads FreeType and earcut automatically through FetchContent.

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```bash
cmake --build build --config Release
```

```bash
ctest --test-dir build -C Release
```

Examples after the build:

- `build/examples/demo/Release/ideX_demo.exe`: a showcase of widgets, DrawList, effects, animations and SVG (`--tab 4` opens the SVG page).
- `build/examples/backend_test/Release/backend_test.exe`: every primitive and effect without UI. `--screenshot file.png` saves a frame as PNG.

To use ideX in your project, add it as a subdirectory (`add_subdirectory(ideX)`) and link your target against `ideX`.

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
A rectangle's look, like a Figma frame, is described with `BoxStyle` (`widget->style` or `DrawBox(dl, rect, style)`).

## Embedding into an existing DX11 application (overlay)

```cpp
#include <ideX/ideX.h>
#include <ideX/backends/dx11/DX11Backend.h>
#include <ideX/platform/win32/Win32Platform.h>
#include <ideX/render/Renderer.h>

ideX::dx11::Backend backend(device, deviceContext);   // host state is preserved
ideX::Renderer renderer(backend);
ideX::ui::Context ui;
ideX::win32::PlatformServices platform(hwnd);  // cursor, clipboard, time
ui.SetPlatformServices(&platform);

// In the host's WndProc:
if (ideX::win32::HandleMessage(ui, hwnd, msg, wp, lp) && msg == WM_SETCURSOR) return TRUE;

// Every frame, after the host has drawn its scene:
ui.SetViewport({widthDip, heightDip}, dpiScale);
ui.Update(dt);
backend.SetRenderTarget(backBufferRtv, widthPx, heightPx);
const ideX::DrawList* lists[] = {&ui.BackgroundDrawList(), &ui.Render(), &ui.ForegroundDrawList()};
renderer.Render(lists, widthPx, heightPx, dpiScale);   // no clear: draw on top
```

In this mode background blur blurs the host's scene, so "glass" menus work on top of a game.

## Layout

```
include/ideX/
  core/        Math (Vec2, Rect, Transform2D, ...), Color, Input
  render/      DrawList, Paint, Path, Font, Renderer, RenderBackend (the backend contract)
  anim/        Easing, Spring, Animated, Tween, Keyframes, Timeline
  ui/          Widget, Layout, Context, Theme, Style (BoxStyle), widgets/*
  backends/    dx11/  (Backend, SwapChain)
  platform/    win32/ (window, input, DPI, fonts)
  app/         Application: window + device + renderer + UI in one object
src/           implementation; HLSL shaders in src/backends/dx11/shaders
examples/      demo, backend_test
tests/         render, anim (+ ui)
```

## Status and limitations

The project is at an early stage, and the API may still change. Known limitations:

- Kerning is read only from the `kern` table. Segoe UI keeps its kerning in GPOS, so without HarfBuzz it is not applied.
- Paths and concave fills still allocate memory every frame.
- Layers are rendered into textures the size of the whole render target.
- If the host's render target is typed `_SRGB` (not typeless), colors get encoded twice.
- SVG: `<text>`, `<image>`, `<use>`/`<symbol>`, clipPath, mask, filters, patterns and markers are not supported, nor gradient `spreadMethod` reflect/repeat and radial focus (`fx`/`fy`). Group opacity is applied per shape, and gradients with more than 8 stops are reduced to 8.
