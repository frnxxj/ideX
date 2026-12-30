// Includes every public header so a header that stops compiling fails the library build.
#include "ideX/core/Base.h"
#include "ideX/core/Color.h"
#include "ideX/core/Input.h"
#include "ideX/core/Math.h"

#include "ideX/render/DrawList.h"
#include "ideX/render/Font.h"
#include "ideX/render/Paint.h"
#include "ideX/render/Path.h"
#include "ideX/render/RenderBackend.h"
#include "ideX/render/Renderer.h"
#include "ideX/render/Svg.h"
#include "ideX/render/Texture.h"

#include "ideX/anim/Anim.h"
#include "ideX/anim/AnimTraits.h"
#include "ideX/anim/Animated.h"
#include "ideX/anim/Animator.h"
#include "ideX/anim/Easing.h"
#include "ideX/anim/Keyframes.h"
#include "ideX/anim/Spring.h"
#include "ideX/anim/Timeline.h"
#include "ideX/anim/Tween.h"

#include "ideX/ui/DragDrop.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/Layout.h"
#include "ideX/ui/Popup.h"
#include "ideX/ui/Style.h"
#include "ideX/ui/Theme.h"
#include "ideX/ui/Widget.h"
#include "ideX/ui/Widgets.h"
#include "ideX/ui/widgets/Button.h"
#include "ideX/ui/widgets/Checkbox.h"
#include "ideX/ui/widgets/ComboBox.h"
#include "ideX/ui/widgets/ControlState.h"
#include "ideX/ui/widgets/DockSpace.h"
#include "ideX/ui/widgets/Image.h"
#include "ideX/ui/widgets/Label.h"
#include "ideX/ui/widgets/Panel.h"
#include "ideX/ui/widgets/ProgressBar.h"
#include "ideX/ui/widgets/ScrollView.h"
#include "ideX/ui/widgets/Slider.h"
#include "ideX/ui/widgets/SvgIcon.h"
#include "ideX/ui/widgets/Tabs.h"
#include "ideX/ui/widgets/TextBox.h"
#include "ideX/ui/widgets/Toggle.h"
#include "ideX/ui/widgets/Tooltip.h"
#include "ideX/ui/widgets/Window.h"

#include "ideX/Integration.h"
#include "ideX/ideX.h"

#if defined(IDEX_PLATFORM_GLFW)
#include "ideX/platform/glfw/GlfwPlatform.h"
#endif

#if defined(IDEX_PLATFORM_WIN32)
#include "ideX/platform/win32/Win32Fonts.h"
#include "ideX/platform/win32/Win32Platform.h"
#include "ideX/impl/ideX_impl_win32.h"
#endif

#if defined(IDEX_BACKEND_DX11)
#include "ideX/backends/dx11/DX11Backend.h"
#include "ideX/backends/dx11/DX11SwapChain.h"
#include "ideX/impl/ideX_impl_dx11.h"
#endif

#if defined(IDEX_BACKEND_DX12)
#include "ideX/backends/dx12/DX12Backend.h"
#include "ideX/impl/ideX_impl_dx12.h"
#endif

#if defined(IDEX_PLATFORM_WIN32) && defined(IDEX_BACKEND_DX11)
#include "ideX/app/Application.h"
#endif

namespace ideX {
using namespace literals;
// Compile-time checks of the color API.
static_assert(Color::Hex(0xFF8000u) == Color::FromBytes(255, 128, 0));
static_assert("#ff8000"_hex == 0xFF8000_rgb);
static_assert("#f80"_hex == Color::FromBytes(255, 136, 0));
static_assert(0xFF800080_rgba == Color::FromBytes(255, 128, 0, 128));
static_assert(RGBA8::FromHex(0x11223344u).ToHex() == 0x11223344u);
} // namespace ideX
