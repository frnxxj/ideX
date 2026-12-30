#include "ideX/ui/widgets/ColorPicker.h"

#include "../Internal.h"
#include "ideX/render/Svg.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/Button.h"
#include "ideX/ui/widgets/ComboBox.h"
#include "ideX/ui/widgets/Menu.h"
#include "ideX/ui/widgets/TextBox.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace ideX::ui {
namespace {
constexpr float kPickerBarH = 12.0f;
constexpr float kPickerGap = 10.0f;
constexpr float kRowGap = 6.0f;
constexpr float kFormatBoxW = 84.0f;

// 24x24 eyedropper, stroked with currentColor (tinted from the theme).
constexpr const char* kEyedropperSvg =
    R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" )"
    R"(stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">)"
    R"(<path d="M15 5.5 L17.3 3.2 A2.3 2.3 0 0 1 20.8 6.7 L18.5 9"/>)"
    R"(<path d="M13 6 L18 11"/>)"
    R"(<path d="M14.5 7.5 L6 16 L5.5 18.5 L8 18 L16.5 9.5"/>)"
    R"(<path d="M5.5 18.5 L3.5 20.5"/></svg>)";

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

bool IsHexColor(std::string_view s) {
    if (s.size() != 3 && s.size() != 4 && s.size() != 6 && s.size() != 8) return false;
    for (char c : s)
        if (detail::HexDigit(c) < 0) return false;
    return true;
}

int Percent(float v) { return int(std::lround(Saturate(v) * 100.0f)); }
int Degrees(float h) { return int(std::lround(h)) % 360; }

void DrawChecker(DrawList& dl, const Rect& r, float cell, Color a, Color b) {
    dl.FillRect(r, a);
    for (float y = r.y, row = 0.0f; y < r.Bottom(); y += cell, row += 1.0f)
        for (float x = r.x + (std::fmod(row, 2.0f) == 0.0f ? cell : 0.0f); x < r.Right(); x += cell * 2.0f)
            dl.FillRect({x, y, std::min(cell, r.Right() - x), std::min(cell, r.Bottom() - y)}, b);
}
} // namespace

// ===========================================================================
// Color text formats
// ===========================================================================
const char* ColorFormatName(ColorFormat format) {
    switch (format) {
    case ColorFormat::Hex: return "HEX";
    case ColorFormat::Rgb: return "RGB";
    case ColorFormat::Hsl: return "HSL";
    case ColorFormat::Hsv: return "HSV";
    case ColorFormat::Oklch: return "OKLCH";
    default: return "";
    }
}

std::string FormatColor(Color color, ColorFormat format, bool withAlpha, bool css) {
    const Color c = color.Clamped();
    const RGBA8 bytes = c.ToRGBA8();
    const bool alpha = withAlpha && bytes.a < 255;
    if (format == ColorFormat::Hex) return c.ToHexString(alpha);

    // Three components, then the alpha: "a, b, c[, 80%]" or "fn(a b c[ / 80%])".
    char comps[64];
    const char* fn = "";
    switch (format) {
    case ColorFormat::Rgb:
        fn = "rgb";
        std::snprintf(comps, sizeof(comps), css ? "%d %d %d" : "%d, %d, %d", bytes.r, bytes.g, bytes.b);
        break;
    case ColorFormat::Hsl: {
        const HSL h = c.ToHSL();
        fn = "hsl";
        std::snprintf(comps, sizeof(comps), css ? "%d %d%% %d%%" : "%d, %d%%, %d%%", Degrees(h.h), Percent(h.s), Percent(h.l));
        break;
    }
    case ColorFormat::Hsv: {
        const HSV h = c.ToHSV();
        fn = "hsv";
        std::snprintf(comps, sizeof(comps), css ? "%d %d%% %d%%" : "%d, %d%%, %d%%", Degrees(h.h), Percent(h.s), Percent(h.v));
        break;
    }
    case ColorFormat::Oklch: {
        const Oklch o = c.ToOklch();
        fn = "oklch";
        const float chroma = std::max(0.0f, o.C);
        // One decimal on lightness and hue: whole steps are too coarse for saturated colors.
        const float hue = chroma < 5e-4f ? 0.0f : std::fmod(std::fmod(o.h, 360.0f) + 360.0f, 360.0f);
        std::snprintf(comps, sizeof(comps), css ? "%.1f%% %.3f %.1f" : "%.1f%%, %.3f, %.1f",
                      double(Saturate(o.L) * 100.0f), double(chroma), double(hue));
        break;
    }
    default: return {};
    }
    char out[96];
    const int a = int(std::lround(c.a * 100.0f));
    if (css) {
        if (alpha) std::snprintf(out, sizeof(out), "%s(%s / %d%%)", fn, comps, a);
        else std::snprintf(out, sizeof(out), "%s(%s)", fn, comps);
    } else {
        if (alpha) std::snprintf(out, sizeof(out), "%s, %d%%", comps, a);
        else std::snprintf(out, sizeof(out), "%s", comps);
    }
    return out;
}

bool ParseColor(std::string_view text, Color& out, ColorFormat assumed) {
    std::string lower(Trim(text));
    for (char& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    std::string_view s = lower;
    if (s.empty()) return false;

    // Hex: "#..." always; bare digits only while the format is HEX.
    const bool hash = s.front() == '#';
    if (hash || assumed == ColorFormat::Hex) {
        std::string_view digits = hash ? s.substr(1) : s;
        if (IsHexColor(digits)) {
            out = Color::Hex(digits);
            return true;
        }
        if (hash) return false;
    }

    // "fn(args)" names the format; bare lists use `assumed` (RGB while HEX is selected).
    ColorFormat format = assumed == ColorFormat::Hex ? ColorFormat::Rgb : assumed;
    const size_t open = s.find('(');
    if (open != std::string_view::npos) {
        if (s.back() != ')') return false;
        const std::string_view fn = Trim(s.substr(0, open));
        if (fn == "rgb" || fn == "rgba") format = ColorFormat::Rgb;
        else if (fn == "hsl" || fn == "hsla") format = ColorFormat::Hsl;
        else if (fn == "hsv" || fn == "hsva" || fn == "hsb" || fn == "hsba") format = ColorFormat::Hsv;
        else if (fn == "oklch") format = ColorFormat::Oklch;
        else return false;
        s = s.substr(open + 1, s.size() - open - 2);
    }

    // Up to four numbers separated by spaces, commas or '/'; '%' and "deg" suffixes.
    struct Num {
        float v = 0.0f;
        bool pct = false;
    } n[4];
    int count = 0;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == ',' || s[i] == '/' || s[i] == '\t')) ++i;
        if (i >= s.size()) break;
        size_t j = i;
        while (j < s.size() && s[j] != ' ' && s[j] != ',' && s[j] != '/' && s[j] != '\t') ++j;
        std::string_view tok = s.substr(i, j - i);
        i = j;
        if (count == 4) return false;
        Num& num = n[count++];
        if (tok.size() > 3 && tok.substr(tok.size() - 3) == "deg") tok.remove_suffix(3);
        if (!tok.empty() && tok.back() == '%') {
            num.pct = true;
            tok.remove_suffix(1);
        }
        const auto [end, ec] = std::from_chars(tok.data(), tok.data() + tok.size(), num.v);
        if (ec != std::errc() || end != tok.data() + tok.size() || !std::isfinite(num.v)) return false;
    }
    if (count < 3) return false;
    // Fractions given without '%': 0..1 as they are, larger numbers as percentages.
    auto fraction = [](const Num& x) { return x.pct || x.v > 1.0f ? x.v / 100.0f : x.v; };
    const float a = count == 4 ? Saturate(fraction(n[3])) : 1.0f;
    const float hue = std::fmod(std::fmod(n[0].v, 360.0f) + 360.0f, 360.0f);
    Color c;
    switch (format) {
    case ColorFormat::Rgb: {
        auto channel = [](const Num& x) { return Saturate(x.pct ? x.v / 100.0f : x.v / 255.0f); };
        c = Color(channel(n[0]), channel(n[1]), channel(n[2]), a);
        break;
    }
    case ColorFormat::Hsl: c = Color::FromHSL(hue, Saturate(fraction(n[1])), Saturate(fraction(n[2])), a); break;
    case ColorFormat::Hsv: c = Color::FromHSV(hue, Saturate(fraction(n[1])), Saturate(fraction(n[2])), a); break;
    case ColorFormat::Oklch: {
        const float L = Saturate(fraction(n[0]));
        const float C = std::max(0.0f, n[1].pct ? n[1].v / 100.0f * 0.4f : n[1].v);
        const float h = std::fmod(std::fmod(n[2].v, 360.0f) + 360.0f, 360.0f);
        c = Color::FromOklch(L, C, h, a);
        break;
    }
    default: return false;
    }
    out = c.Clamped();
    return true;
}

// ===========================================================================
// ColorPicker
// ===========================================================================
ColorPicker::ColorPicker(Color color) {
    focusable = true;
    cursor = Cursor::Hand;

    eyedropper_ = AddInternal<Button>(std::string(), ButtonVariant::Secondary);
    eyedropper_->tooltip = "Pick a color from the screen";
    eyedropper_->accessibleName = "Pick a color from the screen";
    eyedropper_->visible = false;  // shown once the platform says it can (OnUpdate)
    eyedropper_->onClick = [this] { PickFromScreen(); };
    eyedropper_->onPaint = [btn = eyedropper_](DrawList& dl, const Rect& r) {
        static const SvgImagePtr icon = SvgImage::FromMemory(kEyedropperSvg);
        if (!icon) return;
        const Theme& t = btn->GetTheme();
        dl.Svg(*icon, Rect::FromCenter(r.Center(), {18.0f, 18.0f}), {.tint = btn->IsEnabled() ? t.text : t.textDisabled});
    };

    std::vector<std::string> names;
    for (int i = 0; i < int(ColorFormat::Count); ++i) names.emplace_back(ColorFormatName(ColorFormat(i)));
    formatBox_ = AddInternal<ComboBox>(std::move(names), 0);
    formatBox_->accessibleName = "Color format";
    formatBox_->onChange = [this](int index) { SetFormat(ColorFormat(index)); };

    text_ = AddInternal<TextBox>();
    text_->maxLength = 48;
    text_->accessibleName = "Color value";
    text_->onSubmit = [this](const std::string& s) {
        Color c;
        if (ParseColor(s, c, format_)) SetColor(c);
        SyncText();
    };

    menu_ = std::make_shared<Menu>();
    contextMenu = menu_;
    SetColor(color, false);
}

ColorPicker::~ColorPicker() { *alive_ = false; }

Color ColorPicker::GetColor() const { return Color::FromHSV(hue_, sat_, val_, alpha_); }

void ColorPicker::SetColor(Color c, bool notify) {
    HSV h = c.ToHSV();
    // Keep the hue for grays (it is undefined there) so the square does not jump to red.
    if (h.s <= 1e-4f || h.v <= 1e-4f) h.h = hue_;
    SetHSV(h, notify);
}

void ColorPicker::SetHSV(const HSV& hsv, bool notify) {
    hue_ = std::fmod(std::fmod(hsv.h, 360.0f) + 360.0f, 360.0f);
    sat_ = Saturate(hsv.s);
    val_ = Saturate(hsv.v);
    alpha_ = Saturate(hsv.a);
    Changed(notify);
}

void ColorPicker::SetFormat(ColorFormat format) {
    if (format >= ColorFormat::Count) return;
    format_ = format;
    if (formatBox_->Selected() != int(format)) formatBox_->SetSelected(int(format), false);
    SyncText();
    Invalidate();
}

void ColorPicker::Changed(bool notify) {
    if (!text_->IsFocused()) SyncText();
    Invalidate();
    if (notify && onChange) onChange(GetColor());
}

void ColorPicker::SyncText() { text_->SetText(FormatColor(GetColor(), format_, showAlpha, false), false); }

IPlatformServices* ColorPicker::Platform() const {
    Context* ctx = GetContext();
    return ctx ? ctx->PlatformServices() : nullptr;
}

void ColorPicker::CopyToClipboard(ColorFormat format) const {
    if (IPlatformServices* p = Platform()) p->SetClipboardText(FormatColor(GetColor(), format, showAlpha, true));
}

bool ColorPicker::PasteFromClipboard() {
    IPlatformServices* p = Platform();
    Color c;
    if (!p || !ParseColor(p->GetClipboardText(), c, format_)) return false;
    SetColor(showAlpha ? c : c.WithAlpha(1.0f));
    return true;
}

bool ColorPicker::PickFromScreen() {
    IPlatformServices* p = Platform();
    if (!p || !p->CanPickScreenColor()) return false;
    std::weak_ptr<bool> alive = alive_;
    return p->PickScreenColor([this, alive](std::optional<Color> picked) {
        const auto token = alive.lock();
        if (!token || !*token || !picked) return;
        SetColor(picked->WithAlpha(alpha_));
    });
}

void ColorPicker::RebuildMenu() {
    menu_->Clear();
    std::weak_ptr<bool> alive = alive_;
    const Color c = GetColor();
    for (int i = 0; i < int(ColorFormat::Count); ++i) {
        const ColorFormat f = ColorFormat(i);
        menu_->Add(std::string("Copy ") + ColorFormatName(f),
                   [this, alive, f] {
                       if (const auto token = alive.lock(); token && *token) CopyToClipboard(f);
                   },
                   FormatColor(c, f, showAlpha, true));
    }
    menu_->AddSeparator();
    IPlatformServices* p = Platform();
    Color clip;
    Menu::Item& paste = menu_->Add("Paste", [this, alive] {
        if (const auto token = alive.lock(); token && *token) PasteFromClipboard();
    }, "Ctrl+V");
    paste.enabled = p && ParseColor(p->GetClipboardText(), clip, format_);
    if (p && p->CanPickScreenColor()) {
        menu_->Add("Pick from screen", [this, alive] {
            if (const auto token = alive.lock(); token && *token) PickFromScreen();
        });
    }
}

Rect ColorPicker::SVRect() const {
    // The square takes what the bars and the value row leave (the width may be stretched by the parent).
    Rect c = ContentRect();
    float fixed = kPickerGap + kPickerBarH + (showAlpha ? 8.0f + kPickerBarH : 0.0f) + kPickerGap + GetTheme().controlHeight;
    return {c.x, c.y, c.w, std::max(40.0f, std::round(c.h - fixed))};
}

Rect ColorPicker::HueRect() const {
    Rect sv = SVRect();
    return {sv.x, sv.Bottom() + kPickerGap, sv.w, kPickerBarH};
}

Rect ColorPicker::AlphaRect() const {
    Rect h = HueRect();
    return showAlpha ? Rect{h.x, h.Bottom() + 8.0f, h.w, kPickerBarH} : Rect{h.x, h.Bottom(), h.w, 0.0f};
}

Rect ColorPicker::SwatchRect() const {
    Rect a = AlphaRect();
    float s = GetTheme().controlHeight;
    return {a.x, a.Bottom() + kPickerGap, s, s};
}

void ColorPicker::OnUpdate(float) {
    const Theme& t = GetTheme();
    state_.Update(*this);
    IPlatformServices* p = Platform();
    const bool canPick = p && p->CanPickScreenColor();
    if (eyedropper_->visible != canPick) {
        eyedropper_->visible = canPick;
        Invalidate();
    }
    // Leaving the value field commits it like Enter.
    if (textFocused_ && !text_->IsFocused()) text_->onSubmit(text_->Text());
    textFocused_ = text_->IsFocused();
    Vec2 sv{sat_, 1.0f - val_};
    if (!init_) {
        svThumb_.Snap(sv);
        hueThumb_.Snap(hue_ / 360.0f);
        alphaThumb_.Snap(alpha_);
        init_ = true;
    }
    Spring follow = drag_ != Part::None ? Spring::FromResponse(0.06f, 1.0f) : t.springFast;
    svThumb_.Set(sv, follow);
    hueThumb_.Set(hue_ / 360.0f, follow);
    alphaThumb_.Set(alpha_, follow);
    grab_.Set(drag_ != Part::None ? 1.0f : 0.0f, t.springFast);
}

Vec2 ColorPicker::OnMeasure(Vec2 available) {
    const Theme& t = GetTheme();
    float w = std::isfinite(available.x) && available.x > 0.0f ? std::min(available.x, 300.0f) : 280.0f;
    float h = std::round(w * 0.62f) + kPickerGap + kPickerBarH + (showAlpha ? 8.0f + kPickerBarH : 0.0f) + kPickerGap + t.controlHeight;
    eyedropper_->Measure({t.controlHeight, t.controlHeight});
    formatBox_->Measure({kFormatBoxW, t.controlHeight});
    text_->Measure({w, t.controlHeight});
    return {w, h};
}

void ColorPicker::OnArrange(const Rect&) {
    // Value row: swatch, eyedropper, format, field (takes the rest).
    Rect sw = SwatchRect();
    Rect c = ContentRect();
    float x = sw.Right() + kRowGap;
    if (eyedropper_->visible) {
        eyedropper_->Arrange({x, sw.y, sw.h, sw.h});
        x += sw.h + kRowGap;
    }
    formatBox_->Arrange({x, sw.y, kFormatBoxW, sw.h});
    x += kFormatBoxW + kRowGap;
    text_->Arrange({x, sw.y, std::max(0.0f, c.Right() - x), sw.h});
}

void ColorPicker::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    const float grab = grab_.Value();

    // Saturation / value square: white -> pure hue across, then transparent -> black down on top. The
    // two linear gradients compose exactly to HSV (color = v * mix(white, hue, s)) with no diagonal seam.
    Rect sv = SVRect();
    CornerRadii rad(t.radius);
    Color pure = Color::FromHSV(hue_, 1.0f, 1.0f);
    dl.FillRect(sv, Paint::Horizontal(Colors::White, pure), rad);
    dl.FillRect(sv, Paint::Vertical(Color::Black(0.0f), Colors::Black), rad);
    dl.StrokeRect(sv, Color::White(0.08f), 1.0f, rad);
    Vec2 tp = svThumb_.Value();
    Vec2 thumb{sv.x + sv.w * Saturate(tp.x), sv.y + sv.h * Saturate(tp.y)};
    float tr = 7.0f + 2.0f * (drag_ == Part::SV ? grab : 0.0f);
    dl.Shadow(Rect::FromCenter(thumb, {tr * 2.0f, tr * 2.0f}), CornerRadii(tr), {{0.0f, 1.0f}, 4.0f, 0.0f, Color::Black(0.45f)});
    dl.FillCircle(thumb, tr, Color::FromHSV(hue_, sat_, val_));
    dl.StrokeCircle(thumb, tr - 1.0f, Colors::White, 2.5f);

    // Hue bar.
    Rect hb = HueRect();
    CornerRadii pill(kPickerBarH * 0.5f);
    dl.FillRect(hb, Paint::Linear({hb.x, 0.0f}, {hb.Right(), 0.0f},
                                  {{0.0f, Color::FromHSV(0, 1, 1)}, {1.0f / 6.0f, Color::FromHSV(60, 1, 1)},
                                   {2.0f / 6.0f, Color::FromHSV(120, 1, 1)}, {3.0f / 6.0f, Color::FromHSV(180, 1, 1)},
                                   {4.0f / 6.0f, Color::FromHSV(240, 1, 1)}, {5.0f / 6.0f, Color::FromHSV(300, 1, 1)},
                                   {1.0f, Color::FromHSV(360, 1, 1)}}),
                pill);
    // Bar thumbs stay inside the bar (centers inset by the radius), so the ends are reachable and visible.
    auto barThumb = [&](const Rect& bar, float f, Color fill, bool active) {
        const float inset = bar.h * 0.5f;
        Vec2 c{bar.x + inset + (bar.w - 2.0f * inset) * Saturate(f), bar.Center().y};
        float r = bar.h * 0.5f + 2.0f + (active ? 2.0f * grab : 0.0f);
        dl.Shadow(Rect::FromCenter(c, {r * 2.0f, r * 2.0f}), CornerRadii(r), {{0.0f, 1.0f}, 3.0f, 0.0f, Color::Black(0.4f)});
        dl.FillCircle(c, r, fill);
        dl.StrokeCircle(c, r - 1.0f, Colors::White, 2.5f);
    };
    barThumb(hb, hueThumb_.Value(), pure, drag_ == Part::Hue);

    // Alpha bar over a checkerboard.
    Color opaque = Color::FromHSV(hue_, sat_, val_);
    if (showAlpha) {
        Rect ab = AlphaRect();
        dl.PushClipRect(ab, pill.topLeft);
        DrawChecker(dl, ab, 6.0f, Color::Hex(0xCCCCCCu), Colors::White);
        dl.PopClipRect();
        dl.FillRect(ab, Paint::Horizontal(opaque.WithAlpha(0.0f), opaque), pill);
        barThumb(ab, alphaThumb_.Value(), Color::Mix(Colors::White, opaque, alpha_), drag_ == Part::Alpha);
    }

    // Preview swatch (checker shows through translucent colors).
    Rect sw = SwatchRect();
    dl.PushClipRect(sw, t.radius);
    DrawChecker(dl, sw, 6.0f, Color::Hex(0xCCCCCCu), Colors::White);
    dl.PopClipRect();
    dl.FillRect(sw, GetColor(), CornerRadii(t.radius));
    dl.StrokeRect(sw, t.border, 1.0f, CornerRadii(t.radius));
    DrawFocusRing(dl, sv, rad, t, state_.focus.Value());
    if (alpha < 1.0f) dl.PopOpacity();
}

void ColorPicker::DragTo(Vec2 p) {
    // Bars map their inner span (inset by the thumb radius) to 0..1, like the thumbs are drawn.
    auto along = [](const Rect& bar, float x) {
        const float inset = bar.h * 0.5f;
        const float span = bar.w - 2.0f * inset;
        return span > 0.0f ? Saturate((x - bar.x - inset) / span) : 0.0f;
    };
    switch (drag_) {
    case Part::SV: {
        Rect sv = SVRect();
        sat_ = sv.w > 0.0f ? Saturate((p.x - sv.x) / sv.w) : 0.0f;
        val_ = sv.h > 0.0f ? 1.0f - Saturate((p.y - sv.y) / sv.h) : 0.0f;
        break;
    }
    case Part::Hue: hue_ = along(HueRect(), p.x) * 359.999f; break;
    case Part::Alpha: alpha_ = along(AlphaRect(), p.x); break;
    case Part::None: return;
    }
    Changed(true);
}

bool ColorPicker::OnMouseDown(const MouseEvent& e) {
    if (e.button == MouseButton::Right) {
        RebuildMenu();  // the context then opens it (copy shows the current values)
        return false;
    }
    if (e.button != MouseButton::Left) return false;
    if (SVRect().Contains(e.pos)) drag_ = Part::SV;
    else if (HueRect().Expanded(Vec2{0.0f, 4.0f}).Contains(e.pos)) drag_ = Part::Hue;
    else if (showAlpha && AlphaRect().Expanded(Vec2{0.0f, 4.0f}).Contains(e.pos)) drag_ = Part::Alpha;
    else return true;
    DragTo(e.pos);
    return true;
}

bool ColorPicker::OnMouseMove(const MouseEvent& e) {
    if (drag_ == Part::None) return false;
    DragTo(e.pos);
    return true;
}

bool ColorPicker::OnMouseUp(const MouseEvent&) {
    drag_ = Part::None;
    Invalidate();
    return true;
}

bool ColorPicker::OnKeyDown(const KeyEvent& e) {
    if (e.key == Key::F10 && e.mods.shift) {
        RebuildMenu();  // the context opens it
        return false;
    }
    if (e.mods.ctrl && !e.mods.shift && !e.mods.alt) {
        if (e.key == Key::C) {
            CopyToClipboard(format_);
            return true;
        }
        if (e.key == Key::V) return PasteFromClipboard();
    }
    float k = e.mods.shift ? 10.0f : 1.0f;
    HSV h = GetHSV();
    bool ctrl = e.mods.ctrl;
    switch (e.key) {
    case Key::Left: if (ctrl) h.h -= 2.0f * k; else h.s -= 0.01f * k; break;
    case Key::Right: if (ctrl) h.h += 2.0f * k; else h.s += 0.01f * k; break;
    case Key::Up: if (ctrl) h.a += 0.01f * k; else h.v += 0.01f * k; break;
    case Key::Down: if (ctrl) h.a -= 0.01f * k; else h.v -= 0.01f * k; break;
    default: return false;
    }
    SetHSV(h);
    return true;
}

} // namespace ideX::ui
