#pragma once

#include "ideX/render/Texture.h"
#include "ideX/ui/Widget.h"

#include <optional>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Image: draws a texture with a fit mode, rounded corners and a tint.
// Natural size = texture size in DIPs (divided by `scale`).
//
//     row->Add<Image>("assets/photo.jpg", Image::Fit::Cover);      // decoded with ideX::Texture::FromFile
//     row->Add<Image>(ideX::Texture::FromFile(path, {.maxSize = 256}));
// ---------------------------------------------------------------------------
class Image : public Widget {
public:
    IDEX_WIDGET_TYPE(Image, Widget)

    enum class Fit : u8 {
        Stretch,  // fill the box, ignore aspect ratio
        Contain,  // whole image visible, letterboxed
        Cover,    // fill the box, crop the overflow
        None,     // natural size, centered
    };

    explicit Image(TexturePtr texture = nullptr, Fit fit = Fit::Contain);
    // Loads an image file (UTF-8 path) into an ideX::Texture; draws nothing when it cannot be decoded.
    explicit Image(std::string_view utf8Path, Fit fit = Fit::Contain);

    TexturePtr texture;
    Fit fit;
    Color tint = Colors::White;
    CornerRadii radius;
    float scale = 1.0f;  // texture pixels per DIP

    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
};

// ---------------------------------------------------------------------------
// Separator: hairline divider (horizontal in columns, vertical in rows).
// ---------------------------------------------------------------------------
class Separator : public Widget {
public:
    IDEX_WIDGET_TYPE(Separator, Widget)

    explicit Separator(bool vertical = false);

    bool vertical;
    float thickness = 1.0f;
    std::optional<Color> color;

    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
};

} // namespace ideX::ui
