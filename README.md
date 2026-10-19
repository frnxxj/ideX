# ideX

Фреймворк для 2D-рендера и UI на C++20. По удобству похож на Dear ImGui, но гибче: дерево виджетов
retained, рисование на уровне Figma (градиенты, размытие фона, тени, noise, произвольные пути)
и движок плавных анимаций.

Первая связка — **Direct3D 11 + Win32**. Ядро от платформы не зависит: рендер описан
контрактом `IRenderBackend`, поэтому DX12, Vulkan, OpenGL, Linux и macOS добавляются как новые
бэкенды, а код UI менять не нужно.

![backend_test: примитивы, градиенты, тени, текст, noise, backdrop blur и режимы наложения](docs/images/backend_test.png)

## Возможности

- **DrawList.** Прямоугольники с разным радиусом каждого угла, эллипсы, дуги, линии, полилинии, кривые Безье и пути (выпуклые, вогнутые, с дырками). Обводки со стыками miter/round/bevel, концами butt/round/square, пунктиром и trim. Простые фигуры сглаживаются аналитически через SDF в шейдере.
- **Заливки как в Figma.** Сплошная и градиенты linear / radial / angular / diamond. Цвета градиента можно смешивать в sRGB, Linear, HSV, HSL, Oklab или Oklch.
- **Эффекты.** Background blur (Dual Kawase), drop и inner тени (гауссовы), noise, слои с opacity, blur и 17 режимами наложения, клипы со скруглением.
- **Цвета.** `Color` и отдельные структуры `RGBA8`, `HSV`, `HSL`, `Oklab`, `Oklch`, а также hex-литералы.
- **Текст.** FreeType, общий атлас глифов, субпиксельное позиционирование, перенос строк и многоточие, запасные шрифты. Кириллица поддерживается.
- **Анимации.** Пружины с аналитическим решением (стабильны при любом dt), easing и cubic-bezier, `Animated<T>`, `Tween`, `Keyframes`, `Timeline`.
- **UI.** Дерево виджетов, flex-layout, темы, тултипы, popup'ы, фокус и навигация по Tab. Виджеты: Panel, Label, Button, Checkbox, Toggle, Slider, ProgressBar, Spinner, TextBox, ScrollView, ComboBox, Tabs, Window, Image, Separator.
- **Два режима DX11.** Своё окно со своим девайсом или встраивание в чужой `ID3D11Device` поверх чужого кадра (оверлей). Во втором режиме состояние D3D11 сохраняется и восстанавливается.
- **Экономия ресурсов.** Пока ничего не меняется, кадры не рендерятся. Анимации идут на vsync через waitable swapchain.

## Сборка

Нужно: Windows 10/11, Visual Studio 2022 или Build Tools (MSVC 17.x), CMake ≥ 3.24, git.
FreeType и earcut CMake скачивает сам через FetchContent.

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```bash
cmake --build build --config Release
```

```bash
ctest --test-dir build -C Release
```

Примеры после сборки:

- `build/examples/demo/Release/ideX_demo.exe` — витрина виджетов, DrawList, эффектов и анимаций.
- `build/examples/backend_test/Release/backend_test.exe` — все примитивы и эффекты без UI. Ключ `--screenshot файл.png` сохраняет кадр в PNG.

Чтобы подключить ideX к своему проекту, добавьте его как подпапку (`add_subdirectory(ideX)`) и слинкуйте свою цель с `ideX`.

## Быстрый старт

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

    root->Add<Label>("Привет, ideX!", Label::Role::Title);

    auto* row = root->Add<Widget>();
    row->layout.Row().Gap(8.0f);
    auto* volume = row->Add<Slider>(0.0f, 100.0f, 40.0f);
    volume->layout.width = Length::Fill();
    auto* save = row->Add<Button>("Сохранить", ButtonVariant::Primary);
    save->onClick = [] { /* ... */ };

    root->Add<Toggle>("Тёмная тема", true);

    return app.Run();
}
```

## Рисование через DrawList

В DrawList можно рисовать тремя способами: в колбэке `app.onDraw` (слои под UI и над ним), в `onPaint`
любого виджета или в `OnPaint` своего виджета.

```cpp
app.onDraw = [](DrawList& bg, DrawList& fg) {
    Rect card{40, 40, 320, 180};

    // Тень, размытие фона, полупрозрачная заливка, зерно и обводка: «стекло».
    bg.Shadow(card, 16.0f, {.offset = {0, 12}, .blur = 32, .color = Color::Black(0.35f)});
    bg.BackdropBlur(card, 24.0f, 16.0f);
    bg.FillRect(card, Paint::Vertical(Color::White(0.12f), Color::White(0.04f)), 16.0f);
    bg.Noise(card, {.opacity = 0.03f}, 16.0f);
    bg.StrokeRect(card, Color::White(0.18f), 1.0f, 16.0f);

    // Градиенты: координаты в пикселях или relative (0..1 от фигуры).
    bg.FillCircle({480, 130}, 60, Paint::Angular({480, 130}, 0.0f,
        {{0.0f, Colors::Violet}, {0.5f, Colors::Sky}, {1.0f, Colors::Violet}}));

    // Дуга, полилиния и произвольный путь.
    fg.Arc({620, 130}, 40, -kPi / 2, kPi * 1.5f, Colors::Emerald, 6.0f);
    Vec2 pts[] = {{40, 300}, {120, 260}, {200, 320}, {280, 270}};
    fg.Polyline(pts, Colors::Amber, StrokeStyle(3.0f, LineCap::Round, LineJoin::Round));

    Path star;
    star.AddStar({400, 300}, 5, 50, 22);
    fg.FillPath(star, Paint::Radial({400, 300}, 50, Colors::Yellow, Colors::Orange));

    fg.Text(Font::Default(), 18.0f, {40, 360}, "Текст с градиентом",
            Paint::Horizontal(Colors::Sky, Colors::Fuchsia));
};
```

Состояние DrawList живёт на стеках: `PushClipRect`, `PushTransform`, `PushOpacity` и `PushLayer`.
`PushLayer` рендерит содержимое в отдельный слой, к которому затем применяются opacity, blur и blend mode.

## Цвета

Любой формат неявно превращается в `Color`, а `Color` — в `Paint`. Поэтому везде, где принимается цвет, можно
передать любой из них:

```cpp
using namespace ideX::literals;

dl.FillRect(r, Color(1.0f, 0.5f, 0.0f));           // float RGBA 0..1
dl.FillRect(r, RGBA8{255, 128, 0});                 // 8 бит на канал
dl.FillRect(r, HSV{30, 1.0f, 1.0f});                // тон в градусах
dl.FillRect(r, HSL{210, 0.8f, 0.6f, 0.5f});         // с альфой
dl.FillRect(r, Oklch{0.75f, 0.15f, 250});           // перцептивное пространство
dl.FillRect(r, Color::Hex(0xFF8000));
dl.FillRect(r, "#ff8000cc"_hex);
dl.FillRect(r, 0xFF8000_rgb);

Color c = Colors::Blue.Lighten(0.1f).RotateHue(20).WithAlpha(0.8f);
Color mid = Color::Mix(Colors::Red, Colors::Blue, 0.5f, ColorSpace::Oklab);
```

## Анимации

```cpp
// Значение, которое плавно догоняет свою цель. При смене цели посреди движения скорость сохраняется.
Animated<float> glow{0.0f, Spring::Snappy()};
glow = 1.0f;                                                  // пружина
glow.Set(0.0f, Transition(0.3f, Easing::Bezier(0.2f, 0.8f, 0.2f, 1.0f)));

// Разовый tween свойства виджета (отменится сам, если виджет удалят).
button->Animate(&button->opacity, 0.0f, 0.25f, Easing::OutCubic());

// Последовательности и параллельные анимации.
Timeline tl;
tl.Then(Tween<float>(0.0f, 1.0f, 0.3f).Bind(&a))
  .With(Tween<Color>(Colors::Red, Colors::Blue, 0.5f).Bind(&color))
  .Call([] { /* готово */ });
tl.Play();
```

Пресеты пружин: `Default`, `Gentle`, `Snappy`, `Bouncy`, `Stiff`, `Slow`. Их можно задать и через
`Spring::FromResponse(response, dampingRatio)`, как в SwiftUI.

## Свой виджет

```cpp
class ProgressRing : public ui::Widget {
public:
    ProgressRing() { layout.Size(Length::Px(64), Length::Px(64)); }

    void SetValue(float v) { value_ = v; }   // анимируется пружиной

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

Если наследоваться не хочется, хватит колбэка: `widget->onPaint = [](DrawList& dl, const Rect& r) { ... };`.
Внешний вид прямоугольника, как у фрейма в Figma, описывается через `BoxStyle` (`widget->style` или `DrawBox(dl, rect, style)`).

## Встраивание в существующее DX11-приложение (оверлей)

```cpp
#include <ideX/ideX.h>
#include <ideX/backends/dx11/DX11Backend.h>
#include <ideX/platform/win32/Win32Platform.h>
#include <ideX/render/Renderer.h>

ideX::dx11::Backend backend(device, deviceContext);   // состояние хоста сохраняется
ideX::Renderer renderer(backend);
ideX::ui::Context ui;
ideX::win32::PlatformServices platform(hwnd);  // курсор, буфер обмена, время
ui.SetPlatformServices(&platform);

// В WndProc хоста:
if (ideX::win32::HandleMessage(ui, hwnd, msg, wp, lp) && msg == WM_SETCURSOR) return TRUE;

// Каждый кадр, после того как хост отрисовал сцену:
ui.SetViewport({widthDip, heightDip}, dpiScale);
ui.Update(dt);
backend.SetRenderTarget(backBufferRtv, widthPx, heightPx);
const ideX::DrawList* lists[] = {&ui.BackgroundDrawList(), &ui.Render(), &ui.ForegroundDrawList()};
renderer.Render(lists, widthPx, heightPx, dpiScale);   // без очистки: рисуем поверх
```

Background blur в этом режиме размывает сцену хоста, так что «стеклянные» меню работают поверх игры.

## Структура

```
include/ideX/
  core/        Math (Vec2, Rect, Transform2D, ...), Color, Input
  render/      DrawList, Paint, Path, Font, Renderer, RenderBackend (контракт для бэкендов)
  anim/        Easing, Spring, Animated, Tween, Keyframes, Timeline
  ui/          Widget, Layout, Context, Theme, Style (BoxStyle), widgets/*
  backends/    dx11/  (Backend, SwapChain)
  platform/    win32/ (окно, ввод, DPI, шрифты)
  app/         Application: окно + девайс + рендер + UI одной строкой
src/           реализация, HLSL-шейдеры в src/backends/dx11/shaders
examples/      demo, backend_test
tests/         render, anim (+ ui)
```

## Состояние и ограничения

Проект в ранней стадии, API ещё может меняться. Известные ограничения:

- Kerning читается только из таблицы `kern`. У Segoe UI kerning в GPOS, поэтому без HarfBuzz он не применяется.
- Пути и вогнутые заливки пока выделяют память каждый кадр.
- Слои рендерятся в текстуры размером с весь таргет.
- Если у чужого таргета тип `_SRGB` (не typeless), цвета кодируются дважды.
- SVG пока не поддерживается, работа идёт.
