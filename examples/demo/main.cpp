// ideX showcase: widgets, raw DrawList drawing, effects and the animation engine.
#include "Showcase.h"

#include "ideX/platform/win32/Win32Fonts.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string_view>

using namespace ideX;
using namespace ideX::ui;

// `--tab <index>` opens the showcase on that page. `--screenshot <file.png>` renders ~1.5 s of frames
// (`--shot-frames <n>` to change), saves the last one as a PNG and quits. `--novsync` uncaps the frame rate.
int main(int argc, char** argv) {
    AppDesc desc;
    for (int i = 1; i < argc; ++i)
        if (std::string_view(argv[i]) == "--novsync") desc.vsync = false;  // uncapped fps (frame cost checks)
    desc.title = "ideX showcase";
    desc.width = 1280;
    desc.height = 820;
    desc.minWidth = 720;
    desc.minHeight = 480;
    desc.clearColor = Theme::Dark().background;
    Application app(desc);
    if (!app.IsValid()) return 1;

    Context& ctx = app.Context();
    win32::AddCjkFallbacks(Font::Default(), true, false, false);  // IME composition (Japanese) in the text boxes
    Widget* root = app.Root();
    root->layout.padding = EdgeInsets(20.0f, 16.0f, 20.0f, 20.0f);
    root->layout.gap = 14.0f;

    // --- Header: title, live frame stats, theme and accent switches --------------------
    auto* header = root->Add<Widget>();
    header->layout.Row().Gap(12.0f);
    header->layout.align = Align::Center;
    header->Add<Label>("ideX", Label::Role::Title);
    header->Add<Label>("retained UI · analytic springs · SDF rendering", Label::Role::Muted);
    header->Add<Widget>()->layout.width = Length::Fill();  // spacer

    auto* stats = header->Add<Label>("", Label::Role::Small);
    stats->font = ctx.GetTheme().MonoFont();
    stats->tooltip = "Rendered frames per second and the last frame time.\nAn idle window renders nothing.";

    const std::vector<std::string> accents = {"Blue", "Violet", "Emerald", "Rose", "Amber"};
    const Color accentColors[] = {Color::Hex(0x5B8CFFu), Colors::Violet, Colors::Emerald, Colors::Rose, Colors::Amber};
    auto* accent = header->Add<ComboBox>(accents, 0);
    accent->tooltip = "Accent color";
    auto* dark = header->Add<Toggle>("Dark", true);
    dark->tooltip = "Switch between the dark and light theme (colors cross-fade)";

    auto applyTheme = [&ctx, dark, accent, accentColors] {
        Color a = accentColors[std::max(0, accent->Selected())];
        Theme t = dark->IsOn() ? Theme::Dark(a) : Theme::Light(a);
        ctx.SetTheme(t);
    };
    dark->onChange = [applyTheme](bool) { applyTheme(); };
    accent->onChange = [applyTheme](int) { applyTheme(); };

    // --- Pages ---------------------------------------------------------------------------
    auto* tabs = root->Add<Tabs>();
    tabs->layout.height = Length::Fill();
    demo::BuildWidgetsPage(tabs->AddTab("Widgets"), ctx);
    demo::BuildControlsPage(tabs->AddTab("Controls"), ctx);
    demo::BuildDrawListPage(tabs->AddTab("DrawList"));
    demo::BuildEffectsPage(tabs->AddTab("Effects"));
    demo::BuildAnimationsPage(tabs->AddTab("Animations"));
    demo::BuildSvgPage(tabs->AddTab("SVG"));
    demo::BuildDragDropPage(tabs->AddTab("Drag & drop"));
    const char* screenshot = nullptr;
    int shotFrames = 90;
    for (int i = 1; i + 1 < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--tab") tabs->Select(std::atoi(argv[i + 1]), false);
        else if (arg == "--screenshot") screenshot = argv[i + 1];
        else if (arg == "--shot-frames") shotFrames = std::max(1, std::atoi(argv[i + 1]));
    }

    // Background: the window clear color follows the theme through a full-screen fill.
    Animated<Color> background(ctx.GetTheme().background);
    int frame = 0;
    app.onUpdate = [&](float) {
        if (screenshot) {
            // The lists still hold the previous frame here: save it once the UI has settled.
            if (++frame > shotFrames) {
                int code = demo::SaveScreenshot(app, screenshot) ? 0 : 3;
                screenshot = nullptr;
                app.Quit(code);
            }
            app.RequestRedraw();
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%5.0f fps  %5.2f ms", app.Fps(), app.DeltaTime() * 1000.0f);
        stats->text = buf;
        background.Set(ctx.GetTheme().background, Transition(ctx.GetTheme().duration, Easing::OutCubic()));
    };
    app.onDraw = [&](DrawList& bg, DrawList&) {
        Vec2 size = ctx.ViewportSize();
        bg.FillRect({0.0f, 0.0f, size.x, size.y}, background.Value());
        // A soft accent glow in the corner gives the glass surfaces something to blur.
        Color a = ctx.GetTheme().accent;
        bg.FillRect({0.0f, 0.0f, size.x, size.y},
                    Paint::Radial({size.x * 0.85f, -60.0f}, size.x * 0.55f, a.WithAlpha(0.16f), a.WithAlpha(0.0f)));
    };
    return app.Run();
}
