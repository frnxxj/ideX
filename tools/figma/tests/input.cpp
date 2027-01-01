#include "Menu.h"
#include <cmath>
#include <cstdio>
#ifdef IDEX_PLATFORM_WIN32
#include "ideX/platform/win32/Win32Fonts.h"
#endif

#ifdef IDEX_TEST_NAVIGATION
bool CheckNavigation();
#endif
bool CheckVariants(ideX::ui::Widget* parent);

#define VERIFY(expr) do { if (!(expr)) { std::fprintf(stderr, "Failed: %s\n", #expr); return 1; } } while (false)

int main() {
    using namespace ideX;
    using namespace ideX::ui;
#ifdef IDEX_PLATFORM_WIN32
    win32::LoadSystemFonts();
#endif
    ui::Context ctx;
    Image missing("absent-image.png", Image::Fit::Cover);
    VERIFY(!missing.texture && missing.fit == Image::Fit::Cover && !missing.hitTestVisible);
    ctx.SetViewport(figma_ui::size, 1);
    auto* tree = figma_ui::Build(ctx.Root());
    VERIFY(tree->id == "root" && figma_ui::sourceCount == 18 && !figma_ui::missingCount);
    auto* button = tree->FindById<Button>("activate");
    auto* toggle = tree->FindById<Toggle>("mini");
    auto* multi = tree->FindById<Label>("multi");
    auto* hidden = tree->FindById<Label>("hidden-text");
    auto* upper = tree->FindById<Label>("case-text");
    VERIFY(button && toggle && multi && hidden && upper);
    int activations = 0;
    button->onClick = [&] { ++activations; };
    ctx.Update(0);
    bool rounded = false;
    for (const auto& prim : ctx.Render().Prims())
        if (prim.clipParams[0] == 18 && prim.info[3] == 0xff0000ffu) rounded = true;
    VERIFY(rounded);
    VERIFY(hidden->Bounds().w == 210 && hidden->opacity == 0);
    VERIFY(upper->text == "ПРОФИЛЬ");
    VERIFY(multi->wrap && multi->ellipsis && multi->maxLines == 2);

    const Vec2 p = button->Bounds().Center();
    auto paintedButton = [&](float radius) {
        for (const auto& prim : ctx.Render().Prims())
            if (prim.shape[0] == p.x && prim.shape[1] == p.y && prim.radii[0] == radius &&
                std::abs(prim.color[0] - radius / 10) < 0.001f) return true;
        return false;
    };
    VERIFY(ctx.HitTest(p) == button);
    VERIFY(paintedButton(3));
    ctx.OnMouseMove(p);
    ctx.Update(0);
    VERIFY(paintedButton(4));
    ctx.OnMouseButton(MouseButton::Left, true, p, {});
    ctx.Update(0);
    VERIFY(paintedButton(5));
    ctx.OnMouseButton(MouseButton::Left, false, p, {});
    VERIFY(activations == 1);
    ctx.SetFocus(button, true);
    ctx.Update(0);
    VERIFY(paintedButton(6));
    button->enabled = false;
    ctx.Update(0);
    VERIFY(paintedButton(7));

    auto click = [&](Vec2 point) {
        ctx.OnMouseMove(point);
        ctx.OnMouseButton(MouseButton::Left, true, point, {});
        ctx.OnMouseButton(MouseButton::Left, false, point, {});
        for (int i = 0; i < 60; ++i) ctx.Update(1.0f / 60);
    };
    auto knobAt = [&](float x) {
        for (const auto& prim : ctx.Render().Prims()) {
            if (std::abs(prim.shape[0] - x) < 0.1f && std::abs(prim.shape[1] - 206) < 0.1f &&
                std::abs(prim.shape[2] - 4.8f) < 0.1f && std::abs(prim.shape[3] - 4.8f) < 0.1f)
                return true;
        }
        return false;
    };
    VERIFY(toggle->IsOn());
    VERIFY(knobAt(283.4f));
    click({298, 206}); // Formerly painted outside the 24 x 16 switch.
    VERIFY(toggle->IsOn());
    click({283, 206});
    VERIFY(!toggle->IsOn());
    VERIFY(knobAt(272.6f));
    click({273, 206});
    VERIFY(toggle->IsOn());
    VERIFY(CheckVariants(ctx.Root()));
#ifdef IDEX_TEST_NAVIGATION
    VERIFY(CheckNavigation());
#endif
    std::puts("Menu, variants, clipping, labels, button and switch passed");
    return 0;
}
