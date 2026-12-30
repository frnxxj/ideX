#include "TestFramework.h"

#include "TestFonts.h"
#include "ideX/Integration.h"
#include "ideX/anim/Tween.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/Label.h"
#include "ideX/ui/widgets/Table.h"
#include "render/FontSystem.h"

#include <memory>

using namespace ideX;

TEST(FallbackChangeRequestsLayout) {
    auto font = Font::LoadFromFile("C:/Windows/Fonts/arial.ttf");
    auto emoji = Font::LoadFromFile("C:/Windows/Fonts/seguiemj.ttf");
    if (!font || !emoji) return;
    ui::Context ctx;
    ctx.SetViewport({400, 200}, 1);
    auto theme = ctx.GetTheme();
    theme.font = font;
    ctx.SetTheme(theme);
    auto* label = ctx.Root()->Add<ui::Label>("\xF0\x9F\x98\x80");
    ctx.Update(0);
    ctx.Render();
    CHECK(!ctx.NeedsRedraw());
    font->AddFallback(emoji);
    CHECK(ctx.NeedsRedraw() && ctx.TimeUntilNextRedraw() == 0);
    ctx.Update(0);
    ctx.Render();
    CHECK_NEAR(label->DesiredSize().x, font->MeasureWidth(label->text, label->ResolvedFontSize()), 0.01f);
    CHECK(!ctx.NeedsRedraw());
}

TEST(TableClipsColumnsAfterPartiallyVisibleCell) {
    if (!TestFont()) return;
    ui::Context ctx;
    auto theme = ctx.GetTheme();
    theme.font = TestFont();
    ctx.SetTheme(theme);
    auto* t = ctx.Root()->Add<ui::Table>();
    t->rows = {{"A", "B", "C"}};
    auto draw = [&](float width) {
        DrawList dl;
        t->PaintHeader(dl, {0, 0, width, 32});
        t->PaintRow(dl, 0, {0, 32, width, 30}, {});
        return dl.Vertices().size();
    };
    t->AddColumn("A", 100);
    const size_t one = draw(150);
    t->AddColumn("B", 100);
    const size_t two = draw(150);
    CHECK(two > one);
    t->AddColumn("C", 100);
    CHECK(draw(150) == two);
    CHECK(draw(250) > two);
}

// Issue #11: Animator::Global() keeps running when the context that ticked it is destroyed.
TEST(GlobalAnimatorOwnershipMovesToLiveContext) {
    auto first = std::make_unique<ui::Context>();
    auto second = std::make_unique<ui::Context>();
    float value = 0.0f;
    Tween<float> tween(0.0f, 1.0f, 1.0f, Easing::Linear());
    tween.Bind(&value).Play(&Animator::Global());

    // Whichever context owns the global animator (an earlier test may have left one alive), destroying
    // the first one must not stop global animations while the second one lives.
    first.reset();
    CHECK(second->NeedsRedraw());
    second->Update(0.25f);
    CHECK(value > 0.2f && value < 0.3f);
    auto third = std::make_unique<ui::Context>();
    second.reset();
    third->Update(0.25f);
    CHECK(value > 0.45f && value < 0.55f);
    third.reset();
    tween.Stop();
}

// Frame data belongs to the current context. Creating a context also switches it.
TEST(IntegrationDrawDataFollowsCurrentContext) {
    auto* previous = GetContext();
    const FrameIO previousIO = GetIO();
    ui::Context* a = CreateContext();
    GetIO().displaySize = {160, 90};
    NewFrame();
    Render();
    CHECK(GetDrawData() && GetDrawData()->lists[0] == &a->BackgroundDrawList());

    ui::Context* b = CreateContext();
    CHECK(GetContext() == b);
    CHECK(GetDrawData() == nullptr);  // no frame has been rendered for b
    NewFrame();
    Render();
    CHECK(GetDrawData() && GetDrawData()->lists[0] == &b->BackgroundDrawList());
    SetContext(b);  // re-selecting b is a no-op
    DestroyContext(a);  // removing an unrelated context must not invalidate b
    CHECK(GetContext() == b);
    CHECK(GetDrawData() && GetDrawData()->lists[0] == &b->BackgroundDrawList());

    SetContext(nullptr);
    CHECK(GetDrawData() == nullptr);
    SetContext(b);
    CHECK(GetDrawData() == nullptr);  // old data does not become valid again
    NewFrame();
    Render();
    DestroyContext();
    CHECK(GetContext() == nullptr);
    CHECK(GetDrawData() == nullptr);
    SetContext(previous);
    GetIO() = previousIO;
}

// Issue #16: glyphs dropped because the font atlas was full raise FrameIO::needsRedraw in Render().
TEST(IntegrationNeedsRedrawAfterAtlasOverflow) {
    const FontPtr& font = TestFont();
    if (!font) return;
    ui::Context* ctx = CreateContext();
    GetIO().displaySize = {400.0f, 300.0f};
    GetRoot()->Add<ui::Label>("Hello");
    FontSystem& fs = FontSystem::Get();
    fs.NewFrame();

    NewFrame();
    Render();
    CHECK(GetDrawData() != nullptr);
    GetIO().needsRedraw = false;
    NewFrame();  // nothing changed after the first frame settles
    bool idle = !GetIO().needsRedraw;
    Render();
    CHECK(idle == !GetIO().needsRedraw);  // Render() does not raise it without an overflow

    // Fill the atlas within one frame until a glyph is dropped.
    const Font::Impl& im = *font->GetImpl();
    for (u32 n = 1; !fs.Full() && n < 100000; ++n) fs.GetGlyph(im, n % 2000 + 1, 600.0f + float(n / 2000) * 4.0f, 0);
    CHECK(fs.Full());
    NewFrame();
    GetIO().needsRedraw = false;
    Render();
    CHECK(GetIO().needsRedraw);
    fs.NewFrame();  // what the renderer does after drawing
    CHECK(!fs.Full());
    DestroyContext(ctx);
}
