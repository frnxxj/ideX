#include "Frame.h"

bool CheckNavigation() {
    using namespace ideX;
    using namespace ideX::ui;
    ui::Context ctx;
    ctx.SetViewport(figma_ui::size, 1);
    auto* row = figma_ui::Build(ctx.Root());
    auto* home = row->FindById<Button>("1:6");
    auto* help = row->FindById<Button>("1:9");
    if (!home || !help || home->onClick || home->GetAccessibleName() != "Home" ||
        home->GetAccessibleRole() != AccessibleRole::Button || !figma_ui::SkinsAvailable()) return false;
    row->layout.width = Length::Fill();
    ctx.Update(0);
    if (home->Bounds().x != 120 || help->Bounds().x != 392) return false;
    ctx.SetViewport({382.4f, figma_ui::size.y}, 1);
    ctx.Update(0);
    if (help->Bounds().Right() >= 382.4f || home->Bounds().w != 58) return false;
    // A changed caption must remeasure the live label and keep its button identity.
    home->text = "Homepage";
    ctx.SetViewport({600, figma_ui::size.y}, 1);
    ctx.Update(0);
    if (home->GetAccessibleName() != "Homepage" || home->Bounds().w <= 58 ||
        ctx.HitTest(home->Bounds().Center()) != home || ctx.Render().Prims().empty()) return false;
    home->text = "Home";
    ctx.SetViewport(figma_ui::size, 1);
    ctx.Update(0);
    return home->Bounds().x == 120 && help->Bounds().x == 392 && row->layout.gap == 20;
}
