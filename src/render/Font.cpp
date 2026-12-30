#include "FontSystem.h"
#include "TextShaping.h"

#include "../../third_party/harfbuzz/src/hb.h"
#include "../../third_party/harfbuzz/src/hb-ot.h"

#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>

#include FT_ADVANCES_H

namespace ideX {

// ===========================================================================
// Font::Impl
// ===========================================================================
u32 Font::Impl::GlyphIndex(u32 cp) const {
    auto it = charToGlyph.find(cp);
    if (it != charToGlyph.end()) return it->second;
    u32 g = FT_Get_Char_Index(face, cp);
    charToGlyph.emplace(cp, g);
    return g;
}

float Font::Impl::AdvanceEm(u32 glyph) const {
    auto it = advances.find(glyph);
    if (it != advances.end()) return it->second;
    FT_Fixed adv = 0;
    if (FT_Get_Advance(face, glyph, FT_LOAD_NO_SCALE, &adv) != 0) adv = 0;
    float em = float(adv) / unitsPerEm;
    advances.emplace(glyph, em);
    return em;
}

// ===========================================================================
// Font
// ===========================================================================
namespace {
FontPtr& DefaultFontStorage() {
    // Intentionally leaked (like the FontSystem) so static destruction order never matters.
    static FontPtr* font = new FontPtr();
    return *font;
}

// Looks `cp` up in `font` and its fallbacks; false when no face has it.
bool FindInChain(const Font& font, u32 cp, Font::GlyphRef& out, int depth) {
    const Font::Impl* impl = font.GetImpl();
    if (u32 g = impl->GlyphIndex(cp)) {
        out = {const_cast<Font*>(&font), g, impl->AdvanceEm(g)};
        return true;
    }
    if (depth >= 8) return false;  // guards against fallback cycles
    for (const FontPtr& fb : impl->fallbacks)
        if (fb && FindInChain(*fb, cp, out, depth + 1)) return true;
    return false;
}
} // namespace

Font::Font() : impl_(std::make_unique<Impl>()) {}

Font::~Font() {
    if (impl_->hbFont) hb_font_destroy(impl_->hbFont);
    if (impl_->hbFace) hb_face_destroy(impl_->hbFace);
    if (impl_->hbBlob) hb_blob_destroy(impl_->hbBlob);
    if (impl_->face) FT_Done_Face(impl_->face);
}

FontPtr Font::LoadFromFile(const std::string& utf8Path, int faceIndex) {
    // The path is UTF-8: going through std::filesystem::path keeps non-ASCII characters intact on
    // Windows, where fopen() would interpret the bytes in the ANSI code page.
    std::ifstream file(std::filesystem::path(reinterpret_cast<const char8_t*>(utf8Path.c_str())),
                       std::ios::binary | std::ios::ate);
    if (!file) return nullptr;
    std::streamoff size = file.tellg();
    if (size <= 0) return nullptr;
    std::vector<u8> data(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(data.data()), std::streamsize(size))) return nullptr;
    return LoadFromMemory(std::move(data), faceIndex);
}

FontPtr Font::LoadFromMemory(std::vector<u8> data, int faceIndex) {
    if (data.empty()) return nullptr;
    FontPtr font(new Font());
    Impl& im = *font->impl_;
    im.data = std::move(data);
    FT_Face face = nullptr;
    if (FT_New_Memory_Face(FontSystem::Get().Library(), im.data.data(), FT_Long(im.data.size()), faceIndex, &face) != 0)
        return nullptr;
    if (!FT_IS_SCALABLE(face)) {
        FT_Done_Face(face);
        return nullptr;
    }
    FT_Select_Charmap(face, FT_ENCODING_UNICODE);
    im.face = face;
    im.family = face->family_name ? face->family_name : "";
    im.unitsPerEm = face->units_per_EM > 0 ? float(face->units_per_EM) : 1000.0f;
    float asc = float(face->ascender), desc = float(-face->descender);
    if (asc <= 0.0f && desc <= 0.0f) {
        asc = 0.8f * im.unitsPerEm;
        desc = 0.2f * im.unitsPerEm;
    }
    im.ascentEm = asc / im.unitsPerEm;
    im.descentEm = desc / im.unitsPerEm;
    im.lineGapEm = std::max(0.0f, float(face->height) - asc - desc) / im.unitsPerEm;
    im.hasKerning = FT_HAS_KERNING(face) != 0;
    im.id = FontSystem::Get().NextFontId();
    // HarfBuzz reads the same bytes through its own OpenType loader (zero-copy; `data` never moves).
    // Its scale stays at the default (units per em): shaped positions are scaled by size / upem.
    im.hbBlob = hb_blob_create(reinterpret_cast<const char*>(im.data.data()), unsigned(im.data.size()),
                               HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    im.hbFace = hb_face_create(im.hbBlob, unsigned(faceIndex));
    im.hbFont = hb_font_create(im.hbFace);
    hb_font_set_scale(im.hbFont, int(im.unitsPerEm), int(im.unitsPerEm));
    im.hasColorLayers = hb_ot_color_has_layers(im.hbFace) && hb_ot_color_has_palettes(im.hbFace);
    return font;
}

void Font::SetDefault(FontPtr font) { DefaultFontStorage() = std::move(font); }

const FontPtr& Font::Default() { return DefaultFontStorage(); }

static std::atomic<u64> fallbackRevision{0};

u64 Font::FallbackRevision() { return fallbackRevision.load(std::memory_order_relaxed); }

void Font::AddFallback(FontPtr fallback) {
    if (!fallback || fallback.get() == this) return;
    impl_->fallbacks.push_back(std::move(fallback));
    fallbackRevision.fetch_add(1, std::memory_order_relaxed);
}

const std::string& Font::FamilyName() const { return impl_->family; }

FontMetrics Font::GetMetrics(float size) const {
    FontMetrics m;
    m.ascent = impl_->ascentEm * size;
    m.descent = impl_->descentEm * size;
    m.lineHeight = (impl_->ascentEm + impl_->descentEm + impl_->lineGapEm) * size;
    return m;
}

Font::GlyphRef Font::FindGlyph(u32 codepoint) const {
    Impl& im = *impl_;
    if (const u64 revision = FallbackRevision(); im.resolvedRevision != revision) {
        im.resolved.clear();
        im.asciiResolved = {};
        im.resolvedRevision = revision;
    }
    if (codepoint < 128 && im.asciiResolved[codepoint].font) return im.asciiResolved[codepoint];
    if (codepoint >= 128) {
        auto it = im.resolved.find(codepoint);
        if (it != im.resolved.end()) return it->second;
    }
    GlyphRef r;
    if (!FindInChain(*this, codepoint, r, 0)) {
        // Nothing has it: draw this font's .notdef box.
        r = {const_cast<Font*>(this), 0, im.AdvanceEm(0)};
    }
    if (codepoint < 128) im.asciiResolved[codepoint] = r;
    else im.resolved.emplace(codepoint, r);
    return r;
}

float Font::KerningEm(u32 leftGlyph, u32 rightGlyph) const {
    Impl& im = *impl_;
    if (!im.hasKerning) return 0.0f;
    u64 key = (u64(leftGlyph) << 32) | rightGlyph;
    auto it = im.kerning.find(key);
    if (it != im.kerning.end()) return it->second;
    FT_Vector k{};
    float em = 0.0f;
    if (FT_Get_Kerning(im.face, leftGlyph, rightGlyph, FT_KERNING_UNSCALED, &k) == 0) em = float(k.x) / im.unitsPerEm;
    im.kerning.emplace(key, em);
    return em;
}

float Font::MeasureWidth(std::string_view text, float size, const TextSpacing& spacing) const {
    text::ParagraphShaper& shaper = text::ThreadShaper();
    shaper.Analyze(*this, text, size, spacing.letterSpacing.Resolve(size));
    return shaper.Width();
}

namespace {

struct BreakScratch {
    std::vector<TextLine> lines;          // Font::Measure
    std::vector<PositionedGlyph> glyphs;  // Font::CaretOffset / HitTest
};
BreakScratch& GetBreakScratch() {
    static thread_local BreakScratch s;
    return s;
}

// Lines of `text` ('\n' breaks, `maxWidth` > 0 wraps greedily at runs of spaces; a word longer than the
// line is split between code points). Every paragraph is shaped once; the shaped advances drive the
// wrapping, and the glyphs of each line (visual order, appended to `glyphs` when non-null) reuse the
// paragraph's shaping where the line boundaries allow it. Line tops advance by `lineHeight`, plus the
// paragraph spacing after every '\n'. Returns the height of the block.
float BreakText(const Font& font, std::string_view text, float size, float maxWidth, const TextSpacing& spacing,
                std::vector<TextLine>& out, std::vector<PositionedGlyph>* glyphs) {
    out.clear();
    if (glyphs) glyphs->clear();
    text::ParagraphShaper& shaper = text::ThreadShaper();
    const float letterSpacing = spacing.letterSpacing.Resolve(size);
    const float lineHeight = font.LineHeight(size, spacing);
    float top = 0.0f;
    size_t pos = 0;
    for (;;) {
        size_t nl = text.find('\n', pos);
        size_t paraEnd = nl == std::string_view::npos ? text.size() : nl;
        size_t contentEnd = paraEnd;
        if (contentEnd > pos && text[contentEnd - 1] == '\r') --contentEnd;
        std::string_view para = text.substr(pos, contentEnd - pos);

        shaper.Analyze(font, para, size, letterSpacing);
        const std::vector<text::ShapedChar>& chars = shaper.Chars();
        const bool rtl = (shaper.ParagraphLevel() & 1) != 0;
        // Emits the line with paragraph byte range [b, e).
        auto emit = [&](size_t b, size_t e, float w) {
            TextLine line{pos + b, pos + e, std::max(0.0f, w)};
            line.top = top;
            top += lineHeight;
            line.rtl = rtl;
            if (glyphs) {
                line.glyphBegin = u32(glyphs->size());
                shaper.ShapeLine(b, e, u32(pos), *glyphs);
                line.glyphEnd = u32(glyphs->size());
            }
            out.push_back(line);
        };

        if (maxWidth <= 0.0f) {
            emit(0, para.size(), shaper.Width());
        } else {
            constexpr size_t npos = std::string_view::npos;
            size_t lineBegin = 0;
            float lineX0 = 0.0f;
            size_t breakEnd = npos, breakNext = npos;  // line end before / next line start after a space run
            float breakWidth = 0.0f, breakNextX = 0.0f;
            float contentRight = 0.0f;  // right edge of the last non-space character on the current line
            bool prevSpace = false;
            for (const text::ShapedChar& c : chars) {
                const size_t b = c.begin, e = c.end;
                const float x = c.x, adv = c.advance;
                bool isSpace = c.cp == ' ' || c.cp == '\t' || c.cp == 0x3000;
                if (isSpace) {
                    if (!prevSpace) {
                        breakEnd = b;
                        breakWidth = x - lineX0;
                    }
                    breakNext = e;
                    breakNextX = x + adv;
                    prevSpace = true;
                    continue;  // trailing spaces never overflow
                }
                prevSpace = false;
                // Zero-advance characters (marks, the tail of a ligature) never start a line.
                if (x + adv - lineX0 > maxWidth && b > lineBegin && adv > 0.0f) {
                    if (breakEnd != npos && breakEnd > lineBegin) {
                        emit(lineBegin, breakEnd, breakWidth);
                        lineBegin = breakNext;
                        lineX0 = breakNextX;
                    } else {
                        emit(lineBegin, b, x - lineX0);
                        lineBegin = b;
                        lineX0 = x;
                    }
                    breakEnd = breakNext = npos;
                    // The word that moved down may still be too long for a whole line.
                    if (x + adv - lineX0 > maxWidth && b > lineBegin) {
                        emit(lineBegin, b, x - lineX0);
                        lineBegin = b;
                        lineX0 = x;
                    }
                }
                contentRight = x + adv;
            }
            emit(lineBegin, para.size(), contentRight - lineX0);
        }

        if (nl == std::string_view::npos) break;
        top += spacing.paragraphSpacing;  // only between paragraphs: never after the last one
        pos = nl + 1;
    }
    return top;
}

// --- Caret geometry on one laid out line (glyphs in visual order) ------------------------------------
size_t CountChars(std::string_view s, size_t b, size_t e) {
    size_t n = 0;
    for (size_t i = b; i < e && i < s.size(); i = utf8::Next(s, i)) ++n;
    return n;
}

size_t AdvanceChars(std::string_view s, size_t b, size_t k, size_t e) {
    size_t i = b;
    for (; k > 0 && i < e && i < s.size(); --k) i = utf8::Next(s, i);
    return std::min(i, e);
}

// End of the cluster starting at `cs`: the next cluster start on the line, else the line end.
size_t ClusterEnd(std::span<const PositionedGlyph> g, size_t cs, size_t lineEnd) {
    size_t ce = lineEnd;
    for (const PositionedGlyph& p : g)
        if (p.cluster > cs && p.cluster < ce) ce = p.cluster;
    return ce;
}

// Horizontal extent of the glyphs of cluster `cs` (pen positions and advances).
void ClusterBox(std::span<const PositionedGlyph> g, size_t cs, float& x0, float& x1, bool& rtl) {
    x0 = 1e30f;
    x1 = -1e30f;
    rtl = false;
    for (const PositionedGlyph& p : g) {
        if (p.cluster != cs) continue;
        if (x1 < x0) rtl = p.rtl;
        x0 = std::min(x0, p.x);
        x1 = std::max(x1, p.x + p.advance);
    }
    if (x1 < x0) x0 = x1 = 0.0f;
}

float CaretXInLine(std::string_view text, const TextLine& line, std::span<const PositionedGlyph> g, size_t index) {
    if (g.empty()) return 0.0f;
    index = std::max(index, line.begin);
    float x0, x1;
    bool rtl;
    if (index >= line.end) {
        // After the logically last cluster: its trailing edge.
        size_t last = 0;
        for (const PositionedGlyph& p : g) last = std::max<size_t>(last, p.cluster);
        ClusterBox(g, last, x0, x1, rtl);
        return rtl ? x0 : x1;
    }
    size_t cs = 0;
    bool found = false;
    for (const PositionedGlyph& p : g) {
        if (p.cluster <= index && (!found || p.cluster > cs)) {
            cs = p.cluster;
            found = true;
        }
    }
    if (!found) {  // before the first cluster
        cs = ~size_t(0);
        for (const PositionedGlyph& p : g) cs = std::min<size_t>(cs, p.cluster);
        index = cs;
    }
    const size_t ce = ClusterEnd(g, cs, line.end);
    ClusterBox(g, cs, x0, x1, rtl);
    const size_t n = std::max<size_t>(1, CountChars(text, cs, ce));
    const float f = float(CountChars(text, cs, index)) / float(n);  // inside a ligature: interpolated
    return rtl ? x1 - (x1 - x0) * f : x0 + (x1 - x0) * f;
}

size_t HitTestInLine(std::string_view text, const TextLine& line, std::span<const PositionedGlyph> g, float x) {
    if (g.empty()) return line.begin;
    // Clusters in visual order: the first one whose right edge is past `x` (else the last one).
    size_t pick = g.size() - 1;
    for (size_t i = 0; i < g.size(); ++i) {
        if (x < g[i].x + g[i].advance) {
            pick = i;
            break;
        }
    }
    const size_t cs = g[pick].cluster;
    float x0, x1;
    bool rtl;
    ClusterBox(g, cs, x0, x1, rtl);
    const size_t ce = ClusterEnd(g, cs, line.end);
    const size_t n = CountChars(text, cs, ce);
    const float t = x1 > x0 ? Clamp((x - x0) / (x1 - x0), 0.0f, 1.0f) : 0.0f;
    const size_t k = size_t(std::lround((rtl ? 1.0f - t : t) * float(n)));
    return AdvanceChars(text, cs, k, ce);
}

} // namespace

float LayoutRun(const Font& font, std::string_view text, float size, std::vector<PositionedGlyph>& out,
                float letterSpacing) {
    out.clear();
    text::ParagraphShaper& shaper = text::ThreadShaper();
    shaper.Analyze(font, text, size, letterSpacing);
    return shaper.ShapeLine(0, text.size(), 0, out);
}

Vec2 Font::Measure(std::string_view text, float size, float maxWidth, const TextSpacing& spacing) const {
    std::vector<TextLine>& lines = GetBreakScratch().lines;
    float h = BreakText(*this, text, size, maxWidth, spacing, lines, nullptr);
    float w = 0.0f;
    for (const TextLine& l : lines) w = std::max(w, l.width);
    return {w, h};
}

void Font::BreakLines(std::string_view text, float size, float maxWidth, std::vector<TextLine>& out,
                      const TextSpacing& spacing) const {
    BreakText(*this, text, size, maxWidth, spacing, out, nullptr);
}

float Font::CaretOffset(std::string_view text, float size, size_t index, const TextSpacing& spacing) const {
    std::vector<PositionedGlyph>& g = GetBreakScratch().glyphs;
    LayoutRun(*this, text, size, g, spacing.letterSpacing.Resolve(size));
    return CaretXInLine(text, TextLine{0, text.size()}, g, index);
}

size_t Font::HitTest(std::string_view text, float size, float x, const TextSpacing& spacing) const {
    std::vector<PositionedGlyph>& g = GetBreakScratch().glyphs;
    LayoutRun(*this, text, size, g, spacing.letterSpacing.Resolve(size));
    return std::min(HitTestInLine(text, TextLine{0, text.size()}, g, x), text.size());
}

// ===========================================================================
// TextLayout
// ===========================================================================
void TextLayout::Set(const FontPtr& font, float size, std::string_view text, float maxWidth,
                     const TextSpacing& spacing) {
    fallbackRevision_ = Font::FallbackRevision();
    font_ = font;
    size_ = size;
    maxWidth_ = maxWidth;
    spacing_ = spacing;
    text_.assign(text.data(), text.size());
    lines_.clear();
    glyphs_.clear();
    if (!font || !(size > 0.0f)) {
        lineHeight_ = 0.0f;
        extent_ = {};
        return;
    }
    lineHeight_ = font->LineHeight(size, spacing);
    float h = BreakText(*font, text_, size, maxWidth, spacing, lines_, &glyphs_);
    float w = 0.0f;
    for (const TextLine& l : lines_) w = std::max(w, l.width);
    extent_ = {w, h};
}

bool TextLayout::Update(const FontPtr& font, float size, std::string_view text, float maxWidth,
                        const TextSpacing& spacing) {
    if (Matches(font, size, text, maxWidth, spacing)) return false;
    Set(font, size, text, maxWidth, spacing);
    return true;
}

void TextLayout::Clear() {
    font_.reset();
    size_ = maxWidth_ = lineHeight_ = 0.0f;
    spacing_ = {};
    text_.clear();
    extent_ = {};
    lines_.clear();
    glyphs_.clear();
}

size_t TextLayout::LineOf(size_t index) const {
    for (size_t i = 0; i + 1 < lines_.size(); ++i)
        if (index < lines_[i + 1].begin) return i;
    return lines_.empty() ? 0 : lines_.size() - 1;
}

size_t TextLayout::LineAtY(float y) const {
    // A point in the paragraph spacing gap belongs to the line above it.
    for (size_t i = 0; i + 1 < lines_.size(); ++i)
        if (y < lines_[i + 1].top) return i;
    return lines_.empty() ? 0 : lines_.size() - 1;
}

float TextLayout::CaretX(size_t index) const {
    if (lines_.empty()) return 0.0f;
    const TextLine& l = lines_[LineOf(index)];
    return CaretXInLine(text_, l, std::span<const PositionedGlyph>(glyphs_.data() + l.glyphBegin, l.glyphEnd - l.glyphBegin),
                        index);
}

size_t TextLayout::HitTest(float x, size_t line) const {
    if (lines_.empty()) return 0;
    const TextLine& l = lines_[std::min(line, lines_.size() - 1)];
    return HitTestInLine(text_, l, std::span<const PositionedGlyph>(glyphs_.data() + l.glyphBegin, l.glyphEnd - l.glyphBegin),
                         x);
}

// ===========================================================================
// FontSystem
// ===========================================================================
namespace {
u64 GlyphKey(u32 fontId, u32 glyph, int sizeQ, int subpixel) {
    return (u64(fontId & 0xFFFFF) << 44) | (u64(glyph & 0xFFFFF) << 24) | (u64(u32(sizeQ) & 0x3FFFFF) << 2) |
           u64(subpixel & 3);
}
} // namespace

FontSystem& FontSystem::Get() {
    // Leaked on purpose: fonts held in statics may be destroyed after any static FontSystem would be.
    static FontSystem* system = new FontSystem();
    return *system;
}

FontSystem::FontSystem() {
    FT_Init_FreeType(&library_);
    pixels_.assign(size_t(size_) * size_, 0);
    bandVersion_.assign(size_t(size_ / kBandHeight), version_);
}

FontSystem::~FontSystem() {
    if (library_) FT_Done_FreeType(library_);
}

float FontSystem::QuantizeSize(float sizePx) {
    sizePx = Clamp(sizePx, 1.0f, 1024.0f);
    if (sizePx <= 32.0f) return std::round(sizePx * 4.0f) * 0.25f;
    if (sizePx <= 128.0f) return std::round(sizePx);
    return std::round(sizePx * 0.25f) * 4.0f;
}

void FontSystem::NewFrame() {
    if (full_ && size_ < kMaxAtlasSize) Grow();
    full_ = false;
    ++frame_;
}

void FontSystem::Grow() {
    const int oldSize = size_;
    size_ = std::min(size_ * 2, kMaxAtlasSize);
    std::vector<u8> pixels(size_t(size_) * size_, 0);
    for (int y = 0; y < oldSize; ++y)
        std::memcpy(&pixels[size_t(y) * size_], &pixels_[size_t(y) * oldSize], size_t(oldSize));
    pixels_.swap(pixels);
    // Shelves keep their place and can now extend to the new width; UVs shrink with the texture.
    const float k = float(oldSize) / float(size_);
    for (auto& [key, g] : glyphs_) {
        g.u0 *= k;
        g.v0 *= k;
        g.u1 *= k;
        g.v1 *= k;
    }
    ++version_;
    bandVersion_.assign(size_t(size_ / kBandHeight), version_);
    ++generation_;
}

void FontSystem::MarkDirty(int y, int h) {
    ++version_;
    const int b0 = y / kBandHeight, b1 = std::min((y + h - 1) / kBandHeight, size_ / kBandHeight - 1);
    for (int b = b0; b <= b1; ++b) bandVersion_[size_t(b)] = version_;
}

bool FontSystem::Allocate(int w, int h, int& outX, int& outY, u32& outShelf) {
    // Each allocation keeps a 1 px empty gutter on its right and bottom; the atlas has a 1 px
    // empty border on top / left, so every glyph is surrounded by transparent texels.
    const int pw = w + 1, ph = h + 1;
    Shelf* best = nullptr;
    for (Shelf& s : shelves_) {
        if (s.height < ph || s.x + pw > size_) continue;
        if (!best || s.height < best->height) best = &s;
    }
    // Avoid wasting a tall shelf on a small glyph while there is still room for a new one.
    int newHeight = (ph + 3) & ~3;
    bool canOpen = nextShelfY_ + newHeight <= size_;
    if (!best || (canOpen && best->height > ph + ph / 2 + 4)) {
        if (canOpen) {
            shelves_.push_back({nextShelfY_, newHeight, 1});
            nextShelfY_ += newHeight;
            best = &shelves_.back();
        } else if (!best) {
            if (pw > size_ - 1 || !EvictShelf(ph)) return false;
            return Allocate(w, h, outX, outY, outShelf);
        }
    }
    outX = best->x;
    outY = best->y;
    outShelf = u32(best - shelves_.data());
    best->x += pw;
    best->lastUsed = frame_;
    return true;
}

// Clears the least recently used shelf that is at least `height` tall and not used by the current frame.
bool FontSystem::EvictShelf(int height) {
    Shelf* victim = nullptr;
    for (Shelf& s : shelves_) {
        if (s.height < height || s.lastUsed >= frame_) continue;
        if (!victim || s.lastUsed < victim->lastUsed ||
            (s.lastUsed == victim->lastUsed && s.height < victim->height))
            victim = &s;
    }
    if (!victim) return false;
    for (u64 key : victim->keys) glyphs_.erase(key);
    victim->keys.clear();
    victim->x = 1;
    for (int row = 0; row < victim->height; ++row)
        std::memset(&pixels_[size_t(victim->y + row) * size_], 0, size_t(size_));
    MarkDirty(victim->y, victim->height);
    ++generation_;
    return true;
}

const AtlasGlyph* FontSystem::GetGlyph(const Font::Impl& font, u32 glyphIndex, float sizePx, int subpixel) {
    float q = QuantizeSize(sizePx);
    int sizeQ = int(q * 4.0f + 0.5f);
    subpixel = Clamp(subpixel, 0, kSubpixelBins - 1);
    u64 key = GlyphKey(font.id, glyphIndex, sizeQ, subpixel);
    auto it = glyphs_.find(key);
    if (it != glyphs_.end()) {
        shelves_[it->second.shelf].lastUsed = frame_;
        return &it->second;
    }
    if (emptyGlyphs_.count(key)) return nullptr;

    FT_Face face = font.face;
    if (font.lastSizePx != q) {
        if (FT_Set_Char_Size(face, 0, FT_F26Dot6(q * 64.0f + 0.5f), 72, 72) != 0) return nullptr;
        font.lastSizePx = q;
    }
    FT_Vector delta{FT_Pos(subpixel * 64 / kSubpixelBins), 0};
    FT_Set_Transform(face, nullptr, &delta);
    FT_Error err = FT_Load_Glyph(face, glyphIndex, FT_LOAD_TARGET_LIGHT | FT_LOAD_NO_BITMAP);
    if (!err) err = FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL);
    FT_Set_Transform(face, nullptr, nullptr);
    const FT_Bitmap& bmp = face->glyph->bitmap;
    int w = int(bmp.width), h = int(bmp.rows);
    if (err || w == 0 || h == 0 || bmp.pixel_mode != FT_PIXEL_MODE_GRAY || w > kMaxAtlasSize - 2 ||
        h > kMaxAtlasSize - 2) {
        emptyGlyphs_.emplace(key, true);
        return nullptr;
    }
    int x = 0, y = 0;
    u32 shelf = 0;
    if (!Allocate(w, h, x, y, shelf)) {
        full_ = true;  // dropped from this frame; the atlas grows at the next NewFrame()
        return nullptr;
    }
    for (int row = 0; row < h; ++row) {
        const u8* src = bmp.buffer + ptrdiff_t(row) * bmp.pitch;
        std::memcpy(&pixels_[size_t(y + row) * size_ + size_t(x)], src, size_t(w));
    }
    MarkDirty(y, h);
    shelves_[shelf].keys.push_back(key);

    AtlasGlyph g;
    const float inv = 1.0f / float(size_);
    g.u0 = float(x) * inv;
    g.v0 = float(y) * inv;
    g.u1 = float(x + w) * inv;
    g.v1 = float(y + h) * inv;
    g.left = face->glyph->bitmap_left;
    g.top = face->glyph->bitmap_top;
    g.width = w;
    g.height = h;
    g.shelf = shelf;
    return &glyphs_.emplace(key, g).first->second;
}

} // namespace ideX
