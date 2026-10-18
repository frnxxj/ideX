// Compiles every public header on its own so broken or non-self-contained headers fail the build.
#include "ideX/core/Base.h"
#include "ideX/core/Color.h"
#include "ideX/core/Input.h"
#include "ideX/core/Math.h"
#include "ideX/render/DrawList.h"
#include "ideX/render/Font.h"
#include "ideX/render/Paint.h"
#include "ideX/render/Path.h"
#include "ideX/render/RenderBackend.h"

namespace ideX {
using namespace literals;
// Compile-time checks of the color API.
static_assert(Color::Hex(0xFF8000u) == Color::RGB(255, 128, 0));
static_assert("#ff8000"_hex == 0xFF8000_rgb);
static_assert("#f80"_hex == Color::RGB(255, 136, 0));
static_assert(0xFF800080_rgba == Color::RGBA(255, 128, 0, 128));
static_assert(RGBA8::FromHex(0x11223344u).ToHex() == 0x11223344u);
} // namespace ideX
