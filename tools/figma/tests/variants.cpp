#include "Variants.h"

bool CheckVariants(ideX::ui::Widget* parent) {
    auto* tree = figma_ui::Build(parent);
    return tree->id == "set:1" && tree->FindById("state:1") && tree->FindById("state:2") &&
           figma_ui::sourceCount == 3 && !figma_ui::missingCount;
}
