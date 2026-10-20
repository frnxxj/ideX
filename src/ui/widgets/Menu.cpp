#include "ideX/ui/widgets/Menu.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {
namespace {
constexpr float kMenuItemH = 28.0f;
constexpr float kMenuSeparatorH = 9.0f;
constexpr float kMenuPad = 4.0f;
constexpr float kMenuBarTitlePadX = 10.0f;
} // namespace

// ===========================================================================
// Menu (model)
// ===========================================================================
Menu::Item& Menu::Add(std::string text, std::function<void()> action, std::string shortcut) {
    Item& it = items.emplace_back();
    it.text = std::move(text);
    it.action = std::move(action);
    it.shortcut = std::move(shortcut);
    return it;
}

Menu::Item& Menu::AddCheck(std::string text, bool checked, std::function<void(bool)> onToggle) {
    Item& it = items.emplace_back();
    it.text = std::move(text);
    it.checkable = true;
    it.checked = checked;
    it.onToggle = std::move(onToggle);
    return it;
}

void Menu::AddSeparator() { items.emplace_back().separator = true; }

Menu& Menu::AddSubmenu(std::string text) {
    Item& it = items.emplace_back();
    it.text = std::move(text);
    it.submenu = std::make_unique<Menu>();
    return *it.submenu;
}

// ===========================================================================
// MenuPopup
// ===========================================================================
MenuPopup::MenuPopup(std::shared_ptr<Menu> root, Menu* menu) : root_(std::move(root)), menu_(menu) {
    focusable = true;
    layout.padding = EdgeInsets(kMenuPad);
}

MenuPopup::~MenuPopup() {
    if (parent_ && parent_->child_ == this) {
        parent_->child_ = nullptr;
        parent_->childIndex_ = -1;
    }
    if (child_ && child_->parent_ == this) child_->parent_ = nullptr;
    if (bar && bar->popup_ == this) bar->popup_ = nullptr;
}

MenuPopup* OpenMenu(Context& ctx, std::shared_ptr<Menu> menu, const Rect& anchor, Placement placement, Widget* owner) {
    if (!menu) return nullptr;
    Menu* m = menu.get();
    auto* p = ctx.Overlay()->Add<MenuPopup>(std::move(menu), m);
    p->owner = owner;
    p->Open(anchor, placement, placement == Placement::AtPoint ? 0.0f : 4.0f);
    ctx.SetFocus(p, false);
    return p;
}

void MenuPopup::CloseChain() {
    MenuPopup* top = this;
    while (top->parent_) top = top->parent_;
    for (MenuPopup* p = top; p; p = p->child_) p->Close();
}

int MenuPopup::Step(int from, int dir) const {
    int n = int(menu_->items.size());
    if (n == 0) return -1;
    int i = from;
    for (int k = 0; k < n; ++k) {
        i = i < 0 ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
        if (menu_->items[size_t(i)].IsSelectable()) return i;
    }
    return -1;
}

Rect MenuPopup::ItemRect(int index) const {
    Rect c = ContentRect();
    float y = c.y;
    for (int i = 0; i < index && i < int(menu_->items.size()); ++i)
        y += menu_->items[size_t(i)].separator ? kMenuSeparatorH : kMenuItemH;
    float h = index < int(menu_->items.size()) && menu_->items[size_t(index)].separator ? kMenuSeparatorH : kMenuItemH;
    return {c.x, y, c.w, h};
}

int MenuPopup::ItemAt(Vec2 p) const {
    Rect c = ContentRect();
    if (p.x < c.x || p.x > c.Right()) return -1;
    float y = c.y;
    for (int i = 0; i < int(menu_->items.size()); ++i) {
        float h = menu_->items[size_t(i)].separator ? kMenuSeparatorH : kMenuItemH;
        if (p.y >= y && p.y < y + h) return menu_->items[size_t(i)].IsSelectable() ? i : -1;
        y += h;
    }
    return -1;
}

void MenuPopup::SetHighlight(int index) {
    if (index == highlight_) return;
    highlight_ = index;
    if (index >= 0) {
        float y = ItemRect(index).y - ContentRect().y;
        if (highlightA_.Value() < 0.02f) highlightY_.Snap(y);
        else highlightY_.Set(y, GetTheme().springFast);
    }
    Invalidate();
}

void MenuPopup::ShowSubmenu(int index, bool focus) {
    if (child_ && childIndex_ == index) {
        if (focus && GetContext()) {
            GetContext()->SetFocus(child_, true);
            if (child_->highlight_ < 0) child_->SetHighlight(child_->Step(-1, 1));
        }
        return;
    }
    if (child_) child_->CloseChainFrom();
    child_ = nullptr;
    childIndex_ = -1;
    Context* ctx = GetContext();
    if (!ctx || index < 0 || !menu_->items[size_t(index)].submenu) return;
    auto* sub = ctx->Overlay()->Add<MenuPopup>(root_, menu_->items[size_t(index)].submenu.get());
    sub->parent_ = this;
    sub->parentItem_ = index;
    sub->owner = this;
    sub->bar = bar;
    Rect anchor = LocalToScreen().ApplyBounds(ItemRect(index));
    anchor.y -= kMenuPad;
    sub->Open(anchor, Placement::Right, 2.0f);
    child_ = sub;
    childIndex_ = index;
    if (focus) {
        ctx->SetFocus(sub, true);
        sub->SetHighlight(sub->Step(-1, 1));
    }
}

// Submenus follow the live layout of their parent (it may still be springing open).
Vec2 MenuPopup::ComputePosition(Vec2 size, Vec2 vp) {
    if (!parent_ || parentItem_ < 0) return Popup::ComputePosition(size, vp);
    Rect pb = parent_->Bounds();
    Rect item = parent_->ItemRect(parentItem_);
    Vec2 pos{pb.Right() + 2.0f, item.y - kMenuPad};
    if (pos.x + size.x > vp.x) pos.x = pb.x - 2.0f - size.x;  // flip to the left side
    pos.x = std::clamp(pos.x, 0.0f, std::max(0.0f, vp.x - size.x));
    pos.y = std::clamp(pos.y, 0.0f, std::max(0.0f, vp.y - size.y));
    return pos;
}

void MenuPopup::CloseChainFrom() {
    for (MenuPopup* p = this; p; p = p->child_) p->Close();
}

void MenuPopup::Activate(int index) {
    if (index < 0 || index >= int(menu_->items.size())) return;
    Menu::Item& it = menu_->items[size_t(index)];
    if (!it.IsSelectable()) return;
    if (it.submenu) {
        ShowSubmenu(index, true);
        return;
    }
    if (it.checkable) {
        it.checked = !it.checked;
        if (it.onToggle) it.onToggle(it.checked);
    }
    // Copy: the action may destroy the menu model.
    std::function<void()> action = it.action;
    CloseChain();
    if (action) action();
}

void MenuPopup::OnUpdate(float dt) {
    Popup::OnUpdate(dt);
    const Theme& t = GetTheme();
    highlightA_.Set(highlight_ >= 0 ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
    if (child_ && !child_->IsOpen()) {
        child_ = nullptr;
        childIndex_ = -1;
    }
    if (!IsOpen() && !visible) Remove();  // finished closing
}

Vec2 MenuPopup::OnMeasure(Vec2) {
    const Theme& t = GetTheme();
    const FontPtr& font = t.Font();
    float textW = 0.0f, shortcutW = 0.0f, h = 0.0f;
    bool anyIcon = false, anyCheck = false;
    for (const Menu::Item& it : menu_->items) {
        if (it.separator) {
            h += kMenuSeparatorH;
            continue;
        }
        h += kMenuItemH;
        textW = std::max(textW, MeasureText(font, t.fontSize, it.text).x);
        if (!it.shortcut.empty()) shortcutW = std::max(shortcutW, MeasureText(font, t.fontSizeSmall, it.shortcut).x);
        anyIcon |= !it.icon.empty();
        anyCheck |= it.checkable;
    }
    float lead = (anyIcon || anyCheck) ? 26.0f : 10.0f;
    float w = lead + textW + (shortcutW > 0.0f ? 28.0f + shortcutW : 0.0f) + 30.0f;
    return {std::max(w, 160.0f), h};
}

void MenuPopup::OnPaint(DrawList& dl) {
    Popup::OnPaint(dl);
    const Theme& t = GetTheme();
    const FontPtr& font = t.Font();
    Rect c = ContentRect();
    bool lead = false;
    for (const Menu::Item& it : menu_->items) lead |= it.checkable || !it.icon.empty();
    float textX = c.x + (lead ? 26.0f : 10.0f);

    float ha = highlightA_.Value();
    if (ha > 0.01f && highlight_ >= 0) {
        Rect hr{c.x, c.y + highlightY_.Value(), c.w, kMenuItemH};
        dl.FillRect(hr, t.accent.WithAlpha(0.85f * ha), CornerRadii(t.radius - 1.0f));
    }
    for (int i = 0; i < int(menu_->items.size()); ++i) {
        const Menu::Item& it = menu_->items[size_t(i)];
        Rect r = ItemRect(i);
        if (it.separator) {
            dl.FillRect({r.x + 6.0f, r.Center().y - 0.5f, r.w - 12.0f, 1.0f}, t.border);
            continue;
        }
        bool hl = i == highlight_ && ha > 0.5f;
        Color fg = !it.enabled ? t.textDisabled : hl ? t.onAccent : t.text;
        if (it.checkable && it.checked) {
            float x = c.x + 9.0f, y = r.Center().y;
            const Vec2 pts[] = {{x, y}, {x + 3.5f, y + 3.5f}, {x + 10.0f, y - 4.0f}};
            dl.Polyline(pts, hl ? t.onAccent : t.accent, StrokeStyle(1.8f, LineCap::Round, LineJoin::Round));
        } else if (!it.icon.empty()) {
            DrawTextIn(dl, font, t.fontSize, {c.x + 6.0f, r.y, 18.0f, r.h}, it.icon, fg, TextAlign::Center);
        }
        DrawTextIn(dl, font, t.fontSize, {textX, r.y, r.Right() - textX - 24.0f, r.h}, it.text, fg, TextAlign::Left,
                   TextVAlign::Center, false, true);
        if (!it.shortcut.empty())
            DrawTextIn(dl, font, t.fontSizeSmall, {r.x, r.y, r.w - 12.0f, r.h}, it.shortcut,
                       hl ? t.onAccent.WithAlpha(0.8f) : t.textMuted, TextAlign::Right);
        if (it.submenu) {
            Vec2 a{r.Right() - 12.0f, r.Center().y};
            const Vec2 pts[] = {a + Vec2{-2.0f, -4.0f}, a + Vec2{2.0f, 0.0f}, a + Vec2{-2.0f, 4.0f}};
            dl.Polyline(pts, fg, StrokeStyle(1.5f, LineCap::Round, LineJoin::Round));
        }
    }
}

bool MenuPopup::OnMouseDown(const MouseEvent& e) {
    pressedInside_ = e.button == MouseButton::Left || e.button == MouseButton::Right;
    return true;
}

bool MenuPopup::OnMouseMove(const MouseEvent& e) {
    int i = ItemAt(e.pos);
    if (i >= 0) {
        SetHighlight(i);
        if (menu_->items[size_t(i)].submenu) ShowSubmenu(i, false);
        else if (child_) {
            child_->CloseChainFrom();
            child_ = nullptr;
            childIndex_ = -1;
        }
    }
    return true;
}

bool MenuPopup::OnMouseUp(const MouseEvent& e) {
    // Release over an item activates it (also after press-and-drag from a menu bar title).
    if (pressedInside_ || e.button == MouseButton::Left) {
        int i = ItemAt(e.pos);
        if (i >= 0) Activate(i);
    }
    pressedInside_ = false;
    return true;
}

void MenuPopup::OnMouseLeave() {
    if (!child_) SetHighlight(-1);
}

bool MenuPopup::OnKeyDown(const KeyEvent& e) {
    switch (e.key) {
    case Key::Down: SetHighlight(Step(highlight_, 1)); return true;
    case Key::Up: SetHighlight(Step(highlight_, -1)); return true;
    case Key::Home: SetHighlight(Step(-1, 1)); return true;
    case Key::End: SetHighlight(Step(-1, -1)); return true;
    case Key::Enter:
    case Key::Space:
        if (!e.repeat) Activate(highlight_);
        return true;
    case Key::Right:
        if (highlight_ >= 0 && menu_->items[size_t(highlight_)].submenu) ShowSubmenu(highlight_, true);
        else if (bar) bar->OpenAdjacent(1);
        return true;
    case Key::Left:
        if (parent_) {
            Close();  // back to the parent (it gets the focus as our owner)
            if (GetContext()) GetContext()->SetFocus(parent_, true);
        } else if (bar) {
            bar->OpenAdjacent(-1);
        }
        return true;
    case Key::Escape:
        Close();
        if (parent_ && GetContext()) GetContext()->SetFocus(parent_, true);
        return true;
    case Key::Tab: CloseChain(); return false;
    default: return true;  // menus swallow other keys while open
    }
}

// ===========================================================================
// MenuBar
// ===========================================================================
MenuBar::MenuBar() {
    focusable = true;
    layout.padding = EdgeInsets(4.0f, 3.0f);
}

MenuBar::~MenuBar() {
    if (popup_) {
        popup_->bar = nullptr;
        popup_->owner = nullptr;
        popup_->CloseChain();
    }
}

Menu& MenuBar::AddMenu(std::string title) {
    entries_.push_back({std::move(title), std::make_shared<Menu>()});
    Invalidate();
    return *entries_.back().menu;
}

Rect MenuBar::TitleRect(int index) const {
    const Theme& t = GetTheme();
    Rect c = ContentRect();
    float x = c.x;
    for (int i = 0; i < int(entries_.size()); ++i) {
        float w = MeasureText(t.Font(), t.fontSize, entries_[size_t(i)].title).x + kMenuBarTitlePadX * 2.0f;
        if (i == index) return {x, c.y, w, c.h};
        x += w;
    }
    return {};
}

int MenuBar::TitleAt(Vec2 p) const {
    for (int i = 0; i < int(entries_.size()); ++i)
        if (TitleRect(i).Contains(p)) return i;
    return -1;
}

int MenuBar::OpenIndex() const { return popup_ && popup_->IsOpen() ? popupIndex_ : -1; }

void MenuBar::OpenMenuAt(int index, bool focusFirst) {
    Context* ctx = GetContext();
    if (!ctx || index < 0 || index >= int(entries_.size())) return;
    if (popup_ && popup_->IsOpen() && popupIndex_ == index) return;
    if (popup_) {
        popup_->bar = nullptr;
        popup_->owner = nullptr;
        popup_->CloseChain();
    }
    highlight_ = index;
    popupIndex_ = index;
    popup_ = OpenMenu(*ctx, entries_[size_t(index)].menu, LocalToScreen().ApplyBounds(TitleRect(index)), Placement::Below, this);
    if (popup_) {
        popup_->bar = this;
        if (focusFirst) popup_->SetHighlight(popup_->Highlighted() >= 0 ? popup_->Highlighted() : 0);
    }
    Invalidate();
}

void MenuBar::CloseMenus() {
    if (popup_) popup_->CloseChain();
}

void MenuBar::OpenAdjacent(int dir) {
    int n = int(entries_.size());
    if (n == 0) return;
    int cur = OpenIndex() >= 0 ? OpenIndex() : std::max(0, highlight_);
    OpenMenuAt((cur + dir + n) % n, true);
}

void MenuBar::OnUpdate(float) {
    const Theme& t = GetTheme();
    if (popup_ && !popup_->IsOpen()) popup_ = nullptr;
    int shown = OpenIndex() >= 0 ? OpenIndex() : (hover_ >= 0 ? hover_ : (IsFocused() ? highlight_ : -1));
    if (shown >= 0) {
        Rect r = TitleRect(shown);
        if (pillA_.Value() < 0.02f) {
            pillX_.Snap(r.x);
            pillW_.Snap(r.w);
        } else {
            pillX_.Set(r.x, t.springFast);
            pillW_.Set(r.w, t.springFast);
        }
    }
    pillA_.Set(shown >= 0 ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
}

Vec2 MenuBar::OnMeasure(Vec2 available) {
    const Theme& t = GetTheme();
    float w = 0.0f;
    for (const Entry& e : entries_) w += MeasureText(t.Font(), t.fontSize, e.title).x + kMenuBarTitlePadX * 2.0f;
    float h = TextLineHeight(t.Font(), t.fontSize) + 10.0f;
    return {std::isfinite(available.x) ? std::max(w, available.x) : w, h};
}

void MenuBar::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    Rect c = ContentRect();
    float a = pillA_.Value();
    if (a > 0.01f) {
        bool open = OpenIndex() >= 0;
        dl.FillRect({pillX_.Value(), c.y, pillW_.Value(), c.h}, open ? t.accent.WithAlpha(0.22f * a) : t.hoverOverlay.MultiplyAlpha(1.4f * a),
                    CornerRadii(t.radius));
    }
    for (int i = 0; i < int(entries_.size()); ++i) {
        Rect r = TitleRect(i);
        DrawTextIn(dl, t.Font(), t.fontSize, r, entries_[size_t(i)].title, i == OpenIndex() ? t.text : t.text.MultiplyAlpha(0.85f),
                   TextAlign::Center);
    }
    if (IsFocusVisible() && highlight_ >= 0 && OpenIndex() < 0)
        DrawFocusRing(dl, TitleRect(highlight_), CornerRadii(t.radius), t, 1.0f);
}

bool MenuBar::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    int i = TitleAt(e.pos);
    if (i < 0) return false;
    if (OpenIndex() == i) CloseMenus();
    else OpenMenuAt(i);
    return true;
}

bool MenuBar::OnMouseMove(const MouseEvent& e) {
    int i = TitleAt(e.pos);
    if (i != hover_) {
        hover_ = i;
        Invalidate();
    }
    // While a menu is open, hovering another title switches to it.
    if (i >= 0 && OpenIndex() >= 0 && OpenIndex() != i) OpenMenuAt(i);
    return false;
}

void MenuBar::OnMouseLeave() {
    hover_ = -1;
    Invalidate();
}

bool MenuBar::OnKeyDown(const KeyEvent& e) {
    int n = int(entries_.size());
    if (n == 0) return false;
    switch (e.key) {
    case Key::Left: highlight_ = (std::max(0, highlight_) - 1 + n) % n; Invalidate(); return true;
    case Key::Right: highlight_ = (highlight_ + 1) % n; Invalidate(); return true;
    case Key::Down:
    case Key::Enter:
    case Key::Space: OpenMenuAt(std::max(0, highlight_), true); return true;
    case Key::Home: highlight_ = 0; Invalidate(); return true;
    case Key::End: highlight_ = n - 1; Invalidate(); return true;
    default: return false;
    }
}

void MenuBar::OnFocusChanged(bool focused) {
    if (focused && highlight_ < 0) highlight_ = 0;
    Invalidate();
}

} // namespace ideX::ui
