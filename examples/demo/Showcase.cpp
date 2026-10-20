#include "Showcase.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

using namespace ideX;
using namespace ideX::ui;

namespace demo {

Widget* Card(Widget* parent, std::string_view title, std::string_view subtitle) {
    auto* card = parent->Add<Panel>(Panel::Variant::Card);
    card->layout.gap = 10.0f;
    card->layout.padding = EdgeInsets(16.0f);
    card->Add<Label>(std::string(title), Label::Role::Large);
    if (!subtitle.empty()) {
        auto* sub = card->Add<Label>(std::string(subtitle), Label::Role::Muted);
        sub->wrap = true;
    }
    return card;
}

namespace {

Widget* Row(Widget* parent, float gap = 8.0f) {
    auto* row = parent->Add<Widget>();
    row->layout.Row().Gap(gap);
    row->layout.align = Align::Center;
    return row;
}

Widget* Column(Widget* parent, float gap = 14.0f) {
    auto* col = parent->Add<Widget>();
    col->layout.gap = gap;
    col->layout.width = Length::Fill();
    return col;
}

ScrollView* PageScroller(Widget* page) {
    auto* scroll = page->Add<ScrollView>();
    scroll->layout.height = Length::Fill();
    scroll->Content()->layout.padding = EdgeInsets(0.0f, 0.0f, 12.0f, 8.0f);
    scroll->Content()->layout.gap = 14.0f;
    return scroll;
}

// ===========================================================================
// Widgets page
// ===========================================================================
void OpenDemoWindow(Context& ctx, bool glass) {
    static int counter = 0;
    ++counter;
    float off = float((counter - 1) % 6) * 28.0f;
    char title[32];
    std::snprintf(title, sizeof(title), glass ? "Glass window %d" : "Window %d", counter);
    auto* w = ctx.Root()->Add<Window>(title, Vec2{360.0f + off, 120.0f + off}, Vec2{320.0f, 250.0f});
    w->glass = glass;
    w->Add<Label>("Drag the title bar, resize from the corner, click to raise.", Label::Role::Muted)->wrap = true;
    auto* s = w->Add<Slider>(0.0f, 1.0f, 0.4f);
    auto* p = w->Add<ProgressBar>(0.4f);
    s->onChange = [p](float v) { p->SetValue(v); };
    w->Add<Checkbox>("Remember position", true);
    auto* close = w->Add<Button>("Close", ButtonVariant::Primary);
    close->layout.alignSelf = AlignSelf::End;
    close->onClick = [w] { w->Close(); };
    w->onClose = [w] { w->Remove(); };
}

} // namespace

void BuildWidgetsPage(Widget* page, Context& ctx) {
    ScrollView* scroll = PageScroller(page);
    Widget* content = scroll->Content();
    content->layout.Row().Gap(14.0f);
    content->layout.align = Align::Start;
    Widget* left = Column(content);
    Widget* right = Column(content);

    // --- Buttons ------------------------------------------------------------------------
    {
        Widget* card = Card(left, "Buttons", "Hover glows, press squashes, Tab shows the focus ring.");
        Widget* row = Row(card);
        auto* counter = card->Add<Label>("Clicked 0 times", Label::Role::Muted);
        auto clicks = std::make_shared<int>(0);
        auto bump = [counter, clicks] {
            ++*clicks;
            counter->text = "Clicked " + std::to_string(*clicks) + (*clicks == 1 ? " time" : " times");
        };
        row->Add<Button>("Primary", ButtonVariant::Primary)->onClick = bump;
        row->Add<Button>("Secondary")->onClick = bump;
        row->Add<Button>("Ghost", ButtonVariant::Ghost)->onClick = bump;
        auto* danger = row->Add<Button>("Delete", ButtonVariant::Danger);
        danger->onClick = bump;
        danger->tooltip = "Destructive actions get their own color";

        Widget* row2 = Row(card);
        auto* add = row2->Add<Button>("Add", ButtonVariant::Secondary);
        add->icon = "\xEE\x9C\x90";  // U+E710 (Segoe Fluent Icons: Add)
        add->onClick = bump;
        auto* settings = row2->Add<Button>("", ButtonVariant::Ghost);
        settings->icon = "\xEE\x9C\x93";  // U+E713 Settings
        settings->tooltip = "Icon-only button (glyph from the icon font fallback)";
        auto* disabled = row2->Add<Button>("Disabled");
        disabled->enabled = false;
        auto* enable = row2->Add<Toggle>("enable");
        enable->onChange = [disabled](bool on) { disabled->enabled = on; };
    }

    // --- Selection --------------------------------------------------------------------------
    {
        Widget* card = Card(left, "Selection", "The check mark is drawn with an animated stroke trim.");
        card->Add<Checkbox>("Enable notifications", true);
        card->Add<Checkbox>("Send anonymous statistics");
        auto* all = card->Add<Checkbox>("Disable the toggles below");
        Widget* row = Row(card, 18.0f);
        auto* t1 = row->Add<Toggle>("Wi-Fi", true);
        auto* t2 = row->Add<Toggle>("Bluetooth");
        all->onChange = [t1, t2](bool on) {
            t1->enabled = !on;
            t2->enabled = !on;
        };
        Widget* row2 = Row(card);
        row2->Add<Label>("Quality");
        auto* combo = row2->Add<ComboBox>(std::vector<std::string>{"Low", "Medium", "High", "Ultra", "Cinematic"}, 2);
        combo->tooltip = "Keyboard: Space opens, arrows move, Enter picks";
        auto* many = row2->Add<ComboBox>(std::vector<std::string>{}, -1);
        for (int i = 1; i <= 40; ++i) many->items.push_back("Option " + std::to_string(i));
        many->placeholder = "40 options...";
    }

    // --- Windows ------------------------------------------------------------------------------
    {
        Widget* card = Card(left, "Windows", "Floating, draggable, resizable; z-order follows clicks.");
        Widget* row = Row(card);
        row->Add<Button>("Open window", ButtonVariant::Primary)->onClick = [&ctx] { OpenDemoWindow(ctx, false); };
        row->Add<Button>("Open glass window")->onClick = [&ctx] { OpenDemoWindow(ctx, true); };
    }

    // --- Inputs ---------------------------------------------------------------------------------
    {
        Widget* card = Card(right, "Text input", "Caret glides, selection with mouse or Shift, Ctrl+C/X/V, Ctrl+Z/Y, IME composition.");
        auto* name = card->Add<TextBox>("", "Your name");
        name->layout.width = Length::Fill();
        auto* hello = card->Add<Label>("Hello, stranger!", Label::Role::Muted);
        name->onChange = [hello](const std::string& s) { hello->text = "Hello, " + (s.empty() ? std::string("stranger") : s) + "!"; };
        auto* longText = card->Add<TextBox>("A long line of text that scrolls horizontally when the caret moves past the edge");
        longText->layout.width = Length::Fill();
        auto* secret = card->Add<TextBox>("hunter2", "Password");
        secret->password = true;
        secret->layout.width = Length::Fill();
        secret->tooltip = "Password mode: masked, copying disabled";
        auto* notes = card->Add<TextBox>(
            "Multi-line text box: long lines wrap at word boundaries, Enter starts a new line and the view "
            "scrolls on a spring.\nUp / Down keep the column, PageUp / PageDown move by a page.\n\nUndo with Ctrl+Z.",
            "Notes");
        notes->multiline = true;
        notes->visibleLines = 4;
        notes->layout.width = Length::Fill();
    }
    {
        Widget* card = Card(right, "Values", "Slider thumb rides a spring; the bar follows with its own.");
        Widget* row = Row(card, 12.0f);
        auto* slider = row->Add<Slider>(0.0f, 100.0f, 35.0f);
        slider->layout.width = Length::Fill();
        auto* value = row->Add<Label>("35");
        value->layout.minWidth = 32.0f;
        auto* bar = card->Add<ProgressBar>(0.35f);
        bar->layout.width = Length::Fill();
        slider->onChange = [value, bar](float v) {
            value->text = std::to_string(int(std::lround(v)));
            bar->SetValue(v / 100.0f);
        };
        Widget* row2 = Row(card, 12.0f);
        auto* busy = row2->Add<ProgressBar>();
        busy->indeterminate = true;
        busy->layout.width = Length::Fill();
        row2->Add<Spinner>(22.0f);
        row2->Add<Spinner>(16.0f)->color = Colors::Emerald;
        auto* stepped = card->Add<Slider>(0.0f, 10.0f, 5.0f);
        stepped->step = 1.0f;
        stepped->layout.width = Length::Fill();
        stepped->tooltip = "Stepped slider (step = 1); arrow keys, Home / End, PageUp / PageDown";
    }
    {
        Widget* card = Card(right, "Scroll view", "Spring scrolling, auto-hiding scrollbar you can drag.");
        auto* list = card->Add<ScrollView>();
        list->layout.height = 180;
        list->Content()->layout.gap = 2.0f;
        for (int i = 1; i <= 40; ++i) {
            auto* item = list->Add<Widget>();
            item->layout.Row().Gap(10.0f);
            item->layout.padding = EdgeInsets(8.0f, 6.0f);
            item->layout.align = Align::Center;
            item->onPaint = [item](DrawList& dl, const Rect& r) {
                if (item->IsHovered()) dl.FillRect(r, item->GetTheme().hoverOverlay, CornerRadii(6.0f));
            };
            auto* dot = item->Add<Widget>();
            dot->layout.Size(10, 10);
            Color c = Color(HSL{float(i * 37 % 360), 0.7f, 0.6f});
            dot->onPaint = [c](DrawList& dl, const Rect& r) { dl.FillCircle(r.Center(), 5.0f, c); };
            item->Add<Label>("Row " + std::to_string(i));
            item->Add<Widget>()->layout.width = Length::Fill();
            item->Add<Label>(std::to_string(i * 13 % 97) + " KB", Label::Role::Muted);
        }
    }
}

// ===========================================================================
// DrawList page: every primitive, drawn directly in a custom widget.
// ===========================================================================
namespace {

class DrawListCanvas final : public Widget {
public:
    static constexpr float kCellW = 250.0f, kCellH = 190.0f, kGap = 14.0f;
    static constexpr int kCells = 16;

    void OnUpdate(float dt) override {
        time_ += dt;
        RequestFrame();  // trim / dash animations; stops when the tab is hidden
    }
    Vec2 OnMeasure(Vec2 available) override {
        float w = std::isfinite(available.x) ? available.x : 1000.0f;
        int cols = std::max(1, int((w + kGap) / (kCellW + kGap)));
        int rows = (kCells + cols - 1) / cols;
        return {w, rows * (kCellH + kGap)};
    }
    void OnPaint(DrawList& dl) override {
        Rect c = ContentRect();
        int cols = std::max(1, int((c.w + kGap) / (kCellW + kGap)));
        for (int i = 0; i < kCells; ++i) {
            Rect cell{c.x + float(i % cols) * (kCellW + kGap), c.y + float(i / cols) * (kCellH + kGap), kCellW, kCellH};
            if (!dl.IsVisible(cell)) continue;
            PaintCell(dl, i, cell);
        }
    }

private:
    void PaintCell(DrawList& dl, int index, const Rect& cell) {
        const Theme& t = GetTheme();
        dl.FillRect(cell, t.surface, CornerRadii(t.radiusLarge));
        dl.StrokeRect(cell, t.border, 1.0f, CornerRadii(t.radiusLarge));
        static const char* titles[kCells] = {
            "Rounded rect, per-corner radii", "Linear gradients", "Radial gradient", "Angular (conic)",
            "Diamond gradient", "Stroke alignment", "Circles & ellipses", "Arcs & caps",
            "Lines & caps", "Polyline joins", "Dashes", "Bezier curves",
            "Paths: star, heart", "Concave polygon", "FillRect4 (color picker)", "Text",
        };
        dl.Text(t.Font(), t.fontSizeSmall, Vec2{cell.x + 12.0f, cell.y + 10.0f}, titles[index], t.textMuted);
        Rect a{cell.x + 16.0f, cell.y + 36.0f, cell.w - 32.0f, cell.h - 52.0f};
        Vec2 m = a.Center();
        Color accent = t.accent;
        const float time = time_;

        switch (index) {
        case 0:
            dl.FillRect(a.Inset(EdgeInsets(20.0f, 6.0f)), Paint::Vertical(accent.Lighten(0.1f), accent.Darken(0.1f)),
                        CornerRadii(4.0f, 28.0f, 4.0f, 28.0f));
            break;
        case 1: {
            Rect r1{a.x, a.y, a.w, a.h * 0.45f};
            Rect r2{a.x, a.y + a.h * 0.55f, a.w, a.h * 0.45f};
            dl.FillRect(r1, Paint::Horizontal(Colors::Violet, Colors::Sky), CornerRadii(8.0f));
            dl.FillRect(r2, Paint::LinearAngle(135.0f, {{0.0f, Colors::Rose}, {0.5f, Colors::Amber}, {1.0f, Colors::Emerald}})
                                .Space(ColorSpace::Oklab), CornerRadii(8.0f));
            break;
        }
        case 2:
            dl.FillCircle(m, a.h * 0.5f, Paint::Radial(m + Vec2{-14.0f, -14.0f}, a.h * 0.7f,
                                                         {{0.0f, Colors::White}, {0.35f, Colors::Sky}, {1.0f, Colors::Indigo}}));
            break;
        case 3:
            dl.FillCircle(m, a.h * 0.5f,
                          Paint::Angular(m, time * 0.8f,
                                         {{0.0f, Colors::Red}, {0.17f, Colors::Yellow}, {0.33f, Colors::Green}, {0.5f, Colors::Cyan},
                                          {0.67f, Colors::Blue}, {0.83f, Colors::Fuchsia}, {1.0f, Colors::Red}}));
            dl.FillCircle(m, a.h * 0.22f, t.surface);
            break;
        case 4:
            dl.FillRect(Rect::FromCenter(m, {a.h, a.h}),
                        Paint::Diamond(m, {a.h * 0.5f, a.h * 0.5f}, {{0.0f, Colors::Amber}, {0.6f, Colors::Rose}, {1.0f, Colors::Indigo}}),
                        CornerRadii(10.0f));
            break;
        case 5: {
            const StrokeAlign aligns[] = {StrokeAlign::Inside, StrokeAlign::Center, StrokeAlign::Outside};
            const char* names[] = {"inside", "center", "outside"};
            for (int k = 0; k < 3; ++k) {
                Rect r{a.x + 8.0f + float(k) * (a.w / 3.0f), a.y + 22.0f, a.w / 3.0f - 24.0f, a.w / 3.0f - 24.0f};
                dl.FillRect(r, t.control, CornerRadii(6.0f));
                dl.StrokeRect(r, accent.WithAlpha(0.8f), 6.0f, CornerRadii(6.0f), aligns[k]);
                dl.StrokeRect(r, t.text, 1.0f, CornerRadii(6.0f), StrokeAlign::Center);
                dl.Text(t.Font(), t.fontSizeSmall, Vec2{r.x, r.Bottom() + 14.0f}, names[k], t.textMuted);
            }
            break;
        }
        case 6:
            dl.FillCircle({a.x + a.h * 0.5f, m.y}, a.h * 0.45f, Colors::Emerald.WithAlpha(0.85f));
            dl.StrokeCircle({a.x + a.h * 0.5f, m.y}, a.h * 0.45f, Colors::White.WithAlpha(0.6f), 2.0f);
            dl.FillEllipse({a.Right() - a.w * 0.28f, m.y}, {a.w * 0.25f, a.h * 0.3f}, Colors::Violet.WithAlpha(0.8f));
            dl.StrokeEllipse({a.Right() - a.w * 0.28f, m.y}, {a.w * 0.25f, a.h * 0.3f}, Colors::White.WithAlpha(0.5f), 3.0f);
            break;
        case 7: {
            float progress = 0.5f + 0.5f * std::sin(time * 1.3f);
            Vec2 c1{a.x + a.h * 0.5f, m.y};
            dl.Arc(c1, a.h * 0.4f, 0.0f, kTau, t.track, 10.0f, LineCap::Butt);
            dl.Arc(c1, a.h * 0.4f, -kPi * 0.5f, kTau * progress, accent, 10.0f, LineCap::Round);
            char buf[8];
            std::snprintf(buf, sizeof(buf), "%d%%", int(progress * 100.0f));
            dl.Text(t.Font(), t.fontSize, Rect::FromCenter(c1, {60.0f, 20.0f}), buf, t.text,
                    TextOptions{TextAlign::Center, TextVAlign::Center});
            Vec2 c2{a.Right() - a.h * 0.45f, m.y};
            dl.Arc(c2, a.h * 0.38f, kPi, kPi, Colors::Amber, 8.0f, LineCap::Butt);
            dl.Arc(c2, a.h * 0.22f, kPi, kPi, Colors::Rose, 8.0f, LineCap::Round);
            break;
        }
        case 8: {
            const LineCap caps[] = {LineCap::Butt, LineCap::Round, LineCap::Square};
            for (int k = 0; k < 3; ++k) {
                float y = a.y + 18.0f + float(k) * (a.h - 36.0f) * 0.5f;
                dl.Line({a.x + 20.0f, y}, {a.Right() - 20.0f, y}, accent, 12.0f, caps[k]);
                dl.Line({a.x + 20.0f, y}, {a.Right() - 20.0f, y}, t.text, 1.0f, LineCap::Butt);
            }
            break;
        }
        case 9: {
            const LineJoin joins[] = {LineJoin::Miter, LineJoin::Round, LineJoin::Bevel};
            for (int k = 0; k < 3; ++k) {
                float x0 = a.x + 6.0f + float(k) * a.w / 3.0f, w = a.w / 3.0f - 12.0f;
                const Vec2 pts[] = {{x0, a.Bottom() - 10.0f}, {x0 + w * 0.5f, a.y + 14.0f}, {x0 + w, a.Bottom() - 10.0f}};
                dl.Polyline(pts, Colors::Sky, StrokeStyle(10.0f, LineCap::Butt, joins[k]));
            }
            break;
        }
        case 10: {
            StrokeStyle dashed(3.0f, LineCap::Round);
            dashed.Dash({10.0f, 7.0f}, -time * 30.0f);
            Path rect;
            rect.AddRect(a.Inset(8.0f), CornerRadii(12.0f));
            dl.StrokePath(rect, accent, dashed);
            StrokeStyle dots(4.0f, LineCap::Round);
            dots.Dash({0.1f, 9.0f}, time * 20.0f);
            Path circle;
            circle.AddCircle(m, a.h * 0.25f);
            dl.StrokePath(circle, Colors::Amber, dots);
            break;
        }
        case 11: {
            Vec2 p0{a.x, a.Bottom()}, p3{a.Right(), a.y};
            Vec2 p1{a.x + a.w * 0.2f + std::sin(time) * 30.0f, a.y}, p2{a.x + a.w * 0.8f, a.Bottom() + std::cos(time) * 20.0f};
            dl.Line(p0, p1, t.textMuted, 1.0f);
            dl.Line(p3, p2, t.textMuted, 1.0f);
            dl.FillCircle(p1, 4.0f, t.textMuted);
            dl.FillCircle(p2, 4.0f, t.textMuted);
            StrokeStyle s(4.0f, LineCap::Round);
            s.Trim(0.0f, 0.5f + 0.5f * std::sin(time * 1.7f));
            dl.Bezier(p0, p1, p2, p3, Paint::Horizontal(Colors::Fuchsia, Colors::Sky).Relative(), s);
            break;
        }
        case 12: {
            Path star;
            star.AddStar({a.x + a.h * 0.5f, m.y}, 5, a.h * 0.48f, a.h * 0.2f, time * 0.3f);
            dl.FillPath(star, Paint::Vertical(Colors::Yellow, Colors::Orange).Relative());
            dl.StrokePath(star, Colors::White.WithAlpha(0.6f), StrokeStyle(1.5f, LineCap::Round, LineJoin::Round));
            Vec2 h{a.Right() - a.h * 0.55f, m.y - a.h * 0.15f};
            float s = a.h * 0.42f;
            Path heart;
            heart.MoveTo(h + Vec2{0.0f, s * 0.35f})
                .CubicTo(h + Vec2{-s * 1.1f, -s * 0.45f}, h + Vec2{-s * 0.45f, -s * 1.05f}, h + Vec2{0.0f, -s * 0.4f})
                .CubicTo(h + Vec2{s * 0.45f, -s * 1.05f}, h + Vec2{s * 1.1f, -s * 0.45f}, h + Vec2{0.0f, s * 0.35f})
                .Close();
            dl.FillPath(heart, Colors::Rose);
            break;
        }
        case 13: {
            const Vec2 pts[] = {{a.x + 10.0f, a.y + 5.0f},       {a.x + a.w * 0.5f, a.y + a.h * 0.45f},
                                {a.Right() - 10.0f, a.y + 5.0f}, {a.Right() - a.w * 0.2f, a.Bottom() - 5.0f},
                                {a.x + a.w * 0.5f, a.y + a.h * 0.7f}, {a.x + a.w * 0.2f, a.Bottom() - 5.0f}};
            dl.FillPolygon(pts, Colors::Teal.WithAlpha(0.85f));
            dl.Polyline(pts, Colors::White.WithAlpha(0.5f), StrokeStyle(1.5f, LineCap::Butt, LineJoin::Round), true);
            break;
        }
        case 14: {
            Rect r{a.x, a.y, a.w - 30.0f, a.h};
            Color hue = Color::FromHSV(std::fmod(time * 20.0f, 360.0f), 1.0f, 1.0f);
            dl.FillRect4(r, Colors::White, hue, Colors::Black, Colors::Black, CornerRadii(8.0f));
            Rect bar{a.Right() - 18.0f, a.y, 18.0f, a.h};
            Paint hues = Paint::Linear({0.0f, 0.0f}, {0.0f, 1.0f},
                                       {{0.0f, Colors::Red}, {0.17f, Colors::Yellow}, {0.33f, Colors::Green}, {0.5f, Colors::Cyan},
                                        {0.67f, Colors::Blue}, {0.83f, Colors::Fuchsia}, {1.0f, Colors::Red}});
            dl.FillRect(bar, hues.Relative(), CornerRadii(9.0f));
            break;
        }
        case 15: {
            dl.Text(t.BoldFont(), 26.0f, Vec2{a.x, a.y - 4.0f}, "Aa Яя 123", Paint::Horizontal(accent, Colors::Fuchsia).Relative());
            TextOptions wrap;
            wrap.wrap = true;
            dl.Text(t.Font(), t.fontSizeSmall, Rect{a.x, a.y + 34.0f, a.w, 40.0f},
                    "Wrapped text breaks at word boundaries inside its box.", t.text, wrap);
            TextOptions ell;
            ell.ellipsis = true;
            dl.Text(t.Font(), t.fontSize, Rect{a.x, a.Bottom() - 22.0f, a.w * 0.7f, 22.0f},
                    "Ellipsis cuts a line that is far too long", t.textMuted, ell);
            break;
        }
        default: break;
        }
    }

    float time_ = 0.0f;
};

} // namespace

void BuildDrawListPage(Widget* page) {
    ScrollView* scroll = PageScroller(page);
    auto* intro = scroll->Add<Label>(
        "Everything below is immediate-mode drawing through DrawList in a custom widget's OnPaint: "
        "SDF shapes, tessellated paths, gradients and text in a single batch.",
        Label::Role::Muted);
    intro->wrap = true;
    scroll->Add<DrawListCanvas>();
}

// ===========================================================================
// Effects page: background blur, shadows, noise, layer blur, blend modes.
// ===========================================================================
namespace {

class EffectsCanvas final : public Widget {
public:
    float blur = 28.0f;
    float noise = 0.04f;
    bool animate = true;

    EffectsCanvas() { clipChildren = true; }
    // Draws a glass card: keeps the page out of group-opacity layers while it fades.
    bool PaintsBackdrop() const override { return true; }

    void OnUpdate(float dt) override {
        if (animate) {
            time_ += dt;
            RequestFrame();
        }
    }
    Vec2 OnMeasure(Vec2) override { return {600.0f, 460.0f}; }

    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        Rect b = Bounds();
        CornerRadii outer(t.radiusLarge);
        dl.PushClipRect(b, t.radiusLarge);
        dl.FillRect(b, Paint::Vertical(Color::Hex(0x1B1F3Au), Color::Hex(0x0C0E16u)));
        // Moving color blobs (what the glass blurs).
        const Color colors[] = {Colors::Violet, Colors::Sky, Colors::Rose, Colors::Amber, Colors::Emerald};
        for (int i = 0; i < 5; ++i) {
            float ph = time_ * (0.25f + 0.07f * float(i)) + float(i) * 1.7f;
            Vec2 c{b.x + b.w * (0.5f + 0.38f * std::sin(ph)), b.y + b.h * (0.5f + 0.36f * std::cos(ph * 1.3f))};
            float r = 90.0f + 30.0f * float(i % 3);
            dl.FillCircle(c, r, Paint::Radial(c, r, colors[i], colors[i].WithAlpha(0.0f)));
        }
        // Bold shapes behind the glass make the blur obvious.
        for (int i = 0; i < 6; ++i) {
            float x = b.x + 40.0f + float(i) * 70.0f;
            dl.FillRect({x, b.y + 60.0f + 25.0f * std::sin(time_ + float(i)), 34.0f, 140.0f}, colors[i % 5].WithAlpha(0.9f),
                        CornerRadii(17.0f));
        }

        // Glass card.
        Rect glass{b.x + 30.0f, b.y + 120.0f, std::min(360.0f, b.w * 0.5f), 210.0f};
        BoxStyle g = BoxStyle::Glass(22.0f, true);
        g.backdropBlur = blur;
        g.noise.opacity = noise;
        DrawBox(dl, glass, g);
        dl.Text(t.BoldFont(), 22.0f, Vec2{glass.x + 22.0f, glass.y + 20.0f}, "Frosted glass", Colors::White);
        TextOptions wrap;
        wrap.wrap = true;
        dl.Text(t.Font(), t.fontSize, Rect{glass.x + 22.0f, glass.y + 56.0f, glass.w - 44.0f, 80.0f},
                "One BoxStyle: background blur, translucent fills, gradient stroke, drop shadow and grain.",
                Colors::White.WithAlpha(0.8f), wrap);

        // Shadow column.
        float sx = b.Right() - 230.0f;
        for (int i = 0; i < 3; ++i) {
            Rect r{sx, b.y + 40.0f + float(i) * 90.0f, 90.0f, 60.0f};
            BoxStyle s;
            s.Radius(12.0f).Fill(Colors::White);
            AddElevation(s, 1.0f + float(i) * 2.0f);
            DrawBox(dl, r, s);
        }
        {
            Rect inner{sx + 115.0f, b.y + 40.0f, 90.0f, 60.0f};
            BoxStyle s;
            s.Radius(12.0f).Fill(Color::Hex(0x2A2F45u));
            s.Shadow({{0.0f, 3.0f}, 10.0f, 0.0f, Color::Black(0.7f), true});
            DrawBox(dl, inner, s);
            Rect glow{sx + 115.0f, b.y + 130.0f, 90.0f, 60.0f};
            BoxStyle gs;
            gs.Radius(30.0f).Fill(Paint::Horizontal(Colors::Fuchsia, Colors::Violet));
            gs.Shadow({{0.0f, 0.0f}, 24.0f, 2.0f, Colors::Fuchsia.WithAlpha(0.8f)});
            DrawBox(dl, glow, gs);
            Rect grain{sx + 115.0f, b.y + 220.0f, 90.0f, 60.0f};
            BoxStyle ns;
            ns.Radius(12.0f).Fill(Colors::Indigo).Noise(0.25f, 1.0f, true);
            DrawBox(dl, grain, ns);
        }

        // Layer blur + blend modes.
        float by = b.Bottom() - 110.0f;
        LayerDesc blurred;
        blurred.blur = 4.0f + 4.0f * (0.5f + 0.5f * std::sin(time_ * 2.0f));
        dl.PushLayer(blurred);
        dl.FillRect({b.x + 30.0f, by, 90.0f, 70.0f}, Colors::Sky, CornerRadii(12.0f));
        dl.Text(t.BoldFont(), 18.0f, Vec2{b.x + 44.0f, by + 24.0f}, "blur", Colors::White);
        dl.PopLayer();
        const BlendMode modes[] = {BlendMode::Multiply, BlendMode::Screen, BlendMode::Overlay, BlendMode::Difference};
        const char* names[] = {"multiply", "screen", "overlay", "difference"};
        for (int i = 0; i < 4; ++i) {
            Vec2 c{b.x + 180.0f + float(i) * 100.0f, by + 30.0f};
            dl.FillCircle(c + Vec2{-12.0f, 0.0f}, 26.0f, Colors::Amber);
            LayerDesc l;
            l.blend = modes[i];
            dl.PushLayer(l);
            dl.FillCircle(c + Vec2{12.0f, 0.0f}, 26.0f, Colors::Sky);
            dl.PopLayer();
            dl.Text(t.Font(), t.fontSizeSmall, Rect{c.x - 45.0f, c.y + 34.0f, 90.0f, 16.0f}, names[i], Colors::White.WithAlpha(0.8f),
                    TextOptions{TextAlign::Center, TextVAlign::Top});
        }
        dl.PopClipRect();
        dl.StrokeRect(b, t.border, 1.0f, outer);
    }

private:
    float time_ = 0.0f;
};

} // namespace

void BuildEffectsPage(Widget* page) {
    Widget* controls = Row(page, 14.0f);
    controls->Add<Label>("Background blur");
    auto* blur = controls->Add<Slider>(0.0f, 60.0f, 28.0f);
    controls->Add<Label>("Noise");
    auto* noise = controls->Add<Slider>(0.0f, 0.2f, 0.04f);
    auto* animate = controls->Add<Toggle>("Animate", true);
    auto* canvas = page->Add<EffectsCanvas>();
    canvas->layout.height = Length::Fill();
    // Group opacity (Widget::groupOpacity): the same translucent panel composited as one layer
    // (left) and with the opacity multiplied into every primitive (right).
    Widget* groupRow = Row(page, 14.0f);
    groupRow->Add<Label>("Panel opacity");
    auto* groupAlpha = groupRow->Add<Slider>(0.0f, 1.0f, 0.5f);
    groupAlpha->layout.width = 160;
    std::array<Panel*, 2> groupPanels{};
    for (int i = 0; i < 2; ++i) {
        auto* panel = groupRow->Add<Panel>(Panel::Variant::Surface);
        panel->layout.mode = LayoutMode::Absolute;
        panel->layout.width = 260;
        panel->layout.height = 100;
        panel->opacity = 0.5f;
        panel->groupOpacity = i == 0;
        panel->Add<Label>(i == 0 ? "Group (layer)" : "Per primitive", Label::Role::Small)->layout.position = {12, 8};
        for (int k = 0; k < 2; ++k) {
            auto* card = panel->Add<Panel>(Panel::Variant::Card);
            card->style.Radius(10).Fill(k == 0 ? Color::Hex(0x5B8CFFu) : Color::Hex(0xF2557Au));
            card->layout.width = 110;
            card->layout.height = 46;
            card->layout.position = {24.0f + 76.0f * float(k), 28.0f + 10.0f * float(k)};
        }
        groupPanels[size_t(i)] = panel;
    }
    groupAlpha->onChange = [groupPanels](float v) {
        for (Panel* p : groupPanels) p->opacity = v;
    };
    blur->onChange = [canvas](float v) { canvas->blur = v; };
    noise->onChange = [canvas](float v) { canvas->noise = v; };
    animate->onChange = [canvas](bool on) {
        canvas->animate = on;
        canvas->Invalidate();
    };
}

// ===========================================================================
// Animations page: easing race, spring playground, timeline, keyframes.
// ===========================================================================
namespace {

class EasingRace final : public Widget {
public:
    EasingRace() {
        hitTestVisible = false;
        entries_ = {{
            {"Linear", Easing::Linear()},          {"OutCubic", Easing::OutCubic()},
            {"InOutCubic", Easing::InOutCubic()},  {"OutExpo", Easing::OutExpo()},
            {"InOutSine", Easing::InOutSine()},    {"OutBack", Easing::OutBack()},
            {"OutElastic", Easing::OutElastic()},  {"OutBounce", Easing::OutBounce()},
            {"CSS ease", Easing::Ease()},          {"Emphasized", Easing::Emphasized()},
            {"Steps(6)", Easing::Steps(6)},        {"Bezier(.7,-0.4,.3,1.4)", Easing::Bezier(0.7f, -0.4f, 0.3f, 1.4f)},
        }};
    }
    void OnUpdate(float dt) override {
        time_ += dt;
        RequestFrame();
    }
    Vec2 OnMeasure(Vec2 available) override {
        return {std::isfinite(available.x) ? available.x : 400.0f, float(entries_.size()) * 26.0f};
    }
    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        Rect c = ContentRect();
        // 1.4 s forward, pause, 1.4 s back, pause.
        float cycle = std::fmod(time_, 3.6f);
        float p = cycle < 1.4f ? cycle / 1.4f : cycle < 1.8f ? 1.0f : cycle < 3.2f ? 1.0f - (cycle - 1.8f) / 1.4f : 0.0f;
        float labelW = 170.0f;
        for (size_t i = 0; i < entries_.size(); ++i) {
            float y = c.y + float(i) * 26.0f;
            dl.Text(t.Font(), t.fontSizeSmall, Rect{c.x, y, labelW, 26.0f}, entries_[i].name, t.textMuted,
                    TextOptions{TextAlign::Left, TextVAlign::Center});
            Rect track{c.x + labelW, y + 12.0f, c.w - labelW - 12.0f, 2.0f};
            dl.FillRect(track, t.track, CornerRadii(1.0f));
            float v = entries_[i].easing(p);
            Vec2 dot{track.x + track.w * v, track.Center().y};
            dl.FillCircle(dot, 7.0f, Color(HSL{200.0f + float(i) * 12.0f, 0.75f, 0.62f}));
        }
    }

private:
    struct Entry {
        const char* name;
        Easing easing;
    };
    std::array<Entry, 12> entries_;
    float time_ = 0.0f;
};

// Click anywhere: the ball springs there, keeping its velocity when retargeted mid-flight.
class SpringPad final : public Widget {
public:
    Spring spring = Spring::Bouncy();

    SpringPad() { cursor = Cursor::Hand; }

    void OnUpdate(float) override {
        if (!placed_ && !Bounds().IsEmpty()) {
            ball_.Snap(Bounds().Center());
            placed_ = true;
        }
        if (ball_.IsAnimating()) {
            trail_[head_] = ball_.Value();
            head_ = (head_ + 1) % trail_.size();
            count_ = std::min(count_ + 1, trail_.size());
        } else if (count_ > 0) {
            --count_;
            RequestFrame();
        }
    }
    Vec2 OnMeasure(Vec2 available) override { return {std::isfinite(available.x) ? available.x : 300.0f, 220.0f}; }
    void OnArrange(const Rect& content) override {
        Widget::OnArrange(content);
        // Keep the ball inside when the pad is resized.
        if (placed_ && !Bounds().Contains(ball_.Target())) ball_.Set(Bounds().Center(), spring);
    }
    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        Rect b = Bounds();
        dl.FillRect(b, t.control, CornerRadii(t.radiusLarge));
        dl.StrokeRect(b, t.border, 1.0f, CornerRadii(t.radiusLarge));
        dl.PushClipRect(b, t.radiusLarge);
        Vec2 target = ball_.Target();
        dl.StrokeCircle(target, 16.0f, t.accent.WithAlpha(0.5f), 1.5f);
        for (size_t k = 0; k < count_; ++k) {
            size_t idx = (head_ + trail_.size() - 1 - k) % trail_.size();
            float a = 1.0f - float(k) / float(trail_.size());
            dl.FillCircle(trail_[idx], 12.0f * a, t.accent.WithAlpha(0.18f * a));
        }
        Vec2 v = ball_.Velocity();
        float speed = std::min(v.Length() / 2500.0f, 0.35f);
        // Squash and stretch along the velocity.
        float angle = std::atan2(v.y, v.x);
        dl.PushTransform(Transform2D::Around(ball_.Value(), Transform2D::Rotation(angle) *
                                                                Transform2D::Scale(Vec2{1.0f + speed, 1.0f - speed * 0.6f})));
        dl.Shadow(Rect::FromCenter(ball_.Value(), {32.0f, 32.0f}), CornerRadii(16.0f), {{0.0f, 6.0f}, 14.0f, 0.0f, Color::Black(0.4f)});
        dl.FillCircle(ball_.Value(), 16.0f, Paint::Radial(ball_.Value() + Vec2{-5.0f, -6.0f}, 22.0f, t.accent.Lighten(0.2f), t.accent));
        dl.PopTransform();
        dl.PopClipRect();
        dl.Text(t.Font(), t.fontSizeSmall, Vec2{b.x + 12.0f, b.y + 10.0f}, "click anywhere (try clicking quickly)", t.textMuted);
    }
    bool OnMouseDown(const MouseEvent& e) override {
        if (e.button != MouseButton::Left) return false;
        ball_.Set(e.pos, spring);
        return true;
    }

private:
    Animated<Vec2> ball_{Vec2{}};
    std::array<Vec2, 24> trail_{};
    size_t head_ = 0, count_ = 0;
    bool placed_ = false;
};

// Three bars driven by one Timeline (sequence, overlap, parallel, labels, speed, reverse).
class TimelineBars final : public Widget {
public:
    Timeline timeline;

    TimelineBars() {
        hitTestVisible = false;
        timeline.Then(Tween<float>(0.0f, 1.0f, 0.7f, Easing::OutCubic()).Bind(&v_[0]))
            .Then(Tween<float>(0.0f, 1.0f, 0.7f, Easing::OutBack()).Bind(&v_[1]), -0.35f)  // overlaps the first
            .Label("third")
            .With(Tween<Color>(Colors::Sky, Colors::Rose, 0.9f, Easing::InOutSine()).Bind(&color_))
            .At("third", Tween<float>(0.0f, 1.0f, 0.9f, Easing::OutBounce()).Bind(&v_[2]), 0.1f);
    }
    Vec2 OnMeasure(Vec2 available) override { return {std::isfinite(available.x) ? available.x : 300.0f, 3 * 26.0f}; }
    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        Rect c = ContentRect();
        const Color fixed[] = {Colors::Violet, Colors::Emerald, color_};
        for (int i = 0; i < 3; ++i) {
            Rect track{c.x, c.y + float(i) * 26.0f + 4.0f, c.w, 18.0f};
            dl.FillRect(track, t.track, CornerRadii(9.0f));
            float w = std::clamp(v_[i], 0.0f, 1.0f) * track.w;  // overshooting easings stay inside the track
            if (w > 1.0f) dl.FillRect({track.x, track.y, std::max(18.0f, w), track.h}, fixed[i], CornerRadii(9.0f));
        }
        // Playhead.
        float x = c.x + c.w * timeline.Progress();
        dl.Line({x, c.y}, {x, c.Bottom()}, t.text.WithAlpha(0.5f), 1.0f);
    }

private:
    float v_[3] = {};
    Color color_ = Colors::Sky;
};

} // namespace

void BuildAnimationsPage(Widget* page) {
    ScrollView* scroll = PageScroller(page);
    Widget* content = scroll->Content();
    content->layout.Row().Gap(14.0f);
    content->layout.align = Align::Start;
    Widget* left = Column(content);
    Widget* right = Column(content);

    {
        Widget* card = Card(left, "Easing curves", "All presets, CSS cubic-bezier and steps().");
        card->Add<EasingRace>();
    }
    {
        Widget* card = Card(left, "Keyframes", "A heartbeat: Tween<float>::Keys() on renderScale.");
        auto* heart = card->Add<Button>("\xE2\x99\xA5  Pulse", ButtonVariant::Primary);
        heart->layout.alignSelf = AlignSelf::Start;
        Keyframes<float> beat;
        beat.Add(0.0f, 1.0f)
            .Add(0.12f, 1.18f, Easing::OutCubic())
            .Add(0.24f, 0.96f, Easing::InOutSine())
            .Add(0.36f, 1.10f, Easing::OutCubic())
            .Add(0.70f, 1.0f, Easing::OutElastic(1.0f, 0.4f));
        Tween<float>& pulse = heart->animations.Add(Tween<float>().Keys(beat).Bind(&heart->renderScale), true);
        heart->onClick = [&pulse] { pulse.Play(); };
    }
    {
        Widget* card = Card(right, "Springs", "Analytic springs: exact at any frame time, velocity kept on retarget.");
        Widget* row = Row(card);
        row->Add<Label>("Preset");
        auto* preset = row->Add<ComboBox>(std::vector<std::string>{"Bouncy", "Gentle", "Snappy", "Default", "Stiff", "Slow"}, 0);
        auto* pad = card->Add<SpringPad>();
        preset->onChange = [pad](int i) {
            const Spring springs[] = {Spring::Bouncy(), Spring::Gentle(), Spring::Snappy(),
                                      Spring::Default(), Spring::Stiff(),  Spring::Slow()};
            pad->spring = springs[std::clamp(i, 0, 5)];
        };
    }
    {
        Widget* card = Card(right, "Timeline", "Sequence, overlap, labels and a parallel color tween.");
        auto* bars = card->Add<TimelineBars>();
        Widget* row = Row(card);
        row->Add<Button>("Play", ButtonVariant::Primary)->onClick = [bars] {
            if (bars->timeline.IsReversed()) bars->timeline.Reverse();
            bars->timeline.Play();
        };
        row->Add<Button>("Reverse")->onClick = [bars] { bars->timeline.Reverse(); };
        row->Add<Label>("Speed", Label::Role::Muted);
        auto* speed = row->Add<Slider>(0.25f, 3.0f, 1.0f);
        speed->layout.width = 140;
        speed->onChange = [bars](float s) { bars->timeline.SetSpeed(s); };
    }
}

} // namespace demo
