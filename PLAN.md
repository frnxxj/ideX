# ideX: план разработки ядра (3 потока)

Фреймворк рендера и UI. Первый этап: DirectX 11 + Win32, с архитектурой под другие бэкенды и платформы.
Работа разбита на **три независимых потока** (A, B, C). У каждого свои файлы, поэтому их можно вести
параллельно: разными людьми, разными сессиями или в разных ветках. Потоки связаны только **контрактами**
(раздел 3). Контракты меняются только по договорённости всех трёх потоков.

---

## 1. Принятые решения

| Тема | Решение |
|---|---|
| Язык / сборка | C++20, CMake ≥ 3.24 (на машине 4.4), MSVC 17.14 (VS Build Tools 2022) |
| Зависимости | CMake FetchContent: FreeType 2.13.3, earcut.hpp 2.2.4 |
| Первые бэкенды | Direct3D 11 + Win32. Позже DX12 / Vulkan / OpenGL / Linux / macOS |
| Режимы DX11 | Своё окно, девайс и swapchain **или** встраивание в чужой `ID3D11Device` (оверлей) |
| Модель UI | Retained-дерево, классический OOP: `parent->Add<Button>("OK")`, `btn->onClick = ...` |
| Текст | FreeType + общий R8-атлас, субпиксельное позиционирование по X (4 позиции) |
| Рисование | `DrawList`: SDF-примитивы (rect/ellipse/arc/line/shadow) + тесселяция путей с AA-краем |
| Эффекты | Background blur (Dual Kawase), layer blur, drop/inner shadow, noise, blend modes, градиенты |
| Анимации | Аналитические пружины, easing / cubic-bezier, tween, keyframes, timeline, `Animated<T>` |
| Namespace | `ideX` |

## 2. Что уже сделано

Готово и собирается (Debug, MSVC, `/W4` без предупреждений):

- `CMakeLists.txt`, `cmake/Dependencies.cmake`, `cmake/EmbedFiles.cmake`. Исходники подключаются через glob, поэтому новые `.cpp` правки CMake не требуют.
- `include/ideX/core/`: `Base.h`, `Math.h` (Vec2, Rect, EdgeInsets, CornerRadii, Transform2D), `Color.h` (+ `src/core/Color.cpp`), `Input.h` (+ `src/core/Utf8.cpp`).
  - Цвет: `Color` (float RGBA) и отдельные структуры `RGBA8`, `HSV`, `HSL`, `Oklab`, `Oklch` с неявной конвертацией в `Color`. Также `Color::Hex(0xRRGGBB)`, `Color::Hex("#rrggbbaa")`, литералы `_rgb` / `_rgba` / `_hex`, `Color::Mix(a, b, t, ColorSpace)`, Lighten/Darken/RotateHue/контраст.
- `include/ideX/render/`: `Paint.h` (+ cpp), `Path.h` (+ cpp), `RenderBackend.h` (**контракт**), `Font.h` (публичный API).
- `src/render/FontSystem.h`: внутренний заголовок атласа (реализации пока нет).
- `src/core/HeaderCheck.cpp`: компилирует все публичные заголовки и проверяет API цвета через `static_assert`. Это общий файл, потоки его не правят, чтобы не ловить конфликты при слиянии. Свои новые заголовки каждый поток проверяет в своих `.cpp`.
- CMake подключает `examples/<name>`, `tests/` и `Application_Win32_DX11.cpp`, только если они существуют.

> **Шаг 0 выполнен:** сборка проходит, первый коммит сделан. От него ветвятся все три потока.
>
> **Потоки A, B и C завершены и слиты в `main`.** Сборка Debug/Release без предупреждений, тесты `ideX_render_tests`, `ideX_anim_tests` и `ideX_ui_tests` проходят. Запуск: `examples/demo` (витрина UI) и `examples/backend_test` (все примитивы и эффекты, ключ `--screenshot`).

---

## 3. Контракты между потоками

### 3.1 `include/ideX/render/RenderBackend.h`: A → B (уже написан, заморожен)

Поток A заполняет `RenderFrame`, поток B его исполняет. Семантика полей:

**Системы координат**
- DIP: логические пиксели UI. Device px = DIP × `pixelScale`.
- `DrawVertex.pos`: позиция **после** трансформа DrawList, в DIP. VS переводит её в clip space через `pixelScale` и `targetWidth/Height`. Ось Y направлена вниз.
- `DrawVertex.local`: позиция **до** трансформа относительно `prim.shape.xy`. Для `Mesh` и `Glyph` `shape.xy = 0`, и `local` равен пользовательской координате.
- Позиция для заливки: `paintPos = prim.shape.xy + local`.
- Углы в радианах: 0 = +X, положительные идут **по часовой** на экране.
- AA всегда считается в шейдере через `fwidth()` от SDF. Для `Mesh` край уже сглажен альфой вершинного цвета.

**Цвет и смешивание**
- На входе альфа прямая (straight), это `GpuPrim.color` и `DrawVertex.color` (RGBA8, байт 0 = R).
- PS выдаёт **premultiplied** цвет. Blend: `ONE, INV_SRC_ALPHA`.
- Итог: `paint(paintPos) * vertexColor`, альфа умножается на coverage × clipCoverage. Затем добавляется noise (`params.w`), если он больше 0.
- Математика в sRGB-пространстве (как в Figma), target UNORM без `_SRGB`.

**`GpuPrim`** (176 байт, StructuredBuffer)

| Поле | Значение |
|---|---|
| `shape` | center.xy (user space), halfSize.xy |
| `radii` | RoundRect/Image/Backdrop/Noise/Shadow: углы tl,tr,br,bl. Arc: radius, thickness, start, sweep. Line: a.xy, b.xy (относительно center) |
| `params` | x: толщина обводки (0 = заливка); y: смещение обводки (Inside = +w/2, Center = 0, Outside = −w/2); z: sigma размытия (тени); w: сила noise |
| `clip` | прямоугольник клипа в device px: min.xy, max.xy |
| `clipParams` | x: радиус скругления клипа (px); y: spread тени; z: масштаб noise; w: seed noise |
| `color` | цвет заливки или tint для градиента |
| `paintX/paintY` | строки аффинной матрицы `paintPos → пространство градиента` (a,c,tx / b,d,ty). `paintX.w` = сила дизеринга, `paintY.w` = v-координата строки в LUT |
| `extra/extraRadii` | Shadow: второй прямоугольник (drop: исходная фигура для knockout; inner: сдвинутый прямоугольник тени) |
| `info` | x: `PrimType \| flags << 8`; y: `PaintType`; z: индекс градиента (Renderer переводит его в строку LUT); w: резерв |

Вычисление градиента в PS, где `g = (dot(paintX.xyz, (p,1)), dot(paintY.xyz, (p,1)))`:
- Linear: `t = g.x`
- Radial: `t = length(g)`
- Angular: `t = frac(atan2(g.y, g.x) / 2π)`
- Diamond: `t = |g.x| + |g.y|`

Затем `lut.SampleLevel(float2(t·255/256 + 0.5/256, paintY.w))`.

**Текстуры**
- Font atlas: R8, 2048², сэмплится `.r`. Если `DrawCmd.texture == nullptr`, это атлас.
- Gradient LUT: RGBA8 256×256, одна строка на градиент, прямая альфа.
- Image: RGBA8 с прямой альфой.

**Команды**
- `Draw`: индексированные треугольники.
- `Backdrop`: скопировать регион `rect` (device px) текущего таргета, размыть на `blurRadius` px и привязать результат как backdrop-текстуру для следующих `Backdrop`-примитивов.
- `PushLayer`: начать рисовать в offscreen-слой (очищенный прозрачным).
- `PopLayer`: применить `layer.blur`, затем наложить слой на родителя с `layer.opacity` и `layer.blend`.

### 3.2 `include/ideX/render/DrawList.h`: A → C

**Поток A публикует этот заголовок первым делом**, до реализации, чтобы поток C мог писать виджеты. Минимальный API:

```cpp
class DrawList {
public:
    void Reset(float pixelScale = 1.0f);
    // состояние
    void PushClipRect(const Rect& r, float radius = 0, bool intersect = true); void PopClipRect();
    bool IsVisible(const Rect& r) const;
    void PushTransform(const Transform2D& t); void PopTransform();
    void PushOpacity(float a); void PopOpacity();
    void PushLayer(const LayerDesc& d); void PopLayer();
    // фигуры
    void FillRect(const Rect& r, const Paint& p, const CornerRadii& radii = {});
    void FillRect4(const Rect& r, Color tl, Color tr, Color br, Color bl, const CornerRadii& radii = {});
    void StrokeRect(const Rect& r, const Paint& p, float width, const CornerRadii& radii = {}, StrokeAlign a = StrokeAlign::Inside);
    void FillCircle(Vec2 c, float r, const Paint& p);   void StrokeCircle(Vec2 c, float r, const Paint& p, float width);
    void FillEllipse(Vec2 c, Vec2 r, const Paint& p);   void StrokeEllipse(Vec2 c, Vec2 r, const Paint& p, float width);
    void Line(Vec2 a, Vec2 b, const Paint& p, float width = 1, LineCap cap = LineCap::Round);
    void Arc(Vec2 c, float radius, float start, float sweep, const Paint& p, float width, LineCap cap = LineCap::Round);
    void Polyline(std::span<const Vec2> pts, const Paint& p, const StrokeStyle& s, bool closed = false);
    void FillPolygon(std::span<const Vec2> pts, const Paint& p);          // вогнутые тоже
    void Bezier(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, const Paint& p, const StrokeStyle& s);
    void FillPath(const Path& path, const Paint& p);
    void StrokePath(const Path& path, const Paint& p, const StrokeStyle& s);
    // эффекты
    void Shadow(const Rect& shape, const CornerRadii& radii, const ShadowDesc& s);  // drop/inner
    void BackdropBlur(const Rect& r, float radius, const CornerRadii& radii = {});
    void Noise(const Rect& r, const NoiseDesc& n, const CornerRadii& radii = {});
    // картинки и текст
    void Image(ITexture* tex, const Rect& dst, const Rect& uv = {0,0,1,1}, Color tint = Colors::White, const CornerRadii& radii = {});
    void Text(const FontPtr& font, float size, Vec2 topLeft, std::string_view text, const Paint& p);
    void Text(const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& p, const TextOptions& o);
    // данные для Renderer
    const std::vector<DrawVertex>& Vertices() const; /* Indices, Prims, Cmds, Gradients */
};
struct ShadowDesc  { Vec2 offset; float blur = 8; float spread = 0; Color color = Color::Black(0.25f); bool inset = false; bool knockout = true; };
struct NoiseDesc   { float opacity = 0.05f; float scale = 1; bool colored = false; float seed = 0; };
struct TextOptions { TextAlign align = TextAlign::Left; TextVAlign valign = TextVAlign::Top; bool wrap = false; bool ellipsis = false; };
```

Расширять API можно, но имена и сигнатуры выше не меняются.

### 3.3 `ui::Context`: C → B (для `Application`)

Поток B пишет `Application` и Win32-ввод против этого интерфейса, поток C его реализует (`include/ideX/ui/Context.h`):

```cpp
class Context {
public:
    Context();
    Widget* Root();
    void SetPlatformServices(IPlatformServices* services);   // курсор, буфер обмена, время
    void SetViewport(Vec2 sizeDip, float pixelScale);
    // ввод (позиции в DIP)
    void OnMouseMove(Vec2 pos);  void OnMouseLeave();
    void OnMouseButton(MouseButton b, bool down, Vec2 pos, KeyMods mods, int clickCount = 1);
    void OnMouseWheel(Vec2 delta, Vec2 pos);
    void OnKey(Key key, bool down, bool repeat, KeyMods mods);
    void OnTextInput(u32 codepoint);
    void OnFocusLost();
    // кадр
    void Update(float dt);                 // анимации, OnUpdate, layout
    const DrawList& Render();              // записывает весь UI в DrawList
    bool NeedsRedraw() const;              // ввод, анимации или Invalidate()
    DrawList& BackgroundDrawList();        // immediate-рисование под UI
    DrawList& ForegroundDrawList();        // и поверх UI
};
```

Пока поток C не готов, B использует заглушку с этим же интерфейсом в своём демо или тесте.

---

## 4. Поток A: ядро рендера (CPU-сторона)

**Владеет файлами:** `include/ideX/render/*`, `src/render/*`.

| # | Задача | Готово, когда |
|---|---|---|
| A0 | ✅ Сделано в `main`: `DrawList.h` по контракту 3.2. Приватные поля поток A может менять свободно | Заголовок компилируется, поток C может на него ссылаться |
| A1 | `Font.cpp` + `FontSystem`: загрузка через FreeType, кеши codepoint→glyph и advance (em), kerning, метрики, shelf-упаковщик атласа 2048², субпиксель ¼ px, fallback-цепочка, `BreakLines` / `Measure` / `CaretOffset` / `HitTest`, `Font::SetDefault` | Измерение строки совпадает с суммой advance, кириллица работает, атлас сбрасывается при переполнении |
| A2 | Тесселятор (`src/render/Tessellator.*`): обводка polyline со стыками miter/round/bevel и капами butt/round/square, AA-край в 1 device px, тонкие линии (< 1 px) через альфу, dash, trim; заливка convex (fan) и concave/holes (earcut + классификация контуров + AA-край) | Нет щелей и двойного наложения на полупрозрачной обводке |
| A3 | `DrawList.cpp`: стеки clip/transform/opacity/layer, сборка `GpuPrim`, разрешение Paint (relative-координаты → матрица градиента), SDF-квады с запасом на AA и тень, текст с пиксельным снапом, батчинг `DrawCmd` по текстуре, `IsVisible` для каллинга | Все методы 3.2 реализованы |
| A4 | `Renderer` (`include/ideX/render/Renderer.h`): склейка нескольких DrawList (сдвиг индексов вершин и примитивов), LUT градиентов 256×256 с кешем по хешу и LRU, интерполяция стопов в нужном `ColorSpace` (premultiplied), создание и дозагрузка атласа через `IRenderBackend`, формирование `RenderFrame` | `Renderer::Render(lists, targetW, targetH, scale, clear)` вызывает `backend.Execute` |
| A5 | Юнит-тесты без GPU (`tests/render/`, свой `CMakeLists.txt`): Color-конверсии туда-обратно, Path::Flatten, тесселяция (число треугольников, отсутствие NaN), BreakLines | Тесты проходят через `ctest` |

## 5. Поток B: DX11-бэкенд, Win32-платформа, приложение

**Владеет файлами:** `include/ideX/backends/dx11/*`, `src/backends/dx11/**` (включая `shaders/*.hlsl`), `include/ideX/platform/win32/*`, `src/platform/win32/*`, `include/ideX/app/*`, `src/app/*`.

| # | Задача | Готово, когда |
|---|---|---|
| B1 | `shaders/ui.hlsl`: VS + uber-PS по контракту 3.1. SDF rounded rect с разными углами, эллипс, arc (round/butt caps), line, тень гауссом для скруглённого прямоугольника (метод Evan Wallace, drop и inner с knockout), glyph с лёгкой гамма-коррекцией, image, backdrop, noise (hash, mono/color), 4 типа градиентов + дизеринг, клип со скруглением | Компилируется `fxc /T ps_5_0` без ошибок |
| B2 | `shaders/blur.hlsl`, `shaders/composite.hlsl`: Dual Kawase down/up с клампом UV к региону; композит слоя с opacity и всеми `BlendMode` (Normal/Multiply/Screen/Add аппаратно, остальные через копию родителя) | Компилируются |
| B3 | `dx11::Backend : IRenderBackend`: текстуры R8/RGBA8, динамические VB/IB/StructuredBuffer с ростом, рантайм-компиляция встроенных шейдеров (`D3DCompile`), исполнение `DrawCmd`, пул RT для слоёв, цепочка blur (уровни = log2 радиуса, плавный offset), копия региона таргета для backdrop (typeless → UNORM SRV) | Кадр рендерится в любой RTV |
| B4 | Встраиваемый режим: `Backend(device, context)` + `SetRenderTarget(rtv, w, h)`, бэкап и восстановление всего состояния D3D11, как в `imgui_impl_dx11` | Рисует поверх чужого кадра и не ломает состояние хоста |
| B5 | `dx11::SwapChain`: flip-model (`FLIP_DISCARD`), `FRAME_LATENCY_WAITABLE_OBJECT`, resize, vsync on/off | Окно без тиринга, задержка ≤ 1 кадр |
| B6 | Win32 (`platform/win32`): окно, Per-Monitor DPI v2 (`WM_DPICHANGED`), перевод сообщений в вызовы `Context` (3.3), `IPlatformServices` (курсоры, буфер обмена UTF-8, QPC-время), рендер во время modal resize, `win32::HandleMessage(ctx, hwnd, msg, wp, lp)` для встраивания, загрузка системных шрифтов (Segoe UI + Segoe Fluent Icons как fallback) | Ввод, DPI и ресайз работают без мерцания |
| B7 | `Application` (`src/app/Application_Win32_DX11.cpp`): `AppDesc` → окно + девайс + swapchain + Renderer + Context; цикл с перерисовкой по требованию (`MsgWaitForMultipleObjects`, пока `NeedsRedraw()` ложно), dt по QPC с clamp, колбэки `onUpdate` / `onDraw` | Пустое приложение не грузит CPU и GPU в простое, анимации идут плавно |
| B8 | Тестовая сцена бэкенда (`examples/backend_test`): DrawList рисует все примитивы, эффекты и слои без UI | Визуально всё совпадает с ожидаемым |

## 6. Поток C: анимации и UI

**Владеет файлами:** `include/ideX/anim/*`, `src/anim/*`, `include/ideX/ui/**`, `src/ui/**`, `examples/demo/*`, `include/ideX/ideX.h`.

| # | Задача | Готово, когда |
|---|---|---|
| C1 | Анимации (не зависят от рендера, можно начинать сразу): `Easing` (все пресеты in/out/inOut, `Bezier(x1,y1,x2,y2)`, `Steps`), `Spring` (аналитическое решение для under/critical/over-damped; пресеты Gentle/Snappy/Bouncy/Stiff; `FromResponse(response, dampingRatio)`), `AnimTraits<T>` для float/Vec2/Color/Rect/CornerRadii/EdgeInsets, `Animator` (интрузивный список, без аллокаций в Tick), `Animated<T>` (Set/Snap/Value, переходы spring или tween, сохранение скорости при смене цели), `Tween<T>` (delay/repeat/yoyo/onComplete), `Keyframes<T>`, `Timeline` (последовательно/параллельно/метки/скорость) | Юнит-тесты: пружина сходится, ретаргет без скачков, dt=0.1 стабилен |
| C2 | `Widget`: дерево (`Add<T>`, удаление отложенное, после диспатча), `layout` и стиль как публичные поля, состояния hovered/pressed/focused/enabled, виртуальные `OnUpdate/OnPaint/OnPaintOverlay/OnMeasure/OnArrange/On*Mouse*/OnKey*/OnTextInput`, колбэк `onPaint`, визуальные `opacity/renderScale/renderOffset`, `animations` (tween'ы, привязанные к виджету и отменяемые при удалении) | Свой виджет пишется наследованием или через колбэк |
| C3 | Layout: `Length` (Auto/Px/Fill(weight)/Percent), min/max, padding/margin/gap, режимы Row/Column/Stack/Absolute, justify (Start/Center/End/SpaceBetween/Around/Evenly), align (Start/Center/End/Stretch), alignSelf. Пересчёт каждый кадр | Вложенные row/column ведут себя как flexbox |
| C4 | `Context` по контракту 3.3: hit-test (с клипом), захват мыши, hover-цепочка, всплытие событий, фокус и Tab-навигация, слой оверлеев (popup, закрытие кликом снаружи), тултипы с задержкой и fade, `NeedsRedraw` | Ввод корректен на вложенных и перекрытых виджетах |
| C5 | `Theme` (Dark/Light, акцент, радиусы, шрифты, пресеты пружин) и `BoxStyle` + `DrawBox(dl, rect, style)`: заливки, обводка с выравниванием, несколько теней, backdrop blur, noise, opacity. Это «Frame» как в Figma | Панель «стекло» собирается одним `BoxStyle` |
| C6 | Виджеты: Panel, Label, Button (варианты Primary/Secondary/Ghost), Checkbox (галочка рисуется trim-анимацией), Toggle, Slider, ProgressBar, Spinner (arc), TextBox (каретка, выделение, буфер обмена, горизонтальный скролл), ScrollView (пружинный скролл, скрывающийся скроллбар), ComboBox (popup с анимацией открытия), Tabs (скользящий индикатор), Window (перетаскиваемое окно, z-order), Image, Separator, Tooltip | Каждый виджет анимирован и следует теме |
| C7 | `examples/demo`: витрина с вкладками Widgets / DrawList / Effects / Animations, живой FPS и время кадра | Демо запускается через `Application` |

---

## 7. Порядок и синхронизация

```
Шаг 0: сборка того, что есть, и первый коммит
   │
   ├── A0 DrawList.h ──► (разблокирует C2–C6)
   │
   ├── Поток A: A1 → A2 → A3 → A4 → A5
   ├── Поток B: B1 → B2 → B3 → B5 → B6 → B4 → B7 → B8   (против контракта 3.1, без зависимости от A)
   └── Поток C: C1 → C2 → C3 → C5 → C4 → C6              (против заголовка DrawList.h)

Интеграция 1: A4 + B3 → B8 (backend_test показывает реальные примитивы)
Интеграция 2: + C4 + B7 → C7 (полное демо)
```

- **Ветки:** `track/a-render`, `track/b-dx11`, `track/c-ui`. Файлы потоков не пересекаются, поэтому слияние идёт без конфликтов.
- **Общие файлы:** `CMakeLists.txt`, `cmake/*`, `tests/CMakeLists.txt`, `src/core/HeaderCheck.cpp`. Правит их только тот, кто сводит ветки. Новые `.cpp` подхватываются glob'ом автоматически, примеры (`examples/demo`, `examples/backend_test`) и папки тестов (`tests/<имя>/CMakeLists.txt`) тоже подключаются сами. `Application_Win32_DX11.cpp` собирается только при наличии `include/ideX/ui/Context.h`, то есть после слияния B и C.
- **Изменение контракта** (`RenderBackend.h`, `DrawList.h`, интерфейс `Context`): отдельный маленький коммит в общую ветку плюс уведомление двух других потоков.
- **Проверка перед слиянием:** `cmake --build build --config Release` без предупреждений `/W4` в своих файлах, тесты потока проходят.

## 8. Производительность (общие требования)

- UI из ~1000 виджетов: CPU-кадр < 1 мс, обычно 1–3 draw call'а (клип в шейдере, а не через scissor).
- Ноль аллокаций в стабильном кадре: векторы DrawList и Renderer переиспользуются, анимации не аллоцируют в Tick.
- В простое приложение ничего не рендерит. Анимации идут на vsync через waitable swapchain.
- Blur: Dual Kawase на понижающейся цепочке, стоимость почти не зависит от радиуса.
