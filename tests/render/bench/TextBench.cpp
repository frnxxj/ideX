// Text layout benchmark (issue #7): a Column of many Labels, CPU time of Context::Update (layout)
// and Context::Render (DrawList recording) per frame, plus heap allocations per frame.
//
//     ideX_text_bench [--labels N] [--frames N]
//
// No GPU is involved; the font atlas is filled on the CPU as usual.
#include "ideX/render/Font.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/Label.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

namespace {
size_t g_allocations = 0;
}

void* operator new(size_t size) {
    ++g_allocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

int main(int argc, char** argv) {
    int labels = 2000, frames = 200;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--labels") == 0) labels = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--frames") == 0) frames = std::atoi(argv[++i]);
    }
    ideX::FontPtr font = ideX::Font::LoadFromFile("C:/Windows/Fonts/segoeui.ttf");
    if (!font) {
        std::printf("skipped: C:/Windows/Fonts/segoeui.ttf not available\n");
        return 77;  // CTest: missing system-font fixture, not a passing test.
    }
    ideX::Font::SetDefault(font);

    using namespace ideX::ui;
    Context ctx;
    // Tall viewport: every label is measured, arranged and painted (nothing is culled).
    ctx.SetViewport({900.0f, float(labels) * 24.0f + 100.0f}, 1.0f);
    Widget* column = ctx.Root()->Add<Widget>();
    column->layout.Column().Gap(2.0f);
    static const char* kTexts[] = {
        "The quick brown fox jumps over the lazy dog",
        "Съешь же ещё этих мягких французских булок, да выпей чаю",
        "Settings / Display / Advanced options",
        "Label with a long description that wraps onto the next line when the column is narrow enough",
    };
    for (int i = 0; i < labels; ++i) {
        auto* l = column->Add<Label>(std::to_string(i) + ": " + kTexts[i % 4],
                                     i % 7 == 0 ? Label::Role::Title : Label::Role::Body);
        l->wrap = i % 4 == 3;
    }

    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    for (int i = 0; i < 10; ++i) {  // warm-up: glyph caches, atlas, buffers
        ctx.Update(1.0f / 60.0f);
        ctx.Render();
    }
    double updateMs = 0.0, renderMs = 0.0;
    size_t allocs = 0;
    for (int i = 0; i < frames; ++i) {
        ctx.Invalidate();
        size_t a0 = g_allocations;
        Clock::time_point t0 = Clock::now();
        ctx.Update(1.0f / 60.0f);
        Clock::time_point t1 = Clock::now();
        const ideX::DrawList& dl = ctx.Render();
        Clock::time_point t2 = Clock::now();
        allocs += g_allocations - a0;
        updateMs += ms(t1 - t0);
        renderMs += ms(t2 - t1);
        if (dl.Vertices().empty()) {
            std::printf("error: nothing was drawn\n");
            return 1;
        }
    }
    std::printf("%d labels, %d frames: Update %.3f ms, Render %.3f ms, total %.3f ms per frame, %.1f allocations "
                "per frame\n",
                labels, frames, updateMs / frames, renderMs / frames, (updateMs + renderMs) / frames,
                double(allocs) / frames);
    return 0;
}
