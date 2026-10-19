// Headless monospace font for the UI tests, used only while track A's
// src/render/Font.cpp is not in the tree. Every code point is 0.5 em wide,
// lines are 1.25 em tall; that is enough to test caret math and layout.
#include "ideX/render/Font.h"

#include "ideX/core/Input.h"

#include <algorithm>
#include <cmath>

namespace ideX {

struct Font::Impl {};

namespace {
FontPtr& DefaultFont() {
    static FontPtr f;
    return f;
}
size_t Count(std::string_view s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); i = utf8::Next(s, i)) ++n;
    return n;
}
} // namespace

Font::Font() = default;
Font::~Font() = default;
FontPtr Font::LoadFromFile(const std::string&, int) { return FontPtr(new Font()); }
FontPtr Font::LoadFromMemory(std::vector<u8>, int) { return FontPtr(new Font()); }
void Font::SetDefault(FontPtr font) { DefaultFont() = std::move(font); }
const FontPtr& Font::Default() { return DefaultFont(); }
void Font::AddFallback(FontPtr) {}
const std::string& Font::FamilyName() const {
    static const std::string name = "StubMono";
    return name;
}
FontMetrics Font::GetMetrics(float size) const { return {size, size * 0.25f, size * 1.25f}; }
float Font::MeasureWidth(std::string_view text, float size) const { return float(Count(text)) * size * 0.5f; }
Vec2 Font::Measure(std::string_view text, float size, float) const {
    return {MeasureWidth(text, size), LineHeight(size)};
}
void Font::BreakLines(std::string_view text, float size, float, std::vector<TextLine>& out) const {
    out.push_back({0, text.size(), MeasureWidth(text, size)});
}
float Font::CaretOffset(std::string_view text, float size, size_t index) const {
    return MeasureWidth(text.substr(0, std::min(index, text.size())), size);
}
size_t Font::HitTest(std::string_view text, float size, float x) const {
    long n = std::lround(std::max(0.0f, x) / (size * 0.5f));
    size_t i = 0;
    for (long k = 0; k < n && i < text.size(); ++k) i = utf8::Next(text, i);
    return i;
}
Font::GlyphRef Font::FindGlyph(u32) const { return {}; }
float Font::KerningEm(u32, u32) const { return 0.0f; }

} // namespace ideX
