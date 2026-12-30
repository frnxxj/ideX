#include "TestFramework.h"

#include "TestFonts.h"
#include "render/FontSystem.h"

#include <filesystem>
#include <system_error>

using namespace ideX;

const FontPtr& TestFont() {
    static FontPtr font = Font::LoadFromFile("C:/Windows/Fonts/segoeui.ttf");
    return font;
}

#define REQUIRE_FONT()                                                        \
    const FontPtr& font = TestFont();                                         \
    if (!font) {                                                              \
        std::printf("  (skipped: C:/Windows/Fonts/segoeui.ttf not available)\n"); \
        return;                                                               \
    }

TEST(TextLayoutFallbackChange) {
    auto font = Font::LoadFromFile("C:/Windows/Fonts/arial.ttf");
    auto middle = Font::LoadFromFile("C:/Windows/Fonts/consola.ttf");
    auto emoji = Font::LoadFromFile("C:/Windows/Fonts/seguiemj.ttf");
    if (!font || !middle || !emoji) return;
    const char* text = "\xF0\x9F\x98\x80";
    TextLayout cached, fresh;
    cached.Set(font, 20, text);
    font->AddFallback(middle);
    CHECK(cached.Update(font, 20, text));
    middle->AddFallback(emoji);
    CHECK(cached.Update(font, 20, text));
    fresh.Set(font, 20, text);
    REQUIRE(!cached.Glyphs().empty() && !fresh.Glyphs().empty());
    CHECK(cached.Glyphs()[0].font == fresh.Glyphs()[0].font);
    CHECK(cached.Glyphs()[0].font == font->FindGlyph(0x1F600).font);
    CHECK(cached.Extent().x == fresh.Extent().x);
    CHECK(!cached.Update(font, 20, text));
}

TEST(FontLoadAndMetrics) {
    CHECK(Font::LoadFromFile("Z:/does/not/exist.ttf") == nullptr);
    CHECK(Font::LoadFromMemory({1, 2, 3, 4}) == nullptr);
    REQUIRE_FONT();
    CHECK(font->FamilyName() == "Segoe UI");
    FontMetrics m = font->GetMetrics(20.0f);
    CHECK(m.ascent > 10.0f && m.ascent < 25.0f);
    CHECK(m.descent > 2.0f && m.descent < 10.0f);
    CHECK(m.lineHeight >= m.ascent + m.descent);
    CHECK_NEAR(font->LineHeight(40.0f), m.lineHeight * 2.0f, 1e-3f);
}

TEST(FontMeasureUsesGposKerning) {
    REQUIRE_FONT();
    // Segoe UI kerns through GPOS (no 'kern' table): the shaped width of "AVATAR" is narrower than the
    // sum of the plain advances, which is all the old per-glyph layout could do.
    const char* text = "AVATAR";
    float size = 17.0f;
    float plain = 0.0f;
    for (const char* c = text; *c; ++c) {
        Font::GlyphRef g = font->FindGlyph(u32(u8(*c)));
        CHECK(g.index != 0);
        plain += g.advance * size;
    }
    const float shaped = font->MeasureWidth(text, size);
    CHECK(shaped < plain - size * 0.1f);
    CHECK(shaped > plain * 0.7f);
    CHECK_NEAR(font->MeasureWidth(text, size * 2.0f), shaped * 2.0f, 1e-2f);  // unhinted, scales linearly
    // "HHHH" has no kerning pairs: shaped width == plain advances.
    const float h = font->FindGlyph('H').advance * size;
    CHECK_NEAR(font->MeasureWidth("HHHH", size), h * 4.0f, 1e-3f);
    Vec2 sz = font->Measure(text, size);
    CHECK_NEAR(sz.x, shaped, 1e-3f);
    CHECK_NEAR(sz.y, font->LineHeight(size), 1e-4f);
}

TEST(FontCyrillicAndFallback) {
    REQUIRE_FONT();
    for (u32 cp : {u32(0x416), u32(0x430), u32(0x44F), u32(0x401)})  // Ж а я Ё
        CHECK(font->FindGlyph(cp).index != 0);
    float w = font->MeasureWidth("Привет, мир", 16.0f);
    CHECK(w > 50.0f && w < 150.0f);
    // A code point Segoe UI lacks falls back to .notdef of the primary font.
    Font::GlyphRef missing = font->FindGlyph(0x1F600);
    CHECK(missing.font == font.get());
    FontPtr emoji = Font::LoadFromFile("C:/Windows/Fonts/seguiemj.ttf");
    if (emoji) {
        FontPtr chain = Font::LoadFromFile("C:/Windows/Fonts/segoeui.ttf");
        chain->AddFallback(emoji);
        Font::GlyphRef g = chain->FindGlyph(0x1F600);
        CHECK(g.font == emoji.get());
        CHECK(g.index != 0);
        CHECK(chain->FindGlyph('A').font == chain.get());
    }
}

TEST(FontBreakLines) {
    REQUIRE_FONT();
    float size = 14.0f;
    std::vector<TextLine> lines;

    font->BreakLines("one\ntwo\r\n\nthree", size, 0.0f, lines);
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].begin == 0 && lines[0].end == 3);
    CHECK(lines[1].begin == 4 && lines[1].end == 7);  // '\r' excluded
    CHECK(lines[2].begin == lines[2].end && lines[2].width == 0.0f);
    CHECK(lines[3].begin == 10 && lines[3].end == 15);

    font->BreakLines("", size, 100.0f, lines);
    CHECK(lines.size() == 1);
    CHECK_NEAR(font->Measure("", size).y, font->LineHeight(size), 1e-4f);

    std::string_view text = "hello world foo";
    float hw = font->MeasureWidth("hello world", size);
    font->BreakLines(text, size, hw + 1.0f, lines);
    REQUIRE(lines.size() == 2);
    CHECK(text.substr(lines[0].begin, lines[0].end - lines[0].begin) == "hello world");
    CHECK(text.substr(lines[1].begin, lines[1].end - lines[1].begin) == "foo");
    CHECK_NEAR(lines[0].width, hw, 1e-3f);
    CHECK(lines[0].width <= hw + 1.0f);

    // Long words are split between code points; every line fits and all bytes are covered.
    std::string_view word = "Длинноеслово";
    float maxW = font->MeasureWidth("Дли", size) + 0.5f;
    font->BreakLines(word, size, maxW, lines);
    CHECK(lines.size() >= 3);
    size_t pos = 0;
    for (const TextLine& l : lines) {
        CHECK(l.begin == pos);
        CHECK(l.end > l.begin);
        CHECK(l.width <= maxW + 1e-3f);
        pos = l.end;
    }
    CHECK(pos == word.size());

    // Wrapped text measures within the limit.
    Vec2 m = font->Measure("The quick brown fox jumps over the lazy dog", size, 80.0f);
    CHECK(m.x <= 80.0f);
    CHECK(m.y >= font->LineHeight(size) * 3.0f);
}

TEST(FontCaretAndHitTest) {
    REQUIRE_FONT();
    std::string_view text = "Tab\tЁж x";
    float size = 18.0f;
    CHECK(font->CaretOffset(text, size, 0) == 0.0f);
    CHECK_NEAR(font->CaretOffset(text, size, text.size()), font->MeasureWidth(text, size), 1e-4f);
    float prevX = -1.0f;
    for (size_t i = 0; i <= text.size(); i = utf8::Next(text, i)) {
        float x = font->CaretOffset(text, size, i);
        CHECK(x > prevX);
        prevX = x;
        CHECK(font->HitTest(text, size, x) == i);
        CHECK(font->HitTest(text, size, x + 0.4f) == i);
        if (i == text.size()) break;
    }
    CHECK(font->HitTest(text, size, -10.0f) == 0);
    CHECK(font->HitTest(text, size, 1e5f) == text.size());
}

TEST(FontDefault) {
    FontPtr previous = Font::Default();
    Font::SetDefault(TestFont());
    CHECK(Font::Default() == TestFont());
    Font::SetDefault(previous);
}

TEST(FontAtlasGlyphsEvictionAndGrowth) {
    REQUIRE_FONT();
    FontSystem& fs = FontSystem::Get();
    fs.NewFrame();
    const Font::Impl& im = *font->GetImpl();
    u32 glyphA = font->FindGlyph('A').index;
    const u64 v0 = fs.Version();
    const AtlasGlyph* a = fs.GetGlyph(im, glyphA, 17.25f, 0);
    REQUIRE(a != nullptr);
    CHECK(a->width > 0 && a->height > 0 && a->top > 0);
    CHECK(a->u1 > a->u0 && a->v1 > a->v0);
    CHECK(fs.Version() > v0);
    CHECK(fs.GetGlyph(im, glyphA, 17.25f, 0) == a);         // cached
    CHECK(fs.GetGlyph(im, glyphA, 17.3f, 0) == a);          // same quantized size
    CHECK(fs.GetGlyph(im, glyphA, 17.25f, 2) != a);         // other subpixel bin
    CHECK(fs.GetGlyph(im, font->FindGlyph(' ').index, 17.25f, 0) == nullptr);  // empty glyph
    // Atlas texels hold coverage inside the glyph and keep a transparent gutter around it.
    const int size = fs.AtlasSize();
    const u8* px = fs.Pixels();
    int x0 = int(a->u0 * float(size) + 0.5f), y0 = int(a->v0 * float(size) + 0.5f);
    int sum = 0;
    for (int y = 0; y < a->height; ++y)
        for (int x = 0; x < a->width; ++x) sum += px[(y0 + y) * size + x0 + x];
    CHECK(sum > 0);
    for (int x = -1; x <= a->width; ++x) CHECK(px[(y0 - 1) * size + x0 + x] == 0);
    // The rows of the new glyph are reported as changed since v0.
    bool covered = false;
    fs.ForEachDirtyBand(v0, [&](int y, int h) { covered |= y <= y0 && y0 + a->height <= y + h; });
    CHECK(covered);
    int bands = 0;
    fs.ForEachDirtyBand(fs.Version(), [&](int, int) { ++bands; });
    CHECK(bands == 0);

    // Huge glyphs, never requested before.
    u32 next = 1;
    auto huge = [&] {
        u32 n = next++;
        return fs.GetGlyph(im, n % 2000 + 1, 200.0f + float(n / 2000) * 4.0f, 0);
    };
    // A frame that needs more than fits drops the glyphs that do not fit, but never evicts glyphs the
    // frame already uses (no blinking); the atlas then grows at NewFrame(), up to kMaxAtlasSize.
    for (int frame = 0; frame < 2; ++frame) {  // 2048 -> 4096, then 4096 stays
        CHECK(fs.GetGlyph(im, glyphA, 17.25f, 0) == a);
        const int before = fs.AtlasSize();
        for (int guard = 0; !fs.Full() && guard < 20000; ++guard) huge();
        CHECK(fs.Full());
        CHECK(fs.GetGlyph(im, glyphA, 17.25f, 0) == a);  // used this frame: still there
        fs.NewFrame();
        CHECK(!fs.Full());
        CHECK(fs.AtlasSize() == std::min(before * 2, FontSystem::kMaxAtlasSize));
    }
    CHECK(fs.AtlasSize() == FontSystem::kMaxAtlasSize);
    CHECK(fs.GetGlyph(im, glyphA, 17.25f, 0) == a);  // survived growth with rescaled UVs
    CHECK_NEAR(a->u0 * float(fs.AtlasSize()), float(x0), 1e-3f);  // same texel, rescaled UVs

    // The atlas is full of glyphs from older frames: new glyphs evict the least recently used shelves
    // instead of being dropped, and glyphs of the current frame stay valid.
    fs.NewFrame();
    CHECK(fs.GetGlyph(im, glyphA, 17.25f, 0) == a);
    const u32 gen = fs.Generation();
    std::vector<const AtlasGlyph*> current;
    for (int i = 0; i < 60; ++i) current.push_back(huge());
    CHECK(!fs.Full());
    CHECK(fs.Generation() > gen);  // shelves were evicted
    for (const AtlasGlyph* g : current) CHECK(g != nullptr);
    CHECK(fs.GetGlyph(im, glyphA, 17.25f, 0) == a);
    fs.NewFrame();
}

// Issue #2: UTF-8 paths with non-ASCII characters (fopen would use the ANSI code page on Windows).
TEST(FontLoadFromUnicodePath) {
    namespace fs = std::filesystem;
    const fs::path source = "C:/Windows/Fonts/segoeui.ttf";
    std::error_code ec;
    if (!fs::exists(source, ec)) {
        std::printf("  (skipped: C:/Windows/Fonts/segoeui.ttf not available)\n");
        return;
    }
    const fs::path dir = fs::temp_directory_path(ec) / u8"ideX тест шрифтов Ёж";
    fs::create_directories(dir, ec);
    const fs::path copy = dir / u8"Шрифт.ttf";
    fs::copy_file(source, copy, fs::copy_options::overwrite_existing, ec);
    REQUIRE(!ec);
    const std::u8string u8 = copy.u8string();
    const std::string utf8(reinterpret_cast<const char*>(u8.data()), u8.size());
    CHECK(utf8.find("\xD0\xA8") != std::string::npos);  // "Ш" really is in the UTF-8 string

    FontPtr font = Font::LoadFromFile(utf8);
    CHECK(font != nullptr);
    if (font) {
        CHECK(font->FamilyName() == "Segoe UI");
        CHECK(font->FindGlyph(0x416).index != 0);
    }
    CHECK(Font::LoadFromFile(reinterpret_cast<const char*>((dir / u8"нет.ttf").u8string().c_str())) == nullptr);
    font.reset();
    fs::remove_all(dir, ec);
}
