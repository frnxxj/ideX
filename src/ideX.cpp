// ideX drop-in build: core, rendering (DrawList, fonts, SVG), animation and the UI toolkit in one
// translation unit. Add to your project together with ideX_freetype.c, ideX_harfbuzz.cpp and the backend
// files you need:
//   ideX_win32.cpp  (Win32 platform + ImGui-style impl)
//   ideX_glfw.cpp   (optional GLFW platform adapter, link GLFW 3.4+)
//   ideX_dx11.cpp   (Direct3D 11 renderer + ImGui-style impl)
//   ideX_dx12.cpp   (Direct3D 12 renderer + ImGui-style impl)
//   ideX_app.cpp    (optional: ideX::Application, a ready-made window + device + UI)
// Include directories: <ideX>/include and <ideX>/third_party/freetype/include. C++20.
// The CMake build compiles the individual files instead; keep this list in sync with src/.
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "core/Color.cpp"
#include "core/Utf8.cpp"
#include "render/Bidi.cpp"
#include "render/DrawList.cpp"
#include "render/Font.cpp"
#include "render/Paint.cpp"
#include "render/Path.cpp"
#include "render/Renderer.cpp"
#include "render/Svg.cpp"
#include "render/Tessellator.cpp"
#include "render/TextShaping.cpp"
#include "render/Texture.cpp"
#include "anim/Animator.cpp"
#include "anim/Easing.cpp"
#include "anim/Spring.cpp"
#include "anim/Timeline.cpp"
#include "ui/Context.cpp"
#include "ui/Integration.cpp"
#include "ui/Internal.cpp"
#include "ui/Popup.cpp"
#include "ui/Style.cpp"
#include "ui/Theme.cpp"
#include "ui/Widget.cpp"
#include "ui/widgets/Button.cpp"
#include "ui/widgets/Checkbox.cpp"
#include "ui/widgets/ColorPicker.cpp"
#include "ui/widgets/ComboBox.cpp"
#include "ui/widgets/Dialog.cpp"
#include "ui/widgets/DockSpace.cpp"
#include "ui/widgets/Image.cpp"
#include "ui/widgets/Label.cpp"
#include "ui/widgets/Menu.cpp"
#include "ui/widgets/NumberBox.cpp"
#include "ui/widgets/Panel.cpp"
#include "ui/widgets/ProgressBar.cpp"
#include "ui/widgets/RadioButton.cpp"
#include "ui/widgets/ScrollView.cpp"
#include "ui/widgets/Slider.cpp"
#include "ui/widgets/Splitter.cpp"
#include "ui/widgets/SvgIcon.cpp"
#include "ui/widgets/Table.cpp"
#include "ui/widgets/Tabs.cpp"
#include "ui/widgets/TextBox.cpp"
#include "ui/widgets/Toggle.cpp"
#include "ui/widgets/Tooltip.cpp"
#include "ui/widgets/TreeView.cpp"
#include "ui/widgets/VirtualList.cpp"
#include "ui/widgets/Window.cpp"

// Image decoding (WIC) includes <windows.h>: keep it last so its macros reach nothing else.
#include "render/ImageCodec.cpp"
