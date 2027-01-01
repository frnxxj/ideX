#pragma once

#include "ideX/ui/Widget.h"

#include <optional>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Label: static text. Transparent to the mouse by default.
// ---------------------------------------------------------------------------
class Label : public Widget {
public:
    IDEX_WIDGET_TYPE(Label, Widget)

    enum class Role : u8 { Body, Muted, Small, Large, Title };

    explicit Label(std::string text = {}, Role role = Role::Body);

    std::string text;
    Role role;
    float fontSize = 0.0f;           // 0 = from role / theme
    FontPtr font;                    // nullptr = theme font (bold for titles)
    std::optional<Color> color;      // nullopt = from role / theme
    TextAlign align = TextAlign::Left;
    TextVAlign valign = TextVAlign::Center;
    bool wrap = false;
    bool ellipsis = false;
    size_t maxLines = 0;  // 0 = no explicit limit

    // Line height, letter spacing, paragraph spacing. nullopt = Theme::textSpacing.
    std::optional<TextSpacing> spacing;

    float ResolvedFontSize() const;
    const TextSpacing& ResolvedSpacing() const;
    const FontPtr& ResolvedFont() const;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    AccessibleRole GetAccessibleRole() const override { return text.empty() ? AccessibleRole::None : AccessibleRole::Text; }
    std::string GetAccessibleName() const override { return accessibleName.empty() ? text : accessibleName; }

private:
    Animated<Color> color_{Colors::Transparent};
    bool colorInit_ = false;
    TextLayout layout_;  // measured once, reused for drawing until text / font / size / wrap / spacing change
};

} // namespace ideX::ui
