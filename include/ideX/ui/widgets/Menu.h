#pragma once

#include "ideX/ui/Popup.h"

#include <deque>
#include <memory>
#include <vector>

namespace ideX::ui {

class MenuBar;

// ---------------------------------------------------------------------------
// Menu: the content of a dropdown / context menu (a model, not a widget). It is
// shown by MenuPopup, which lives in the overlay only while open, so a Menu can be
// built at any time and shared.
//
//     auto menu = std::make_shared<Menu>();
//     menu->Add("Rename", [] { ... }, "F2");
//     menu->AddCheck("Show hidden", false, [](bool on) { ... });
//     menu->AddSeparator();
//     Menu& more = menu->AddSubmenu("More");
//     more.Add("Properties", [] { ... });
//     widget->contextMenu = menu;            // right click / Shift+F10 opens it
// ---------------------------------------------------------------------------
class Menu {
public:
    struct Item {
        std::string text;
        std::string shortcut;  // display only ("Ctrl+S")
        std::string icon;      // optional UTF-8 glyph
        std::function<void()> action;
        std::function<void(bool)> onToggle;
        bool checkable = false;
        bool checked = false;
        bool separator = false;
        bool enabled = true;
        std::unique_ptr<Menu> submenu;

        bool IsSelectable() const { return !separator && enabled; }
    };

    Item& Add(std::string text, std::function<void()> action = {}, std::string shortcut = {});
    Item& AddCheck(std::string text, bool checked, std::function<void(bool)> onToggle = {});
    void AddSeparator();
    Menu& AddSubmenu(std::string text);
    void Clear() { items.clear(); }

    std::deque<Item> items;  // deque: references returned by Add stay valid
};

// ---------------------------------------------------------------------------
// MenuPopup: shows a Menu in the overlay (spring open like every Popup). Hover or
// arrows move the gliding highlight, Enter / Space / click activate, Right opens a
// submenu, Left / Escape close one level. Removes itself after closing.
// ---------------------------------------------------------------------------
class MenuPopup : public Popup {
public:
    IDEX_WIDGET_TYPE(MenuPopup, Popup)

    MenuPopup(std::shared_ptr<Menu> root, Menu* menu);
    ~MenuPopup() override;

    Menu* GetMenu() const { return menu_; }
    int Highlighted() const { return highlight_; }
    void SetHighlight(int index);
    // Activates an item (runs the action / toggles / opens the submenu).
    void Activate(int index);
    MenuPopup* OpenSubmenu() const { return child_; }
    MenuPopup* ParentMenu() const { return parent_; }
    // Closes this popup and every submenu / parent menu of the same chain.
    void CloseChain();
    Rect ItemRect(int index) const;  // layout space
    int ItemAt(Vec2 local) const;

    MenuBar* bar = nullptr;  // set when opened from a menu bar (Left / Right switch menus)

    Vec2 ComputePosition(Vec2 size, Vec2 viewport) override;
    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    void OnMouseLeave() override;
    bool OnKeyDown(const KeyEvent& e) override;

private:
    void ShowSubmenu(int index, bool focus);
    void CloseChainFrom();  // this popup and its submenus
    int Step(int from, int dir) const;

    std::shared_ptr<Menu> root_;  // keeps the model alive while shown
    Menu* menu_;
    MenuPopup* parent_ = nullptr;
    MenuPopup* child_ = nullptr;
    int childIndex_ = -1;
    int parentItem_ = -1;  // submenus: the item of the parent they belong to
    int highlight_ = -1;
    bool pressedInside_ = false;
    Animated<float> highlightY_{0.0f};
    Animated<float> highlightA_{0.0f};
};

// Opens `menu` in the overlay of `ctx` next to `anchor` (screen rect) and focuses it.
// `owner` (optional) gets the focus back on close and does not count as an outside click.
MenuPopup* OpenMenu(Context& ctx, std::shared_ptr<Menu> menu, const Rect& anchor,
                    Placement placement = Placement::Below, Widget* owner = nullptr);
// Context menu at a screen point.
inline MenuPopup* OpenContextMenu(Context& ctx, std::shared_ptr<Menu> menu, Vec2 screenPos, Widget* owner = nullptr) {
    return OpenMenu(ctx, std::move(menu), Rect{screenPos, {0.0f, 0.0f}}, Placement::AtPoint, owner);
}

// ---------------------------------------------------------------------------
// MenuBar: a row of menu titles. Click (or Enter / Down when focused) opens a
// menu; while one is open, hovering another title or Left / Right switches.
//
//     auto* bar = root->Add<MenuBar>();
//     Menu& file = bar->AddMenu("File");
//     file.Add("Open...", [] { ... }, "Ctrl+O");
// ---------------------------------------------------------------------------
class MenuBar : public Widget {
public:
    IDEX_WIDGET_TYPE(MenuBar, Widget)
    friend class MenuPopup;

    MenuBar();
    ~MenuBar() override;

    Menu& AddMenu(std::string title);
    size_t MenuCount() const { return entries_.size(); }
    void OpenMenuAt(int index, bool focusFirst = false);
    void CloseMenus();
    int OpenIndex() const;
    int Highlighted() const { return highlight_; }
    // Opens the menu next to the open one (dir -1 / +1), used by MenuPopup's Left / Right.
    void OpenAdjacent(int dir);
    Rect TitleRect(int index) const;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    void OnMouseLeave() override;
    bool OnKeyDown(const KeyEvent& e) override;
    void OnFocusChanged(bool focused) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::MenuBar; }

private:
    struct Entry {
        std::string title;
        std::shared_ptr<Menu> menu;
    };
    int TitleAt(Vec2 local) const;
    std::vector<Entry> entries_;
    MenuPopup* popup_ = nullptr;
    int popupIndex_ = -1;
    int highlight_ = -1;
    int hover_ = -1;
    Animated<float> pillX_{0.0f};
    Animated<float> pillW_{0.0f};
    Animated<float> pillA_{0.0f};
};

} // namespace ideX::ui
