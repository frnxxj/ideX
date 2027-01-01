# Working in ideX

ideX is a retained C++20 UI library. For menus, widgets and Figma transfers, read
[the UI workflow](.agents/skills/idex-ui/SKILL.md) and [the implementation guide](docs/Figma.md).
These also work without a skill loader. Follow the language of the user's request.

## Where to look

- Start from the host's UI builder. Standalone examples use `Application` in
  `examples/demo/main.cpp`. Embedded examples use `Integration.h` and `src/impl/`.
  Both drive a `ui::Context`. Create retained children once. Rebuilding every frame
  resets focus, selection, animation and scroll state.
- Public signatures live in `include/ideX/`. See [API.md](docs/API.md) for the module index.
  Layout declarations are in `ui/Layout.h` and measurement and arrangement in
  `src/ui/Widget.cpp`. Input, focus, overlays and frame processing live in `src/ui/Context.cpp`.
- For existing controls pair `include/ideX/ui/widgets/<Name>.h` with
  `src/ui/widgets/<Name>.cpp`. Check what `OnPaint` reads before assigning `style`.
  For custom drawing see `render/DrawList.h`, `render/Paint.h` and `ui/Style.h` under `include/ideX/`.
- Keep screen data, event bindings and one-off artwork in the host or example.
  Change shared widgets or a graphics backend only for a demonstrated shared need.
  New library sources must also be included in the matching drop-in `src/ideX*.cpp`.
  The CMake configure step checks this. Preserve the platform-independent core.

## Verification

Use the project's existing build directory or configure a separate one.
On MSVC use `cmake -S . -B build -A x64` and `cmake --build build --config Release`.
Run `ctest --test-dir build -C Release --output-on-failure -LE gpu` after a full build.
On Windows use `-L gpu` for WARP checks. For a single imported frame use the
[smaller preview target](docs/Figma.md#preview). Existing backend goldens do not
validate a new screen. Do not refresh them to hide a layout mismatch.
