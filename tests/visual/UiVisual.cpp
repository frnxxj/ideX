// A real retained UI, with geometry and glyph metrics independent of installed fonts.
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/Label.h"

#include <cmath>
#include <iterator>
#include <cstdio>
#include <string_view>

using namespace ideX;

#ifdef IDEX_VISUAL_WARP
int CheckWarpPixels(const DrawList& ui, int width, int height);
#endif

namespace {
constexpr int kWidth = 64, kHeight = 32;
constexpr u8 kFont[] = {
#include "BlockFont.inc"
};

int Run(bool warp) {
    auto font = Font::LoadFromMemory({std::begin(kFont), std::end(kFont)});
    if (!font) {
        std::fputs("Could not load the built-in geometric font fixture\n", stderr);
        return 1;
    }
    ui::Context ctx;
    ctx.SetViewport({kWidth, kHeight}, 1.0f);
    ctx.Root()->layout.padding = EdgeInsets(8, 4, 8, 4);
    auto* panel = ctx.Root()->Add<ui::Widget>();
    panel->layout.Size(ui::Length::Fill(), ui::Length::Fill()).Padding(EdgeInsets(4));
    panel->style.Fill(Color(1, 0, 0, 1));
    auto* label = panel->Add<ui::Label>("LL");
    label->font = font;
    label->fontSize = 16;
    label->color = Colors::White;
    label->valign = TextVAlign::Top;
    ctx.Update(0);
    const auto& list = ctx.Render();

    // Two 16-DIP advances. Ink is 12x12, offset four pixels below the line-box top.
    // These checks exercise layout, shaping and quad placement even without a graphics backend.
    int n = 0;
    for (const auto& v : list.Vertices()) {
        if ((list.Prims().at(v.prim).info[0] & 0xffu) != u32(PrimType::Glyph)) continue;
        const int corner = n % 4;
        const float x = 12.0f + 16 * (n / 4) + ((corner == 1 || corner == 2) ? 12 : 0);
        const float y = 12.0f + (corner >= 2 ? 12 : 0);
        if (std::abs(v.pos.x - x) > 0.51f || std::abs(v.pos.y - y) > 0.51f) {
            std::fprintf(stderr, "Glyph vertex %d: expected (%g,%g), got (%g,%g)\n", n, x, y, v.pos.x, v.pos.y);
            return 1;
        }
        ++n;
    }
    if (n != 8) {
        std::fprintf(stderr, "Expected two glyph quads; got %d glyph vertices\n", n);
        return 1;
    }
#ifdef IDEX_VISUAL_WARP
    if (warp) return CheckWarpPixels(list, kWidth, kHeight);
#else
    (void)warp;
#endif
    return 0;
}
} // namespace

int main(int argc, [[maybe_unused]] char** argv) {
    if (argc == 1) return Run(false);
#ifdef IDEX_VISUAL_WARP
    if (argc == 2 && std::string_view(argv[1]) == "--warp") return Run(true);
#endif
    std::fputs("Unsupported invocation\n", stderr);
    return 1;
}
