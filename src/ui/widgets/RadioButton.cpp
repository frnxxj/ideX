#include "ideX/ui/widgets/RadioButton.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>

namespace ideX::ui {
namespace {
constexpr float kRadioSize = 18.0f;
constexpr float kRadioGap = 8.0f;

void CollectRadios(const Widget* w, std::vector<RadioButton*>& out) {
    for (auto& c : w->Children()) {
        if (c->IsRemoved()) continue;
        if (auto* rb = WidgetCast<RadioButton>(c.get())) out.push_back(rb);
        else if (!WidgetCast<RadioGroup>(c.get())) CollectRadios(c.get(), out);  // nested groups are separate
    }
}
} // namespace

// ===========================================================================
// RadioGroup
// ===========================================================================
RadioGroup::RadioGroup() { layout.gap = 6.0f; }

void RadioGroup::CollectButtons(std::vector<RadioButton*>& out) const {
    out.clear();
    CollectRadios(this, out);
}

RadioButton* RadioGroup::Button(int index) const {
    std::vector<RadioButton*> list;
    CollectButtons(list);
    return index >= 0 && index < int(list.size()) ? list[size_t(index)] : nullptr;
}

int RadioGroup::IndexOf(const RadioButton* button) const {
    std::vector<RadioButton*> list;
    CollectButtons(list);
    auto it = std::find(list.begin(), list.end(), button);
    return it == list.end() ? -1 : int(it - list.begin());
}

void RadioGroup::SetSelected(int index, bool notify) {
    std::vector<RadioButton*> list;
    CollectButtons(list);
    index = list.empty() ? -1 : std::clamp(index, -1, int(list.size()) - 1);
    if (index == selected_) return;
    selected_ = index;
    Invalidate();
    if (notify && onChange) onChange(selected_);
}

// ===========================================================================
// RadioButton
// ===========================================================================
RadioButton::RadioButton(std::string t) : text(std::move(t)) {
    focusable = true;
    cursor = Cursor::Hand;
}

RadioGroup* RadioButton::Group() const {
    for (Widget* p = Parent(); p; p = p->Parent())
        if (auto* g = WidgetCast<RadioGroup>(p)) return g;
    return nullptr;
}

int RadioButton::IndexInGroup() const {
    RadioGroup* g = Group();
    return g ? g->IndexOf(this) : -1;
}

bool RadioButton::IsChecked() const {
    RadioGroup* g = Group();
    return g && g->Selected() >= 0 && g->Selected() == g->IndexOf(this);
}

void RadioButton::Select() {
    if (RadioGroup* g = Group()) g->SetSelected(g->IndexOf(this));
}

void RadioButton::OnUpdate(float) {
    const Theme& t = GetTheme();
    state_.Update(*this);
    bool on = IsChecked();
    if (!init_) {
        dot_.Snap(on ? 1.0f : 0.0f);
        ring_.Snap(on ? 1.0f : 0.0f);
        init_ = true;
    }
    dot_.Set(on ? 1.0f : 0.0f, on ? t.springBouncy : Transition(t.durationFast, Easing::InCubic()));
    ring_.Set(on ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
}

Vec2 RadioButton::OnMeasure(Vec2) {
    const Theme& t = GetTheme();
    Vec2 ts = text.empty() ? Vec2{} : MeasureText(t.Font(), t.fontSize, text);
    return {kRadioSize + (text.empty() ? 0.0f : kRadioGap + ts.x), std::max(kRadioSize + 4.0f, ts.y)};
}

void RadioButton::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    Rect content = ContentRect();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    Vec2 c{content.x + kRadioSize * 0.5f, content.Center().y};
    float hover = state_.hover.Value();
    float press = state_.press.Value();
    float R = kRadioSize * 0.5f * (1.0f - 0.06f * press);
    if (hover > 0.01f) dl.FillCircle(c, R + 5.0f, t.hoverOverlay.MultiplyAlpha(hover));
    float ring = ring_.Value();
    dl.FillCircle(c, R, Color::Mix(t.control, t.accent, ring));
    dl.StrokeCircle(c, R - 0.75f, Color::Mix(Color::Mix(t.borderStrong, t.textMuted, hover * 0.5f), t.accent, ring), 1.5f);
    float dot = dot_.Value();
    if (dot > 0.01f) dl.FillCircle(c, std::max(0.0f, R * 0.42f * dot), t.onAccent);
    if (float f = state_.focus.Value(); f > 0.01f) dl.StrokeCircle(c, R + 3.0f, t.focusRing.MultiplyAlpha(f), t.focusRingWidth);
    if (!text.empty()) {
        Rect tr{content.x + kRadioSize + kRadioGap, content.y, std::max(0.0f, content.w - kRadioSize - kRadioGap), content.h};
        DrawTextIn(dl, t.Font(), t.fontSize, tr, text, IsEnabled() ? t.text : t.textDisabled);
    }
    if (alpha < 1.0f) dl.PopOpacity();
}

bool RadioButton::OnMouseDown(const MouseEvent& e) { return e.button == MouseButton::Left; }

void RadioButton::OnClick(const MouseEvent&) {
    Select();
    if (onClick) onClick();
}

bool RadioButton::OnKeyDown(const KeyEvent& e) {
    switch (e.key) {
    case Key::Space:
    case Key::Enter:
        if (!e.repeat) Select();
        return true;
    case Key::Up:
    case Key::Left:
    case Key::Down:
    case Key::Right: {
        // Arrows move the choice inside the group (wrapping), skipping disabled options.
        RadioGroup* g = Group();
        if (!g) return false;
        std::vector<RadioButton*> list;
        g->CollectButtons(list);
        int n = int(list.size());
        int i = g->IndexOf(this);
        int dir = (e.key == Key::Up || e.key == Key::Left) ? -1 : 1;
        for (int k = 0; k < n; ++k) {
            i = (i + dir + n) % n;
            RadioButton* rb = list[size_t(i)];
            if (rb->IsEnabled() && rb->visible) {
                if (Context* ctx = GetContext()) ctx->SetFocus(rb, true);
                g->SetSelected(i);
                break;
            }
        }
        return true;
    }
    default: return false;
    }
}

} // namespace ideX::ui
