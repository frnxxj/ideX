# Figma to ideX

Give an agent the frame link or an export, the target screen in the host, and
any behavior the design does not show. The [project skill](../.agents/skills/idex-ui/SKILL.md)
also covers building from a brief. Example request in Russian:

> $idex-ui Перенеси выбранный фрейм Figma в меню настроек ideX.
> Сохрани Auto Layout, сделай переключатели и ползунки рабочими.
> Проверь размеры по ID слоёв, управление с клавиатуры и покажи PNG.
> Отдельно укажи, какие элементы пришлось приблизить.

## Preview

Try the [sound settings fixture](../tools/figma/audio.json) from the repository root.
It is an original example with local state. Node.js 18+ runs the optional
generator and tests. No npm install, Figma account or network is needed for the sample.
The [normal ideX build](../README.md#building-the-examples-and-tests) is unchanged.

```powershell
cmake -S . -B build/figma -G "Visual Studio 17 2022" -A x64 "-DIDEX_FIGMA_INPUT=tools/figma/audio.json"
cmake --build build/figma --config Release --target ideX_figma --parallel
$preview = "build/figma/tools/figma/Release/ideX_figma.exe"
& $preview --check
& $preview --screenshot build/figma/render.png
& $preview
```

Moving the slider updates the percentage. Change the toggles, then activate Reset
by mouse or keyboard. [preview.cpp](../tools/figma/preview.cpp) wires the example's
IDs to callbacks only for this sample file. No system audio settings are changed.

For your frame, replace the quoted CMake argument with
`"-DIDEX_FIGMA_INPUT=out/frame.json"` and rebuild. Relative paths start at the
ideX root. The generated header lives at `build/figma/tools/figma/Frame.h`.
CMake tracks both input and generator changes. Clear the setting with
`cmake -S . -B build/figma -UIDEX_FIGMA_INPUT` to disable the tool.

For a headless build, use the same input without the VS generator and architecture
flags. With single-config generators run `build/figma/tools/figma/ideX_figma --check`.
Only Win32 + DX11 builds provide a window and PNG. Run the focused tests with
`ctest --test-dir build/figma -C Release -R ideX_figma --output-on-failure`.

## Getting one frame

- **MCP or REST.** Read the requested node and descendants. Keep the actual
  node, a `{ "document": node }` object, or a single-entry `nodes[id].document`
  response. Extract the JSON from any tool message wrapper. Check that the subtree
  is complete before generating. Save a separate 1× reference image when possible.
  The converter runs locally and never reads credentials or follows URLs.
- **Without MCP.** In Figma Desktop create a local development plugin for Figma
  Design. Keep its assigned manifest ID, use `"main": "code.js"` and
  `"documentAccess": "dynamic-page"`. Copy [export.js](../tools/figma/export.js)
  into its `code.js` as plain JavaScript. No build or separate HTML is needed.
  Select one frame and run the plugin. Save `frame.json` and `frame.png` from the
  dialog under `out/`. The plugin uses Figma's
  [JSON_REST_V1 export](https://developers.figma.com/docs/plugins/api/ExportSettings/)
  and [manifest settings](https://developers.figma.com/docs/plugins/manifest/).
  If PNG export fails, use the JSON and export the reference separately.
- **Screenshot or brief.** Work directly with the native builders below. Mark
  uncertain dimensions and fonts as estimates. A screenshot cannot establish
  layer IDs, hidden states or resize constraints.

Keep private exports, comparison renders and generated drafts in ignored `out/`
or `build/`. Preserve an unmodified copy of the source when annotating it.

## Mapping controls

Every visible node needs a unique string `id`, a `type` and a measured box.
Use the [REST fields](https://github.com/figma/rest-api-spec/blob/main/dist/api_types.ts)
`absoluteBoundingBox.{x,y,width,height}` in canvas space, or supply `x,y,width,height`
directly on each node in parent-local coordinates. Root coordinates default to zero.
Use `children` in source order and `characters` for text. For compact MCP data,
normalize measured fields to this shape. Do not invent missing children.

Add the following optional fields next to `document` or `nodes`. Keys in
`controlDefaults` match `INSTANCE.componentId`. Keys in `controls` match individual
node IDs and override defaults. This fragment illustrates the two maps.

```json
{
  "controlDefaults": {
    "9:1": { "type": "Toggle", "checked": false }
  },
  "controls": {
    "2:4": { "checked": true, "accessibleName": "Spatial audio" },
    "2:5": { "accessibleName": "Noise reduction" },
    "2:6": { "type": "ComboBox", "items": ["Speakers", "USB"], "selected": 1, "accessibleName": "Device" },
    "2:7": { "type": "Button", "text": "Apply", "variant": "primary" }
  }
}
```

Here `2:4` and `2:5` are instances of `9:1`. A mapping replaces the entire node
and its descendants with a themed control. Pick the actual interactive subtree
so external labels remain outside. Reconcile colors and sizes with the theme.
Set `enabled: false` for disabled variants. Supply `accessibleName` for unlabeled
controls. An unused individual mapping fails the import, which catches stale IDs.

| Native type | Input fields |
|---|---|
| `Button` | `text` and optional `variant` of `primary`, `secondary`, `ghost` or `danger` |
| `Toggle`, `Checkbox` | boolean `checked` and optional `text` |
| `Slider` | `value`, optional `min`, `max` and `step`. Default range 0–1 |
| `TextBox` | optional `text` and `placeholder` |
| `ComboBox` | string array `items` and zero-based `selected` |

To generate just the C++ builder, run `node tools/figma/convert.mjs out/frame.json out/Frame.h`.
Include it from a C++20 target linked to `ideX`, with UTF-8 source encoding.
Mount once below a dedicated parent. Keep callbacks in your host so regeneration
preserves them. For the audio fixture a binding looks like this:

```cpp
auto* frame = figma_ui::Build(app.Root());
auto* level = frame->FindById<ideX::ui::Slider>("3:3");
auto* readout = frame->FindById<ideX::ui::Label>("3:2");
if (level && readout) {
    level->onChange = [readout](float v) {
        readout->text = std::to_string(static_cast<int>(v)) + "%";
    };
}
```

The frame owns both controls here. If the readout can be removed separately,
resolve it again from a surviving owner or bind through the host's data model.
The generated `figma_ui` namespace is for one frame per draft. Extract named
builders before combining screens in an application.

## Placement rules

One design unit maps to one DIP. Let the host set the pixel scale. A 2× export
changes comparison pixels only. Use `absoluteBoundingBox` for sizing so shadows
and blur do not enlarge layout boxes.

| Design intent | ideX implementation |
|---|---|
| Horizontal or vertical Auto Layout | `layout.Row()` or `Column()`, `Gap(itemSpacing)`, `Padding(EdgeInsets(left, top, right, bottom))` |
| Main vs cross axis | `layout.justify` distributes free main-axis space. `layout.align` places children on the cross axis. Set `Align::Start` explicitly for MIN because the default is Stretch |
| Fixed, Hug, Fill | A DIP number, `Length::Auto()` or `Length::Fill()`. Main-axis Fill splits remaining room after gaps and fixed items. An Auto child can stretch on the cross axis |
| Freeform frame | `LayoutMode::Absolute`. For a single out-of-flow child use `layout.floating = true`. Its position is relative to the parent **content** origin |
| Layering | Later siblings paint above earlier ones. For aligned overlapping layers use `LayoutMode::Stack`. Use `hitTestVisible = false` on decoration and `hitTestChildren = false` for a decorative subtree |
| Clipping | `clipChildren` handles overflow. Corner radii alone do not request clipping. Check shadows and keyboard focus rings near edges |
| Repeated text | `Label` with the right font, size, spacing, alignment and wrap or ellipsis. Load the matching font before measurement. Review actual line breaks and baseline |
| Paint | Plain `Widget` + `BoxStyle` for explicit boxes. `Panel` starts with gap 8 and usually padding 14. Apply fills bottom to top. Use widget opacity for a group and paint alpha for a fill |

For example, a badge at canvas (248, 120) in a card at (200, 80) with
left/top padding (16, 12) needs `layout.position = {32, 28}`. A normal row child
needs no manual position. For a resizable settings row let the label take the
remaining space, keep the switch at its intrinsic width and center both vertically.

```cpp
using namespace ideX::ui;
auto* row = parent->Add<Widget>();
row->layout.Row().Gap(12).Size(Length::Fill(), 40);
row->layout.align = Align::Center;
auto* caption = row->Add<Label>("Spatial audio");
caption->layout.width = Length::Fill();
caption->ellipsis = true;
auto* toggle = row->Add<Toggle>("", true);
toggle->accessibleName = caption->text;
```

## Choosing a menu

- **Settings surface.** Reuse row builders. Use `Tabs::AddTab` for pages,
  `ScrollView::Content()` for the scrolling column's padding and gap, and
  `Window::Body()` for a draggable window. Give scrolling regions finite height.
  Use `VirtualList` for long fixed-height lists.
- **Commands.** `Menu` is a shared model. Attach it through `contextMenu` or
  open it on the overlay. `MenuBar::AddMenu` returns a `Menu&`. Shortcut strings
  are display hints. Bind actual accelerators in the host.
- **Value selection.** Use `ComboBox`, `RadioGroup` or `NumberBox` where appropriate.
  Use `TextBox` for editing to retain IME, clipboard and selection support.

```cpp
auto menu = std::make_shared<ideX::ui::Menu>();
menu->Add("Reset", [toggle] { toggle->SetOn(false); });
menu->AddSeparator();
menu->AddSubmenu("Profile").Add("Studio", [toggle] { toggle->SetOn(true); });
row->contextMenu = menu;
```

## What to verify

1. Read each `Review:` diagnostic. The generator supports solid and simple
   linear fills, one solid stroke, corners, drop/inner shadows and background blur.
   Check the four-fill, four-shadow and eight-stop capacities. Review blend modes,
   masks, rotations, nested opacity, rich text, custom fonts, wrap layouts and grid
   manually. Missing vector shapes keep empty geometry. Supply `SvgIcon` or custom
   drawing and load raster fills through `Image`. Cache assets outside paint callbacks.
2. Run `--check`. This uses the real context at the source frame size, measures
   after `Update(0)` and compares each retained `Bounds()` with the source rectangle
   to 0.5 DIP per coordinate. A mismatch prints the ID, expected and actual box and
   exits with code 1. Fix parent width, padding, alignment and font metrics before
   child offsets. On hosts without fonts, text Hug sizing needs a loaded face.
3. Compare the PNGs at matching scale. Check edges, text, contrast, clipping,
   gradients, icons and focus rings. Geometry can pass with missing art or incorrect
   glyphs. The preview uses a dark backdrop and the window's DPI. Normalize scale
   and backdrop before comparing. The tool does not calculate pixel similarity.
4. Exercise pointer, Tab, Enter/Space, Escape, disabled and long-label states in
   the integrated host. For responsive screens change the fixed reference root to
   Fill where appropriate and test smaller and wider viewports. Run
   `node --test tools/figma/convert.test.mjs` after generator changes.
