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
    const TextLayout& Get(const FontPtr& font, float size, std::string_view text, float maxWidth,
                          const TextSpacing& spacing) {
        const u64 key = Hash(font.get(), size, text, maxWidth, spacing);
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
        it->second.Update(font, size, text, maxWidth, spacing);  // no-op unless new (or a hash collision)
        return it->second;
    }

private:
    static constexpr size_t kGenerationSize = 1024;

    static u64 Hash(const void* font, float size, std::string_view text, float maxWidth, const TextSpacing& spacing) {
        u64 h = 1469598103934665603ull;
        auto add = [&h](const void* data, size_t n) {
            const unsigned char* b = static_cast<const unsigned char*>(data);
            for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
        };
        add(&font, sizeof(font));
        add(&size, sizeof(size));
        add(&maxWidth, sizeof(maxWidth));
        // Field by field: TextSpacing has padding bytes.
        add(&spacing.lineHeight.unit, sizeof(spacing.lineHeight.unit));
        add(&spacing.lineHeight.value, sizeof(spacing.lineHeight.value));
        add(&spacing.letterSpacing.unit, sizeof(spacing.letterSpacing.unit));
        add(&spacing.letterSpacing.value, sizeof(spacing.letterSpacing.value));
        add(&spacing.paragraphSpacing, sizeof(spacing.paragraphSpacing));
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

const TextLayout& CachedTextLayout(const FontPtr& font, float size, std::string_view text, float maxWidth,
                                   const TextSpacing& spacing) {
    return LayoutCache().Get(font, size, text, maxWidth, spacing);
}

Vec2 MeasureText(const FontPtr& font, float size, std::string_view text, float maxWidth, const TextSpacing& spacing) {
    if (!font) return {0.0f, spacing.lineHeight.Resolve(size, size * 1.3f)};
    if (text.empty()) return {0.0f, font->LineHeight(size, spacing)};
    return CachedTextLayout(font, size, text, maxWidth, spacing).Extent();
}

float TextLineHeight(const FontPtr& font, float size, const TextSpacing& spacing) {
    return font ? font->LineHeight(size, spacing) : spacing.lineHeight.Resolve(size, size * 1.3f);
}

void DrawTextIn(DrawList& dl, const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& paint,
                TextAlign align, TextVAlign valign, bool wrap, bool ellipsis, const TextSpacing& spacing) {
    if (!font || text.empty() || paint.IsFullyTransparent()) return;
    TextOptions o;
    o.align = align;
    o.valign = valign;
    o.wrap = wrap;
    o.ellipsis = ellipsis;
    dl.Text(CachedTextLayout(font, size, text, wrap && box.w > 0.0f ? box.w : 0.0f, spacing), box, paint, o);
}

void DrawFocusRing(DrawList& dl, const Rect& r, const CornerRadii& radii, const Theme& theme, float alpha) {
    if (alpha <= 0.01f) return;
    float w = theme.focusRingWidth;
    CornerRadii outer = radii + CornerRadii(w + 1.0f);
    dl.StrokeRect(r.Expanded(w + 1.0f), theme.focusRing.MultiplyAlpha(alpha), w, outer, StrokeAlign::Inside);
}

} // namespace ideX::ui
