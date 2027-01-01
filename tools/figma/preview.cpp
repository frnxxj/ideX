#include "Frame.h"

#include <cmath>
#include <cstdio>
#include <iterator>
#include <string_view>

#if IDEX_HAS_APPLICATION
#include "../../examples/demo/Showcase.h"
#endif
#ifdef IDEX_PLATFORM_WIN32
#include "ideX/platform/win32/Win32Fonts.h"
#endif

using namespace ideX;
using namespace ideX::ui;

namespace {
#ifdef IDEX_AUDIO_EXAMPLE
// App code stays separate so regenerating the frame never overwrites behavior.
struct Audio {
    Slider* volume;
    Label* value;
    Toggle* spatial;
    Toggle* noise;
    Button* reset;

    explicit Audio(Widget* root)
        : volume(root->FindById<Slider>("3:3")), value(root->FindById<Label>("3:2")),
          spatial(root->FindById<Toggle>("4:2")), noise(root->FindById<Toggle>("5:2")),
          reset(root->FindById<Button>("6:0")) {}

    bool Bind() const {
        if (!volume || !value || !spatial || !noise || !reset) return false;
        volume->onChange = [label = value](float v) { label->text = std::to_string(int(std::round(v))) + "%"; };
        reset->onClick = [controls = *this] {
            controls.volume->SetValue(65);
            controls.spatial->SetOn(true);
            controls.noise->SetOn(false);
        };
        return true;
    }

    bool Check(ui::Context& ctx) const {
        auto click = [&ctx](Widget* widget) {
            const auto p = widget->Bounds().Center();
            ctx.OnMouseMove(p);
            ctx.OnMouseButton(MouseButton::Left, true, p, {});
            ctx.OnMouseButton(MouseButton::Left, false, p, {});
        };
        click(volume);
        click(spatial);
        click(noise);
        if (value->text != "50%" || spatial->IsOn() || !noise->IsOn()) return false;
        ctx.SetFocus(reset, true);
        ctx.OnKey(Key::Enter, true, false, {});
        ctx.OnKey(Key::Enter, false, false, {});
        return value->text == "65%" && volume->Value() == 65 && spatial->IsOn() && !noise->IsOn();
    }
};
#endif

Widget* BuildFrame(ui::Context& ctx) {
    auto theme = Theme::Dark();
#ifdef IDEX_PLATFORM_WIN32
    theme.fontBold = Font::LoadFromFile(win32::SystemFontPath("segoeuib.ttf"));
#endif
#ifdef IDEX_AUDIO_EXAMPLE
    theme.SetAccent(Color::Hex(0x75DECA));
    theme.track = Color::Hex(0x414754);
    theme.radius = 10;
#endif
    ctx.SetTheme(theme);
    auto* frame = figma_ui::Build(ctx.Root());
#ifdef IDEX_AUDIO_EXAMPLE
    if (!Audio(frame).Bind()) {
        std::fputs("Audio control IDs or types changed\n", stderr);
        return nullptr;
    }
#endif
    return frame;
}

int Check() {
#ifdef IDEX_PLATFORM_WIN32
    win32::LoadSystemFonts();
#endif
    ui::Context ctx;
    ctx.SetViewport(figma_ui::size, 1);
    auto* frame = BuildFrame(ctx);
    if (!frame) return 1;
    ctx.Update(0);
    ctx.Render();
    int errors = 0;
    for (const auto& item : figma_ui::expected) {
        const auto* w = frame->FindById(item.id);
        const Rect want = item.rect;
        const Rect got = w ? w->Bounds() : Rect{};
        auto near = [](float a, float b) { return std::abs(a - b) <= 0.5f; };
        if (w && near(got.x, want.x) && near(got.y, want.y) && near(got.w, want.w) && near(got.h, want.h))
            continue;
        std::fprintf(stderr, "%s (%s) expected [%g,%g %gx%g], got [%g,%g %gx%g]\n",
                     item.id, w ? w->TypeName() : "missing", want.x, want.y, want.w, want.h,
                     got.x, got.y, got.w, got.h);
        ++errors;
    }
#ifdef IDEX_AUDIO_EXAMPLE
    if (!Audio(frame).Check(ctx)) {
        std::fputs("Audio interactions failed\n", stderr);
        return 1;
    }
#endif
    std::printf("%zu boxes checked, %d mismatches (0.5 DIP tolerance)\n", std::size(figma_ui::expected), errors);
    return errors ? 1 : 0;
}

#if IDEX_HAS_APPLICATION
int Preview(const char* screenshot) {
    AppDesc desc;
    desc.title = "ideX Figma preview";
    desc.width = int(std::ceil(figma_ui::size.x));
    desc.height = int(std::ceil(figma_ui::size.y));
    desc.minWidth = desc.minHeight = 1;
    desc.resizable = false;
    desc.clearColor = Theme::Dark().background;
    Application app(desc);
    if (!app.IsValid() || !BuildFrame(app.Context())) return 1;
    if (screenshot) {
        app.onUpdate = [&, frames = 0](float) mutable {
            if (++frames == 3) app.Quit(demo::SaveScreenshot(app, screenshot) ? 0 : 3);
            else app.RequestRedraw();
        };
    }
    return app.Run();
}
#endif
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--check") return Check();
#if IDEX_HAS_APPLICATION
    if (argc == 1) return Preview(nullptr);
    if (argc == 3 && std::string_view(argv[1]) == "--screenshot") return Preview(argv[2]);
    std::fputs("Usage: ideX_figma [--check | --screenshot out.png]\n", stderr);
#else
    std::fputs("Use --check. Window and screenshot require Win32 and DX11.\n", stderr);
#endif
    return 2;
}
