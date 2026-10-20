#include "Internal.h"

#include <unordered_map>

namespace ideX::ui {

namespace {

// Layouts of the strings widgets measure and draw every frame (button captions, tab titles, ...),
// so steady frames neither re-measure nor re-break any text. Two generations approximate LRU: when
// the current map is full it becomes the previous one, entries used again move back. UI code runs
// on one thread; the cache is per thread anyway.
class TextLayoutCache {
public:
    const TextLayout& Get(const FontPtr& font, float size, std::string_view text, float maxWidth) {
        const u64 key = Hash(font.get(), size, text, maxWidth);
        auto it = current_.find(key);
        if (it == current_.end()) {
            if (current_.size() >= kGenerationSize) {
                previous_.swap(current_);
                current_.clear();
            }
            auto old = previous_.find(key);
            if (old != previous_.end()) {
                it = current_.emplace(key, std::move(old->second)).first;
                previous_.erase(old);
            } else {
                it = current_.try_emplace(key).first;
            }
        }
        it->second.Update(font, size, text, maxWidth);  // no-op unless new (or a hash collision)
        return it->second;
    }

private:
    static constexpr size_t kGenerationSize = 1024;

    static u64 Hash(const void* font, float size, std::string_view text, float maxWidth) {
        u64 h = 1469598103934665603ull;
        auto add = [&h](const void* data, size_t n) {
            const unsigned char* b = static_cast<const unsigned char*>(data);
            for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
        };
        add(&font, sizeof(font));
        add(&size, sizeof(size));
        add(&maxWidth, sizeof(maxWidth));
        add(text.data(), text.size());
        return h;
    }

    std::unordered_map<u64, TextLayout> current_, previous_;
};

TextLayoutCache& LayoutCache() {
    static thread_local TextLayoutCache cache;
    return cache;
}

} // namespace

const TextLayout& CachedTextLayout(const FontPtr& font, float size, std::string_view text, float maxWidth) {
    return LayoutCache().Get(font, size, text, maxWidth);
}

Vec2 MeasureText(const FontPtr& font, float size, std::string_view text, float maxWidth) {
    if (!font) return {0.0f, size * 1.3f};
    if (text.empty()) return {0.0f, font->LineHeight(size)};
    return CachedTextLayout(font, size, text, maxWidth).Extent();
}

float LineHeight(const FontPtr& font, float size) { return font ? font->LineHeight(size) : size * 1.3f; }

void DrawTextIn(DrawList& dl, const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& paint,
                TextAlign align, TextVAlign valign, bool wrap, bool ellipsis) {
    if (!font || text.empty() || paint.IsFullyTransparent()) return;
    TextOptions o;
    o.align = align;
    o.valign = valign;
    o.wrap = wrap;
    o.ellipsis = ellipsis;
    dl.Text(CachedTextLayout(font, size, text, wrap && box.w > 0.0f ? box.w : 0.0f), box, paint, o);
}

void DrawFocusRing(DrawList& dl, const Rect& r, const CornerRadii& radii, const Theme& theme, float alpha) {
    if (alpha <= 0.01f) return;
    float w = theme.focusRingWidth;
    CornerRadii outer = radii + CornerRadii(w + 1.0f);
    dl.StrokeRect(r.Expanded(w + 1.0f), theme.focusRing.MultiplyAlpha(alpha), w, outer, StrokeAlign::Inside);
}

} // namespace ideX::ui
