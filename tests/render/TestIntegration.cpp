#include "TestFramework.h"

#include "TestFonts.h"
#include "ideX/Integration.h"
#include "ideX/anim/Tween.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/Label.h"
#include "render/FontSystem.h"

#include <memory>

using namespace ideX;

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
