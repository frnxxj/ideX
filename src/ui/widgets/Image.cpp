#include "ideX/ui/widgets/Image.h"

#include <algorithm>

namespace ideX::ui {

// ===========================================================================
// Image
// ===========================================================================
Image::Image(TexturePtr tex, Fit f) : texture(std::move(tex)), fit(f) { hitTestVisible = false; }

Image::Image(std::string_view utf8Path, Fit f) : Image(Texture::FromFile(utf8Path), f) {}

Vec2 Image::OnMeasure(Vec2) {
    if (!texture) return {};
    float s = scale > 0.0f ? scale : 1.0f;
    return {float(texture->Width()) / s, float(texture->Height()) / s};
}

void Image::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    if (!texture || texture->Width() <= 0 || texture->Height() <= 0) return;
    Rect box = ContentRect();
    if (box.IsEmpty()) return;
    float s = scale > 0.0f ? scale : 1.0f;
    Vec2 natural{float(texture->Width()) / s, float(texture->Height()) / s};
    Rect dst = box;
    Rect uv{0.0f, 0.0f, 1.0f, 1.0f};
    switch (fit) {
    case Fit::Stretch: break;
    case Fit::Contain: {
        float k = std::min(box.w / natural.x, box.h / natural.y);
        dst = Rect::FromCenter(box.Center(), natural * k);
        break;
    }
    case Fit::Cover: {
        // Crop through UVs so rounded corners stay on the visible box.
        float k = std::max(box.w / natural.x, box.h / natural.y);
        Vec2 shown = box.Size() / (natural * k);
        uv = {(1.0f - shown.x) * 0.5f, (1.0f - shown.y) * 0.5f, shown.x, shown.y};
        break;
    }
    case Fit::None: {
        dst = Rect::FromCenter(box.Center(), natural);
        Rect vis = dst.Intersect(box);
        if (vis.IsEmpty()) return;
        uv = {(vis.x - dst.x) / dst.w, (vis.y - dst.y) / dst.h, vis.w / dst.w, vis.h / dst.h};
        dst = vis;
        break;
    }
    }
    dl.Image(texture.get(), dst, uv, tint, radius.Fitted(dst.w, dst.h));
}

// ===========================================================================
// Separator
// ===========================================================================
Separator::Separator(bool v) : vertical(v) {
    hitTestVisible = false;
    layout.margin = v ? EdgeInsets(4.0f, 0.0f) : EdgeInsets(0.0f, 4.0f);
}

Vec2 Separator::OnMeasure(Vec2) { return vertical ? Vec2{thickness, 0.0f} : Vec2{0.0f, thickness}; }

void Separator::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = ContentRect();
    Color c = color ? *color : t.border;
    if (vertical) dl.FillRect({r.Center().x - thickness * 0.5f, r.y, thickness, r.h}, c);
    else dl.FillRect({r.x, r.Center().y - thickness * 0.5f, r.w, thickness}, c);
}

} // namespace ideX::ui
