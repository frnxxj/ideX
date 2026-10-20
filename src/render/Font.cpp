#include "FontSystem.h"

#include <cstring>
#include <filesystem>
#include <fstream>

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
    return font;
}

void Font::SetDefault(FontPtr font) { DefaultFontStorage() = std::move(font); }

const FontPtr& Font::Default() { return DefaultFontStorage(); }

void Font::AddFallback(FontPtr fallback) {
    if (!fallback || fallback.get() == this) return;
    impl_->fallbacks.push_back(std::move(fallback));
    impl_->resolved.clear();
    impl_->asciiResolved = {};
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

float Font::MeasureWidth(std::string_view text, float size) const {
    float width = 0.0f;
    LayoutLine(*this, text, size, [&](size_t, size_t, u32, const GlyphRef&, float x, float adv) { width = x + adv; });
    return width;
}

namespace {

// One code point of a paragraph laid out on a single line (logical order).
struct LaidChar {
    u32 begin, end;  // byte range in the paragraph
    u32 cp;
    const Font* font;  // nullptr: nothing to draw (control characters, tab)
    u32 glyph;
    float x, advance;
};

struct BreakScratch {
    std::vector<LaidChar> chars;
    std::vector<TextLine> lines;  // Font::Measure
};
BreakScratch& GetBreakScratch() {
    static thread_local BreakScratch s;
    return s;
}

// Lines of `text` ('\n' breaks, `maxWidth` > 0 wraps greedily at runs of spaces; a word longer than the
// line is split between code points). Appends positioned glyphs of every line to `glyphs` when non-null.
void BreakText(const Font& font, std::string_view text, float size, float maxWidth, std::vector<TextLine>& out,
               std::vector<PositionedGlyph>* glyphs) {
    out.clear();
    if (glyphs) glyphs->clear();
    std::vector<LaidChar>& chars = GetBreakScratch().chars;
    size_t pos = 0;
    for (;;) {
        size_t nl = text.find('\n', pos);
        size_t paraEnd = nl == std::string_view::npos ? text.size() : nl;
        size_t contentEnd = paraEnd;
        if (contentEnd > pos && text[contentEnd - 1] == '\r') --contentEnd;
        std::string_view para = text.substr(pos, contentEnd - pos);

        chars.clear();
        LayoutLine(font, para, size, [&](size_t b, size_t e, u32 cp, const Font::GlyphRef& g, float x, float adv) {
            chars.push_back({u32(b), u32(e), cp, g.font, g.index, x, adv});
        });
        // Emits the line with paragraph byte range [b, e) that starts at pen position x0.
        size_t lineChar = 0;
        auto emit = [&](size_t b, size_t e, float w, float x0) {
            TextLine line{pos + b, pos + e, std::max(0.0f, w)};
            if (glyphs) {
                line.glyphBegin = u32(glyphs->size());
                while (lineChar < chars.size() && chars[lineChar].begin < b) ++lineChar;
                for (; lineChar < chars.size() && chars[lineChar].begin < e; ++lineChar) {
                    const LaidChar& c = chars[lineChar];
                    if (c.font) glyphs->push_back({c.font, c.glyph, c.x - x0, 0.0f, c.advance, u32(pos + c.begin)});
                }
                line.glyphEnd = u32(glyphs->size());
            }
            out.push_back(line);
        };

        if (maxWidth <= 0.0f) {
            emit(0, para.size(), chars.empty() ? 0.0f : chars.back().x + chars.back().advance, 0.0f);
        } else {
            constexpr size_t npos = std::string_view::npos;
            size_t lineBegin = 0;
            float lineX0 = 0.0f;
            size_t breakEnd = npos, breakNext = npos;  // line end before / next line start after a space run
            float breakWidth = 0.0f, breakNextX = 0.0f;
            float contentRight = 0.0f;  // right edge of the last non-space glyph on the current line
            bool prevSpace = false;
            for (const LaidChar& c : chars) {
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
                if (x + adv - lineX0 > maxWidth && b > lineBegin) {
                    if (breakEnd != npos && breakEnd > lineBegin) {
                        emit(lineBegin, breakEnd, breakWidth, lineX0);
                        lineBegin = breakNext;
                        lineX0 = breakNextX;
                    } else {
                        emit(lineBegin, b, x - lineX0, lineX0);
                        lineBegin = b;
                        lineX0 = x;
                    }
                    breakEnd = breakNext = npos;
                    // The word that moved down may still be too long for a whole line.
                    if (x + adv - lineX0 > maxWidth && b > lineBegin) {
                        emit(lineBegin, b, x - lineX0, lineX0);
                        lineBegin = b;
                        lineX0 = x;
                    }
                }
                contentRight = x + adv;
            }
            emit(lineBegin, para.size(), contentRight - lineX0, lineX0);
        }

        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
}

} // namespace

float LayoutRun(const Font& font, std::string_view text, float size, std::vector<PositionedGlyph>& out) {
    out.clear();
    float width = 0.0f;
    LayoutLine(font, text, size, [&](size_t b, size_t, u32, const Font::GlyphRef& g, float x, float adv) {
        if (g.font) out.push_back({g.font, g.index, x, 0.0f, adv, u32(b)});
        width = x + adv;
    });
    return width;
}

Vec2 Font::Measure(std::string_view text, float size, float maxWidth) const {
    std::vector<TextLine>& lines = GetBreakScratch().lines;
    BreakText(*this, text, size, maxWidth, lines, nullptr);
    float w = 0.0f;
    for (const TextLine& l : lines) w = std::max(w, l.width);
    return {w, float(lines.size()) * LineHeight(size)};
}

void Font::BreakLines(std::string_view text, float size, float maxWidth, std::vector<TextLine>& out) const {
    BreakText(*this, text, size, maxWidth, out, nullptr);
}

float Font::CaretOffset(std::string_view text, float size, size_t index) const {
    float result = -1.0f, end = 0.0f;
    LayoutLine(*this, text, size, [&](size_t b, size_t, u32, const GlyphRef&, float x, float adv) {
        if (result < 0.0f && b >= index) result = x;
        end = x + adv;
    });
    return result >= 0.0f ? result : end;
}

size_t Font::HitTest(std::string_view text, float size, float x) const {
    size_t result = std::string_view::npos;
    LayoutLine(*this, text, size, [&](size_t b, size_t, u32, const GlyphRef&, float gx, float adv) {
        if (result == std::string_view::npos && x < gx + adv * 0.5f) result = b;
    });
    return result == std::string_view::npos ? text.size() : result;
}

// ===========================================================================
// TextLayout
// ===========================================================================
void TextLayout::Set(const FontPtr& font, float size, std::string_view text, float maxWidth) {
    font_ = font;
    size_ = size;
    maxWidth_ = maxWidth;
    text_.assign(text.data(), text.size());
    lines_.clear();
    glyphs_.clear();
    if (!font || !(size > 0.0f)) {
        lineHeight_ = 0.0f;
        extent_ = {};
        return;
    }
    lineHeight_ = font->LineHeight(size);
    BreakText(*font, text_, size, maxWidth, lines_, &glyphs_);
    float w = 0.0f;
    for (const TextLine& l : lines_) w = std::max(w, l.width);
    extent_ = {w, float(lines_.size()) * lineHeight_};
}

bool TextLayout::Update(const FontPtr& font, float size, std::string_view text, float maxWidth) {
    if (Matches(font, size, text, maxWidth)) return false;
    Set(font, size, text, maxWidth);
    return true;
}

void TextLayout::Clear() {
    font_.reset();
    size_ = maxWidth_ = lineHeight_ = 0.0f;
    text_.clear();
    extent_ = {};
    lines_.clear();
    glyphs_.clear();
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
