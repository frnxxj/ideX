# Figma to ideX

Give an agent the frame link or an export, the target screen in the host, and
any behavior the design does not show. The [project skill](../.agents/skills/idex-ui/SKILL.md)
also covers building from a brief. Example request in Russian:

> $idex-ui Перенеси выбранный фрейм Figma в меню настроек ideX.
> Сохрани Auto Layout, сделай переключатели и ползунки рабочими.
> Проверь размеры по ID слоёв, управление с клавиатуры и покажи PNG.
> Отдельно укажи, какие элементы пришлось приблизить.

## Preview

For an example captured through Figma MCP, see the
[Auto Layout Playground navigation row](../tools/figma/tests/navigation/README.md).
It includes the original measurements, per-layer exports, a 1× reference and
tests for mouse, keyboard, text edits and resizing.

Try the [sound settings fixture](../tools/figma/audio.json) from the repository root.
It is an original example with local state. Node.js 18+ runs the optional
generator and tests. No npm install, Figma account or network is needed for the sample.
The [normal ideX build](../README.md#building-the-examples-and-tests) is unchanged.

```powershell
cmake -S . -B build/figma -G "Visual Studio 17 2022" -A x64 "-DIDEX_FIGMA_INPUT=tools/figma/audio.json"
cmake --build build/figma --config Release --target ideX_figma ideX_figma_tests --parallel
$preview = "build/figma/tools/figma/Release/ideX_figma.exe"
& $preview --check
& $preview --responsive
& $preview --screenshot build/figma/render.png
& $preview
```

Moving the slider updates the percentage. Change the toggles, then activate Reset
by mouse or keyboard. The sample only changes local preview values. Copying its
JSON to a different directory preserves its scenario and callbacks.

For your own design set `"-DIDEX_FIGMA_INPUT=out/frame.json"` and optionally
`"-DIDEX_FIGMA_MAP=out/library.json"`. Relative paths start at the ideX root.
The generated files are `build/figma/tools/figma/Frame.h` and `Frame.report.json`.
CMake tracks the frame, mapping and generator. Use `-UIDEX_FIGMA_MAP` or
`-UIDEX_FIGMA_REFERENCE` to clear cached options and `-UIDEX_FIGMA_INPUT` to disable
the preview. Keep source and output paths separate.

Run `ctest --test-dir build/figma -C Release -R "^ideX_figma_" --no-tests=error --output-on-failure`
to include generation, multiple screens, control states, resizing and on Windows
PNG repeatability. For an independent design check add
`"-DIDEX_FIGMA_REFERENCE=out/frame.png"` at configure time. Use a separate
reference outside the build tree. Fixed artwork can fail the resize stress test.
On other platforms omit VS and architecture arguments. Text checks require a
loaded font. Window and screenshot commands require Win32 and DX11.

## Getting one frame

- **MCP or REST.** Read the requested node and descendants. Keep the actual
  node, a `{ "document": node }` object, or a single-entry `nodes[id].document`
  response. Direct `get_nodes` results with `nodes[id]` are supported too. Extract the JSON from any tool message wrapper. Check that the subtree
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

Prefer a separate trusted library. It can contain `controlDefaults`, `controls`,
`fonts`, `images`, `skins`, `compactRows` and `preview`. Control mappings may also appear next to `document` or
`nodes`. The frame overrides library fields for the same key. Keys in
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

### Reusable mappings and states

Name a layer `ideX/Button: Save`, `ideX/Toggle/on: Sound`,
`ideX/Checkbox/off: Alerts` or `ideX/TextBox: Search` for automatic mapping.
A tag supplies defaults. An explicit mapping has precedence. For other instances
and suspected interactions the report requests review. Set the actual application
behavior in C++. A disabled control requires a JSON boolean.

For a mapped instance, `State=Default`, `Hover`, `Pressed`, `Focus` and `Disabled`
variants within a component set supply native box styles. Other axes such as
`Size` stay fixed. The plugin exports sibling boxes in `componentVariants` when
accessible. REST exports often lack definitions outside the requested frame.
Supply a `states` object in a control rule for overrides. For example,
`"states":{"default":"7:1","hover":{"cornerRadius":8,"fills":[{"type":"SOLID","color":{"r":0.1,"g":0.3,"b":0.5}}]}}`
uses a source node by ID and an inline Figma box. Each entry is a complete box.
The builder sets `onUpdate` for these styles. Preserve it when adding callbacks.
Variant children, specialized controls' own tracks, marks, text and animations
need separate review. Inspect [the test library](../tools/figma/tests/library.json).

Map local resources only in a trusted sidecar. Paths resolve from its directory.
Use `"fonts":{"Inter 600":"assets/Inter-SemiBold.ttf","Inter 400 italic":"assets/Inter-Italic.ttf"}`
and `"images":{"imageRef-or-node-id":"assets/photo.png"}`. Assets must remain
readable on the preview machine. Design JSON cannot specify local asset paths.
A missing file aborts generation. Invalid font and image data fail the preview.

### Optional layer exports

Use `skins` only in a trusted sidecar. Map an artwork ID or a text node mapped
to a plain Button to a base64 PNG of its exact 1× size. The generator embeds
those bytes in the header. Each caption keeps a native button and accessible text.
Changing its text or adding an icon switches to native measurement and drawing.
Re-export when fonts, backing colors or artwork change. Prefer native text
for localization or multiple scales. The report lists every cached layer.

For a solid frame with a uniform radius and inside stroke, the entry is
`{"corners":"<base64 PNG>"}`. Supply a square sample with no children and
side `2 * (ceil(radius + strokeWidth) + 1)`. Only its four corners are used.
The [sample exporter](../tools/figma/tests/navigation/export.js) shows both cases.
Keep the complete reference image separate from the mapping.

`compactRows` is an array of horizontal frame IDs with fixed or intrinsic items.
When the row is narrow, ideX reduces horizontal padding and gaps proportionally.
It cannot shrink below the sum of the item widths. Set the root width to
`Length::Fill()` in a resizable host.

### Actions and preview appearance

The [audio example](../tools/figma/audio.json) demonstrates binding a slider
with `readout` (label ID) and optional `suffix`. A button can `reset` a list of
control IDs to their initial values. `preview.theme` accepts six-digit RGB values
for `accent`, `background`, `track` and `text`, plus numeric `radius`.
`preview.actions` is an ordered list of steps. For example, test a switch using
`[{"op":"click","id":"2:4"},{"op":"expect","id":"2:4","value":false}]`.
Other operations are `hover`, `press`, `release`, `focus`, `space` and `enter`.
Use `{"op":"expectClicks","id":"1:6","value":3}` to check actual button
callbacks since the start of the scenario. `preview.navigation` lists the
buttons that share a selection underline in the preview. Host code owns routing.
Expectations compare text, boolean state, slider value or a combo index.
Use `--after-actions out/state.png` for the final state. A frame's `preview`
object replaces the library scenario. Missing steps are reported as untested.

### Native integration

To generate just a builder and diagnostics without CMake, run

```powershell
node tools/figma/convert.mjs out/frame.json out/Frame.h --map out/library.json --report out/report.json
```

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
Use the `ideXFrames::Screen_…` namespace printed at the top of each header
and in its report when combining screens. `figma_ui` aliases the first included
header in each translation unit. Identical flat settings rows share parameterized
builders. Nodes with matching box styles share a generated style function.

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

1. **Coverage.** Check the independent visible-node inventory in `Frame.report.json`.
   Replaced descendants name their owning control. Review missing artwork,
   unused component IDs and every diagnostic by layer ID. Unsupported geometry
   retains a measurable placeholder. Empty output and missing artwork fail `--check`.
   Generator `--strict` or `-DIDEX_FIGMA_STRICT=ON` stops generation on unresolved
   issues except unused shared defaults. Preview `--strict` also rejects unused rules.
2. **Geometry and typography.** `--check` measures each retained rectangle after
   layout with a tolerance of 0.5 DIP per coordinate. Start fixes at the first
   incorrect parent. It also checks loaded assets, label overflow, missing glyphs,
   center hits and recorded actions. Review styled spans, substitution, case,
   actual line breaks and baseline separately.
3. **Artwork.** Simple solid SVG regions from `fillGeometry` and `strokeGeometry`
   can be imported from REST with `geometry=paths`. Review complex outlines,
   masks, rotations, blend modes, shadow and gradient limits, raster cropping,
   nested clipping, rich text, grid and wrapping. Supply local images or a
   native painter for unsupported shapes. Compare on matching backdrops.
4. **Pixels.** Use DX11 WARP to capture offscreen at 1×. Run
   `--screenshot out/actual.png` then `--compare out/frame.png out/actual.png`.
   Both PNGs must match the frame's rounded 1× size. The comparison reports
   the maximum absolute channel difference, first mismatch and pixel count.
   Default limits are zero. With pre-agreed limits append `delta pixels`,
   e.g. `2 10` allows at most ten pixels with any channel differing by more
   than two. A mismatch returns 1, invalid inputs return 2. Comparing two local
   renders proves repeatability only. Set `preview.transparent` to `true` for
   a transparent PNG. The default uses the opaque theme backdrop.
5. **Interaction and resizing.** Check mouse, keyboard, disabled states, Tab order,
   Escape and popup dismissal in the actual host. `--responsive` uses 80% and 125%
   widths at 1×, 1.5× and 2×, stretches the root and appends long text to labels.
   It flags collapsed children, parent overflow, text problems and blocked controls.
   Rows with `preview.navigation` also replay their actions at every size.
   Test translated button captions separately.
   Record geometry, pixels, text, controls and resizing as separate results.
   Run `node --test tools/figma/convert.test.mjs` after generator changes.

## MCP integration test

A separate optional Windows test uses the compiled local
[figma-mcp-free server](https://github.com/superdoccimo/figma-mcp-free)
and its installed MCP SDK. Use a trusted checkout and Node.js 22+.
Pass the path to `packages/mcp-server/dist/index.js`. No SDK is needed
for normal conversion. A live run uses `FIGMA_TOKEN` from the environment,
`get_nodes` over stdio and Figma's [1× image endpoint](https://developers.figma.com/docs/rest-api/file-endpoints/).
Keep the token outside the repository. Supply a file key and a colon-separated node ID.

```powershell
$server = "C:/tools/figma-mcp-free/packages/mcp-server/dist/index.js"
node tools/figma/e2e.mjs --live $server FILE_KEY 123:456
node tools/figma/e2e.mjs --replay $server out/rest-response.json out/frame.png
```

Both commands accept an optional final mapping file. Replay uses a saved
single-node Figma REST response and a separate PNG. It replaces only the
server process's REST fetch, uses a dummy token and rejects unrelated requests.
The MCP server, conversion, CMake build, checks, WARP and strict PNG comparison
all run. Each invocation writes to a new `build/figma-*` directory.
Record the source mode explicitly. A replay cannot establish live access
or verify Figma Desktop's download dialog.
