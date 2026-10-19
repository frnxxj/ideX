#pragma once

#include "ideX/ui/Widget.h"

#include <vector>

namespace ideX::ui {

class TabHeader;

// ---------------------------------------------------------------------------
// Tabs: segmented header with a sliding (and stretching) selection pill, and a
// page area where pages cross-fade and slide in from the direction of travel.
//
//     auto* tabs = root->Add<Tabs>();
//     Widget* page = tabs->AddTab("Widgets");
//     page->Add<Button>("Hello");
// ---------------------------------------------------------------------------
class Tabs : public Widget {
public:
    IDEX_WIDGET_TYPE(Tabs, Widget)

    Tabs();

    // Adds a tab and returns its page (a Column container that fills the page area).
    Widget* AddTab(std::string title);
    size_t TabCount() const { return pages_.size(); }
    Widget* Page(size_t i) const { return i < pages_.size() ? pages_[i].page : nullptr; }

    int Selected() const { return selected_; }
    void Select(int index, bool animate = true);
    std::function<void(int)> onChange;

    void OnUpdate(float dt) override;

private:
    friend class TabHeader;
    friend class TabButton;
    struct PageState {
        Widget* page = nullptr;
        Animated<float> shown{0.0f};
    };

    TabHeader* header_ = nullptr;
    Widget* pageArea_ = nullptr;
    std::vector<PageState> pages_;
    int selected_ = -1;
    float direction_ = 1.0f;
};

} // namespace ideX::ui
