// Issue #17: a steady frame of path fills / strokes (and text) does not touch the heap after warm-up.
// Counts every global operator new of this test executable.
#include "TestFramework.h"

#include "TestFonts.h"
#include "ideX/render/DrawList.h"

#include <cstdlib>
#include <new>

namespace {
size_t g_newCalls = 0;
}

void* operator new(size_t size) {
    ++g_newCalls;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

using namespace ideX;

TEST(SteadyFrameDoesNotAllocate) {
    // Concave star with a hole (earcut + even-odd nesting), a self-crossing bow tie (crossing
    // resolution, non-zero), curves (Flatten), dashed / round-joined strokes and text.
    Path star;
    star.AddStar({100, 100}, 7, 80, 35);
    star.AddCircle({100, 100}, 15);
    Path bowTie;
    bowTie.MoveTo({0, 0}).LineTo({100, 100}).LineTo({100, 0}).LineTo({0, 100}).Close();
    Path curvy;
    curvy.MoveTo({10, 10}).CubicTo({60, -40}, {120, 80}, {180, 20}).QuadTo({220, 120}, {150, 160}).Close();
    StrokeStyle dashed(6.0f, LineCap::Round, LineJoin::Round);
    dashed.Dash({12, 6, 2, 6});
    const Vec2 zigzag[] = {{0, 0}, {20, 30}, {40, 0}, {60, 30}, {80, 0}};
    const Vec2 concave[] = {{0, 0}, {100, 0}, {100, 100}, {50, 40}, {0, 100}};
    const FontPtr& font = TestFont();

    DrawList dl;
    auto frame = [&] {
        dl.Reset(1.25f);
        dl.FillPath(star, Colors::Red, FillRule::EvenOdd);
        dl.FillPath(bowTie, Colors::Blue, FillRule::NonZero);
        dl.FillPath(curvy, Paint::Vertical(Colors::Red, Colors::Blue));
        dl.StrokePath(curvy, Colors::White, dashed);
        dl.StrokePath(star, Colors::Green, StrokeStyle(2.0f, LineCap::Butt, LineJoin::Miter));
        dl.Polyline(zigzag, Colors::Yellow, StrokeStyle(3.0f, LineCap::Square, LineJoin::Bevel));
        dl.FillPolygon(concave, Colors::Fuchsia);
        dl.Bezier({0, 0}, {50, 100}, {100, -50}, {150, 50}, Colors::White, StrokeStyle(2.0f));
        if (font) {
            dl.Text(font, 15.0f, {10, 10}, "Steady text Ж", Colors::White);
            TextOptions o;
            o.wrap = true;
            o.ellipsis = true;
            dl.Text(font, 13.0f, Rect(0, 0, 80, 40), "Wrapped and cut text that is too long", Colors::White, o);
        }
    };
    for (int i = 0; i < 3; ++i) frame();  // warm-up: scratch buffers, earcut pool, glyph cache
    const size_t before = g_newCalls;
    for (int i = 0; i < 5; ++i) frame();
    const size_t allocations = g_newCalls - before;
    if (allocations != 0) std::printf("  %zu allocations in 5 steady frames\n", allocations);
    CHECK(allocations == 0);
    CHECK(!dl.Vertices().empty());
}
