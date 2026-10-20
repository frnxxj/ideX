#include "ideX/Integration.h"

#include "ideX/ui/Context.h"
#include "ideX/ui/Widget.h"

#include "../render/FontSystem.h"

#include <memory>
#include <vector>

namespace ideX {

namespace {

struct GlobalState {
    std::vector<std::unique_ptr<ui::Context>> owned;
    ui::Context* current = nullptr;
    FrameIO io;
    DrawData drawData;
};

GlobalState& G() {
    static GlobalState state;
    return state;
}

ui::Context& Current() {
    GlobalState& g = G();
    IX_ASSERT(g.current && "ideX: call ideX::CreateContext() first");
    return *g.current;
}

} // namespace

ui::Context* CreateContext() {
    GlobalState& g = G();
    g.owned.push_back(std::make_unique<ui::Context>());
    g.current = g.owned.back().get();
    return g.current;
}

void DestroyContext(ui::Context* ctx) {
    GlobalState& g = G();
    if (!ctx) ctx = g.current;
    if (!ctx) return;
    if (g.current == ctx) {
        g.current = nullptr;
        g.drawData = {};
    }
    std::erase_if(g.owned, [ctx](const std::unique_ptr<ui::Context>& c) { return c.get() == ctx; });
}

ui::Context* GetContext() { return G().current; }

void SetContext(ui::Context* ctx) {
    GlobalState& g = G();
    if (g.current != ctx) g.drawData = {};
    g.current = ctx;
}

FrameIO& GetIO() { return G().io; }

ui::Widget* GetRoot() { return Current().Root(); }

void NewFrame() {
    GlobalState& g = G();
    ui::Context& ctx = Current();
    g.drawData.valid = false;

    if (g.io.displaySize.x > 0.0f && g.io.displaySize.y > 0.0f)
        ctx.SetViewport(g.io.displaySize, g.io.pixelScale);
    ctx.Update(g.io.deltaTime);

    // The root fills the viewport; only real widgets (and popups) count as "UI under the mouse".
    auto isUi = [&ctx](const ui::Widget* w) { return w && w != ctx.Root() && w != ctx.Overlay(); };
    g.io.wantCaptureMouse = isUi(ctx.HoveredWidget()) || isUi(ctx.MouseCapture()) || ctx.IsDragging();
    g.io.wantCaptureKeyboard = ctx.Focused() != nullptr;
    g.io.needsRedraw = ctx.NeedsRedraw();
}

void Render() {
    GlobalState& g = G();
    ui::Context& ctx = Current();
    DrawData& d = g.drawData;
    d.lists[0] = &ctx.BackgroundDrawList();
    d.lists[1] = &ctx.Render();
    d.lists[2] = &ctx.ForegroundDrawList();
    d.listCount = 3;
    d.displaySize = ctx.ViewportSize();
    d.pixelScale = ctx.PixelScale();
    d.valid = true;
    // Glyphs that did not fit into the font atlas were dropped from this frame (the atlas grows after it
    // is rendered): on-demand hosts must draw once more. Lists recorded later (drawing after Render())
    // are covered by Renderer::WantsRedraw().
    if (FontSystem::Get().Full()) g.io.needsRedraw = true;
}

DrawData* GetDrawData() {
    DrawData& d = G().drawData;
    return d.valid ? &d : nullptr;
}

DrawList& GetBackgroundDrawList() { return Current().BackgroundDrawList(); }
DrawList& GetForegroundDrawList() { return Current().ForegroundDrawList(); }

} // namespace ideX
