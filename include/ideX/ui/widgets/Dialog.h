#pragma once

#include "Button.h"
#include "ideX/ui/Popup.h"

namespace ideX::ui {

class Label;
class Panel;

// ---------------------------------------------------------------------------
// Dialog: modal card in the overlay. The rest of the UI is blurred and dimmed and
// does not receive the mouse; Tab / Shift+Tab stay inside the dialog (focus trap),
// Escape closes it, focus returns to where it was. The card springs in.
//
//     auto* dlg = ctx.Overlay()->Add<Dialog>("Delete file?");
//     dlg->Add<Label>("This cannot be undone.");          // goes into the body
//     dlg->AddButton("Cancel");
//     dlg->AddButton("Delete", ButtonVariant::Danger, [] { ... });
//     dlg->Show();
// ---------------------------------------------------------------------------
class Dialog : public Popup {
public:
    IDEX_WIDGET_TYPE(Dialog, Popup)

    explicit Dialog(std::string title = {});

    float maxWidth = 440.0f;
    float backdropBlur = 10.0f;
    bool closeOnBackdropClick = false;
    bool removeOnClose = false;  // destroy the dialog once the close animation ends

    void SetTitle(std::string title);
    Widget* Body() const { return body_; }
    Widget* ButtonRow() const { return buttons_; }
    Widget* Card() const;
    Widget* ChildHost() override { return body_; }
    // Adds a button to the footer; `closes` closes the dialog after the action.
    Button* AddButton(std::string text, ButtonVariant variant = ButtonVariant::Secondary,
                      std::function<void()> action = {}, bool closes = true);

    // Opens the dialog and focuses its first focusable widget.
    void Show();

    Vec2 ComputePosition(Vec2 size, Vec2 viewport) override;
    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnArrange(const Rect& content) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool PaintsBackdrop() const override { return backdropBlur > 0.0f; }
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Dialog; }
    std::string GetAccessibleName() const override;

private:
    Panel* card_ = nullptr;
    Label* title_ = nullptr;
    Widget* body_ = nullptr;
    Widget* buttons_ = nullptr;
};

} // namespace ideX::ui
