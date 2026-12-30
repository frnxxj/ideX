// Text rendering snapshot without a GPU: records sample strings (shaping, bidi, ligatures, color
// emoji) through the real DrawList and glyph atlas, then composites the glyph quads on the CPU the way
// the pixel shader does (atlas coverage x prim color x vertex color) and writes a PNG.
//
//     ideX_text_shot out.png
#include "ideX/render/DrawList.h"
#include "render/FontSystem.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace ideX;

namespace {

u32 Crc32(const u8* data, size_t n, u32 crc = 0) {
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

// Minimal PNG writer: 8-bit RGB, zlib "stored" blocks (no compression).
bool WritePng(const char* path, int w, int h, const std::vector<u8>& rgb) {
    std::vector<u8> raw;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);  // filter: none
        raw.insert(raw.end(), rgb.begin() + ptrdiff_t(y) * w * 3, rgb.begin() + ptrdiff_t(y + 1) * w * 3);
    }
    std::vector<u8> z = {0x78, 0x01};
    u32 a = 1, b = 0;
    for (u8 v : raw) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    for (size_t pos = 0; pos < raw.size() || pos == 0;) {
        size_t len = std::min<size_t>(65535, raw.size() - pos);
        bool last = pos + len >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(u8(len));
        z.push_back(u8(len >> 8));
        z.push_back(u8(~len));
        z.push_back(u8(~len >> 8));
        z.insert(z.end(), raw.begin() + ptrdiff_t(pos), raw.begin() + ptrdiff_t(pos + len));
        pos += len;
        if (last) break;
    }
    u32 adler = (b << 16) | a;
    for (int s = 24; s >= 0; s -= 8) z.push_back(u8(adler >> s));

    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    auto be32 = [&](u32 v) {
        u8 c[4] = {u8(v >> 24), u8(v >> 16), u8(v >> 8), u8(v)};
        std::fwrite(c, 1, 4, f);
    };
    auto chunk = [&](const char* type, const std::vector<u8>& data) {
        be32(u32(data.size()));
        std::vector<u8> td(type, type + 4);
        td.insert(td.end(), data.begin(), data.end());
        std::fwrite(td.data(), 1, td.size(), f);
        be32(Crc32(td.data(), td.size()));
    };
    const u8 sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::fwrite(sig, 1, 8, f);
    std::vector<u8> ihdr = {u8(w >> 24), u8(w >> 16), u8(w >> 8), u8(w), u8(h >> 24), u8(h >> 16), u8(h >> 8), u8(h),
                            8, 2, 0, 0, 0};
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    std::fclose(f);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    const char* out = argc > 1 ? argv[1] : "text_shot.png";
    FontPtr ui = Font::LoadFromFile("C:/Windows/Fonts/segoeui.ttf");
    if (!ui) {
        std::printf("skipped: C:/Windows/Fonts/segoeui.ttf not available\n");
        return 77;  // CTest: missing system-font fixture, not a passing test.
    }
    if (FontPtr emoji = Font::LoadFromFile("C:/Windows/Fonts/seguiemj.ttf")) ui->AddFallback(emoji);
    for (const char* indic : {"C:/Windows/Fonts/Nirmala.ttc", "C:/Windows/Fonts/Nirmala.ttf"})
        if (FontPtr f = Font::LoadFromFile(indic)) {
            ui->AddFallback(f);  // Devanagari
            break;
        }
    FontPtr calibri = Font::LoadFromFile("C:/Windows/Fonts/calibri.ttf");

    const int W = 900, H = 520;
    DrawList dl;
    dl.Reset(1.0f);
    const Color label = Color::Hex(0x94A3B8), text = Colors::White;
    float y = 16.0f;
    auto row = [&](const char* name, const FontPtr& font, const char* s) {
        dl.Text(ui, 13.0f, {16.0f, y + 6.0f}, name, label);
        dl.Text(font ? font : ui, 24.0f, {170.0f, y}, s, text);
        y += 44.0f;
    };
    row("Kerning (GPOS)", ui, "AVATAR  Wave  To  Ty  LT");
    row("Ligatures", calibri, "office affine ffi fl  (Calibri)");
    row("Cyrillic", ui, "Съешь же ещё этих мягких булок");
    row("Hebrew", ui, "שלום עולם 123");
    row("Arabic", ui, "مرحبا بالعالم ١٢٣");
    row("Mixed bidi", ui, "abc שלום def مرحبا 42!");
    row("Marks, Indic", ui, "e\xCC\x81 a\xCC\x8A n\xCC\x83  Ё й  \xE0\xA4\xB9\xE0\xA4\xBF\xE0\xA4\xA8\xE0\xA5\x8D\xE0\xA4\xA6\xE0\xA5\x80");
    row("Color emoji", ui, "😀 👍🏽 ❤️ 🎉 🚀 👩‍💻");
    {
        TextOptions o;
        o.ellipsis = true;
        dl.Text(ui, 13.0f, {16.0f, y + 6.0f}, "Ellipsis LTR / RTL", label);
        dl.Text(ui, 20.0f, Rect(170.0f, y, 260.0f, 30.0f), "A long line that does not fit into the box", text, o);
        dl.Text(ui, 20.0f, Rect(470.0f, y, 260.0f, 30.0f), "שלום עולם, זו שורה ארוכה שלא נכנסת לתיבה", text, o);
        dl.StrokeRect(Rect(170.0f, y, 260.0f, 30.0f), label, 1.0f);
        dl.StrokeRect(Rect(470.0f, y, 260.0f, 30.0f), label, 1.0f);
        y += 44.0f;
    }
    {
        TextOptions o;
        o.wrap = true;
        o.align = TextAlign::Right;
        dl.Text(ui, 13.0f, {16.0f, y + 6.0f}, "Wrapped RTL", label);
        dl.Text(ui, 18.0f, Rect(170.0f, y, 300.0f, 80.0f),
                "مرحبا بالعالم، هذا نص عربي طويل يلتف على عدة أسطر داخل الصندوق", text, o);
    }

    // Composite glyph quads (snapped text: device-aligned, texels map 1:1).
    std::vector<float> img(size_t(W) * H * 3, 0.0f);
    for (size_t i = 0; i < img.size(); i += 3) {
        img[i] = 0.06f;
        img[i + 1] = 0.08f;
        img[i + 2] = 0.13f;
    }
    const FontSystem& fs = FontSystem::Get();
    const int as = fs.AtlasSize();
    const u8* atlas = fs.Pixels();
    const auto& v = dl.Vertices();
    const auto& idx = dl.Indices();
    int quads = 0;
    for (size_t k = 0; k + 5 < idx.size(); k += 6) {
        const DrawVertex& a = v[idx[k]];
        const DrawVertex& c = v[idx[k + 2]];
        const GpuPrim& p = dl.Prims()[a.prim];
        if ((p.info[0] & 0xFF) != u32(PrimType::Glyph)) continue;
        ++quads;
        const int x0 = int(std::lround(a.pos.x)), y0 = int(std::lround(a.pos.y));
        const int u0 = int(std::lround(a.uv.x * float(as))), v0 = int(std::lround(a.uv.y * float(as)));
        const int gw = int(std::lround((c.uv.x - a.uv.x) * float(as))), gh = int(std::lround((c.uv.y - a.uv.y) * float(as)));
        const float tint[4] = {p.color[0] * float(a.color & 0xFF) / 255.0f, p.color[1] * float((a.color >> 8) & 0xFF) / 255.0f,
                               p.color[2] * float((a.color >> 16) & 0xFF) / 255.0f,
                               p.color[3] * float(a.color >> 24) / 255.0f};
        for (int yy = 0; yy < gh; ++yy) {
            for (int xx = 0; xx < gw; ++xx) {
                const int px = x0 + xx, py = y0 + yy;
                if (px < 0 || py < 0 || px >= W || py >= H) continue;
                const float cov = float(atlas[size_t(v0 + yy) * size_t(as) + size_t(u0 + xx)]) / 255.0f * tint[3];
                float* d = &img[(size_t(py) * W + size_t(px)) * 3];
                for (int ch = 0; ch < 3; ++ch) d[ch] = d[ch] * (1.0f - cov) + tint[ch] * cov;
            }
        }
    }
    std::vector<u8> rgb(img.size());
    for (size_t i = 0; i < img.size(); ++i) rgb[i] = u8(std::lround(Clamp(img[i], 0.0f, 1.0f) * 255.0f));
    if (!WritePng(out, W, H, rgb)) {
        std::printf("error: cannot write %s\n", out);
        return 1;
    }
    std::printf("%s: %d glyph quads, atlas %d px, %zu glyphs cached\n", out, quads, as, fs.GlyphCount());
    return quads > 100 ? 0 : 1;
}
