# Figma MCP navigation regression

The design is the `nav bar` frame (`2411:10843`, 478 × 124) from
[Auto Layout Playground by Figma](https://www.figma.com/community/file/784448220678228461),
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The
[Grida .fig archive and licensing notes](https://github.com/gridaco/grida/blob/3c4ef644803565c4e499c19369b9420888a4c5a7/fixtures/test-fig/community/README.md)
document the added export settings. The
[matching REST archive](https://github.com/gridaco/grida/blob/3c4ef644803565c4e499c19369b9420888a4c5a7/fixtures/test-figma/community/README.md)
includes the original vector network and corner smoothing.

[Figlens](https://github.com/runkids/figlens) 0.15.1 read the .fig via MCP
`nodes`. The public Community ID was inaccessible to the cloud connector.
The selected frame was recreated layer by layer in a Figma draft with
`use_figma`, preserving the original coordinates and colors. All eight
bounds, the text settings, Auto Layout spacing, smoothed rectangle and
lightning path were checked against the archive. The draft uses fresh node IDs.
Its data uses resolved colors. The sample adds buttons, selection, keyboard
focus and compact spacing to the static design.

| Source | Draft | Role |
|---|---|---|
| 2411:10843 | 1:2 | Horizontal frame with 40/32 padding and 20 gap |
| 2411:10844 | 1:5 | Logo group |
| 2411:10845, 2411:10846 | 1:3, 1:4 | Background and lightning mark |
| 2411:10847–2411:10850 | 1:6–1:9 | Home, Project, Settings and Help |

## Run locally

On Windows with DX11, build the test targets from the repository root.
This also works with a different `IDEX_FIGMA_INPUT`. No account or network
is needed for the recorded test.

```powershell
cmake -S . -B build/nav -A x64 -DIDEX_BUILD_TESTS=ON -DIDEX_BUILD_EXAMPLES=OFF "-DIDEX_FIGMA_INPUT=tools/figma/audio.json"
cmake --build build/nav --config Release --target ideX_figma_tests --parallel
ctest --test-dir build/nav -C Release -R "^ideX_figma_(nav_|input|converter)" --output-on-failure --no-tests=error
$demo = "build/nav/tools/figma/tests/Release/ideX_figma_navigation.exe"
& $demo --strict
& $demo --responsive
& $demo --screenshot build/nav/actual.png
& $demo --compare tools/figma/tests/navigation/reference.png build/nav/actual.png
& $demo --after-actions build/nav/selected.png
& $demo
```

The preview records callbacks from clicks, Enter and Space for each button.
Selection stays local. The host test also edits a caption and restores the
original width after resizing. Only the default state at 1× has a pixel reference.

## Capture from Figma

1. Open a copy of the source frame in your own Figma draft. Check that the row
   has the two-layer logo group followed by four text layers. Select the frame
   ID in this file. The draft IDs above belong to the recorded example.
2. Run [export.js](export.js) in the official MCP `use_figma` tool with
   `return await exportNavigation("1:2");` appended, substituting the selected ID.
   The script creates and removes temporary frames in the draft. Save the result's
   `frame` and `mapping` as separate JSON files. See [frame.json](frame.json)
   and [map.json](map.json). Keep the original file and its IDs together.
3. Separately call `get_screenshot` on that same frame at its native size.
   Check its dimensions and keep the PNG outside the generator inputs.
   The recorded [reference.png](reference.png) has SHA-256
   `742fc8978188f886cd929bde72d5e087767618bba54dc72e0a27c00e81c46a2b`.
4. For a fresh capture use [the regular preview workflow](../../../../docs/Figma.md#preview)
   with `IDEX_FIGMA_INPUT`, `IDEX_FIGMA_MAP` and `IDEX_FIGMA_REFERENCE` pointing
   to the new files. Review geometry, diagnostics and the pixel diff before
   updating a fixture. The input test uses the recorded IDs.

The largest embedded image is 83 × 24 by width or 60 × 60 by area.
The four Inter Medium 20 px captions use isolated 1× raster exports on the
panel color. The two logo layers have their own backing colors. A 40 × 40
sample supplies four corner patches. ideX paints the rest of the border and
fill and arranges the native widgets. Re-export these layers for color, font or
scale changes. Edited button text uses live font rendering. The complete PNG
is only read by tests, never by the screen builder.
