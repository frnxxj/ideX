#include "Frame.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string_view>
#include <unordered_map>

#ifdef IDEX_PLATFORM_WIN32
#include "ideX/platform/win32/Win32Fonts.h"
#include <windows.h>
#include <shellapi.h>
#endif
#if IDEX_HAS_APPLICATION
#include "../../examples/demo/Showcase.h"
#include "ideX/backends/dx11/DX11Backend.h"
#include <d3d11.h>
#include "ideX/render/Renderer.h"
#include <wrl/client.h>
#endif

using namespace ideX;
using namespace ideX::ui;

namespace {
using Reset = std::function<void()>;

Reset InitialState(Widget* target) {
    if (auto* w = WidgetCast<Toggle>(target)) return [w, v = w->IsOn()] { w->SetOn(v); };
    if (auto* w = WidgetCast<Checkbox>(target)) return [w, v = w->IsChecked()] { w->SetChecked(v); };
    if (auto* w = WidgetCast<Slider>(target)) return [w, v = w->Value()] { w->SetValue(v); };
    if (auto* w = WidgetCast<TextBox>(target)) return [w, v = w->Text()] { w->SetText(v); };
    if (auto* w = WidgetCast<ComboBox>(target)) return [w, v = w->Selected()] { w->SetSelected(v); };
    return {};
}

// A preview owns one intact tree. The application's own Build call installs no demo handlers.
Widget* BuildFrame(ui::Context& ctx) {
    auto theme = Theme::Dark();
#ifdef IDEX_PLATFORM_WIN32
    theme.fontBold = Font::LoadFromFile(win32::SystemFontPath("segoeuib.ttf"));
#endif
    figma_ui::Configure(theme);
    ctx.SetTheme(theme);
    auto* frame = figma_ui::Build(ctx.Root());
    if (!figma_ui::navigation.empty()) {
        auto selected = std::make_shared<Button*>(nullptr);
        for (const char* id : figma_ui::navigation) {
            auto* link = frame->FindById<Button>(id);
            if (!link) return nullptr;
            link->onClick = [link, selected] { *selected = link; };
            link->onPaint = [link, selected](DrawList& dl, const Rect& r) {
                if (*selected == link)
                    dl.FillRect({r.x, r.Bottom() - 2, r.w, 2}, link->GetTheme().accent);
            };
        }
    }
    for (const auto& binding : figma_ui::bindings) {
        auto* target = frame->FindById(binding.target);
        if (auto* slider = frame->FindById<Slider>(binding.id)) {
            auto* label = WidgetCast<Label>(target);
            if (!label) return nullptr;
            slider->onChange = [label, suffix = binding.suffix](float v) {
                label->text = std::to_string(int(std::round(v))) + suffix;
            };
            slider->onChange(slider->Value());
        } else {
            auto* button = frame->FindById<Button>(binding.id);
            auto reset = InitialState(target);
            if (!button || !reset) return nullptr;
            button->onClick = [previous = button->onClick, reset] {
                if (previous) previous();
                reset();
            };
        }
    }
    return frame;
}

bool HasValue(Widget* widget, std::string_view value) {
    if (auto* w = WidgetCast<Label>(widget)) return w->text == value;
    if (auto* w = WidgetCast<TextBox>(widget)) return w->Text() == value;
    if (auto* w = WidgetCast<Toggle>(widget)) return value == (w->IsOn() ? "true" : "false");
    if (auto* w = WidgetCast<Checkbox>(widget)) return value == (w->IsChecked() ? "true" : "false");
    if (auto* w = WidgetCast<ComboBox>(widget)) return std::to_string(w->Selected()) == value;
    if (auto* w = WidgetCast<Slider>(widget)) {
        float v = 0;
        auto result = std::from_chars(value.data(), value.data() + value.size(), v);
        return result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::abs(w->Value() - v) < 0.0001f;
    }
    return false;
}

bool RunActions(ui::Context& ctx, Widget* frame) {
    using figma_ui::Op;
    std::unordered_map<Widget*, std::shared_ptr<unsigned>> clicks;
    for (const auto& step : figma_ui::steps) {
        if (step.op != Op::ExpectClicks) continue;
        auto* button = frame->FindById<Button>(step.id);
        if (!button) return false;
        if (clicks.emplace(button, std::make_shared<unsigned>(0)).second) {
            button->onClick = [previous = button->onClick, count = clicks.at(button)] {
                ++*count;
                if (previous) previous();
            };
        }
    }
    for (const auto& step : figma_ui::steps) {
        auto* w = frame->FindById(step.id);
        if (!w) return false;
        const Vec2 p = w->Bounds().Center();
        switch (step.op) {
        case Op::ExpectClicks:
            if (std::to_string(*clicks.at(w)) != step.value) {
                std::fprintf(stderr, "%s expected %s activations, got %u\n", step.id, step.value, *clicks.at(w));
                return false;
            }
            break;
        case Op::Expect:
            if (!HasValue(w, step.value)) {
                std::fprintf(stderr, "%s expected value '%s'\n", step.id, step.value);
                return false;
            }
            break;
        case Op::Focus:
        case Op::Enter:
        case Op::Space: {
            ctx.SetFocus(w, true);
            if (ctx.Focused() != w) return false;
            if (step.op == Op::Focus) break;
            Key key = step.op == Op::Space ? Key::Space : Key::Enter;
            ctx.OnKey(key, true, false, {});
            ctx.OnKey(key, false, false, {});
            break;
        }
        default:
            ctx.OnMouseMove(p);
            if (ctx.HitTest(p) != w && !w->IsAncestorOf(ctx.HitTest(p))) {
                std::fprintf(stderr, "%s is blocked at its center\n", step.id);
                return false;
            }
            if (step.op == Op::Click || step.op == Op::Press) ctx.OnMouseButton(MouseButton::Left, true, p, {});
            if (step.op == Op::Click || step.op == Op::Release) ctx.OnMouseButton(MouseButton::Left, false, p, {});
        }
        ctx.Update(1.0f / 60);
    }
    return true;
}

bool CheckText(Label* label) {
    if (label->opacity <= 0 || label->text.empty()) return true;
    const auto& font = label->ResolvedFont();
    if (!font) {
        std::fprintf(stderr, "%s: cannot measure without a font\n", label->id.c_str());
        return false;
    }
    const Rect box = label->ContentRect();
    TextLayout lines;
    lines.Set(font, label->ResolvedFontSize(), label->text, label->wrap ? box.w : 0, label->ResolvedSpacing());
    const auto extent = lines.Extent();
    bool missingGlyph = false;
    for (const auto& glyph : lines.Glyphs())
        if (glyph.font && !glyph.index) missingGlyph = true;
    const bool overflow = extent.x > box.w + 0.5f || extent.y > box.h + 0.5f;
    if (!missingGlyph && (!overflow || (label->ellipsis && box.h >= lines.LineHeight() - 0.5f &&
        box.w >= font->MeasureWidth("…", label->ResolvedFontSize(), label->ResolvedSpacing())))) return true;
    std::fprintf(stderr, "%s: %zu lines, text %gx%g in %gx%g%s\n", label->id.c_str(), lines.Lines().size(),
                 extent.x, extent.y, box.w, box.h, missingGlyph ? " missing glyph" : "");
    return false;
}

int Check(float width, float scale, bool stress, bool strict) {
    ui::Context ctx;
    ctx.SetViewport({width, figma_ui::size.y}, scale);
    auto* frame = BuildFrame(ctx);
    if (!frame) return 1;
    if (stress) {
        frame->layout.width = Length::Fill();
        for (const auto& item : figma_ui::expected)
            if (auto* label = frame->FindById<Label>(item.id))
                label->text += " — longer localized label";
    }
    ctx.Update(0);
    const auto& list = ctx.Render();
    int errors = 0, textErrors = 0;
    const bool complete = !figma_ui::missingCount && figma_ui::sourceCount ==
        std::size(figma_ui::expected) + figma_ui::replacedCount;
    std::printf("Source: %zu, retained: %zu, replaced descendants: %zu, missing: %zu, diagnostics: %zu\n",
                figma_ui::sourceCount, std::size(figma_ui::expected), figma_ui::replacedCount,
                figma_ui::missingCount, figma_ui::issueCount);
    if (list.Prims().empty()) {
        std::fputs("No visible primitives\n", stderr);
        ++errors;
    }
    if (!figma_ui::FontsAvailable()) {
        std::fputs("Cannot load one or more mapped fonts\n", stderr);
        ++textErrors;
    }
    if (!figma_ui::SkinsAvailable()) {
        std::fputs("Cannot decode one or more layer skins\n", stderr);
        ++errors;
    }
    for (const auto& item : figma_ui::expected) {
        auto* w = frame->FindById(item.id);
        if (!w) {
            std::fprintf(stderr, "Missing widget %s\n", item.id);
            ++errors;
            continue;
        }
        const Rect want = item.rect, got = w->Bounds();
        auto closeEnough = [](float a, float b) { return std::abs(a - b) <= 0.5f; };
        if (auto* l = WidgetCast<Label>(w); l && !CheckText(l)) ++textErrors;
        if (auto* s = WidgetCast<SvgIcon>(w); s && (!s->image || !s->image->IsValid())) {
            std::fprintf(stderr, "%s SVG failed to load\n", item.id);
            ++errors;
        }
        if (auto* i = WidgetCast<Image>(w); i && !i->texture) {
            std::fprintf(stderr, "%s image failed to load\n", item.id);
            ++errors;
        }
        if (w->focusable && w->IsEnabled() && w->opacity > 0) {
            auto* hit = ctx.HitTest(got.Center());
            if (!hit || (hit != w && !w->IsAncestorOf(hit))) {
                std::fprintf(stderr, "%s center blocked by %s\n", item.id, hit ? hit->id.c_str() : "<none>");
                ++errors;
            }
        }
        if (stress) {
            if (w->Parent()->Bounds().Expanded(0.5f).Contains(got) && (got.w > 0 || want.w == 0)) continue;
            std::fprintf(stderr, "%s outside parent or collapsed at width %g, scale %g\n", item.id, width, scale);
        } else {
            if (closeEnough(got.x, want.x) && closeEnough(got.y, want.y) && closeEnough(got.w, want.w) && closeEnough(got.h, want.h)) continue;
            std::fprintf(stderr, "%s (%s) expected [%g,%g %gx%g], got [%g,%g %gx%g]\n",
                         item.id, w->TypeName(), want.x, want.y, want.w, want.h, got.x, got.y, got.w, got.h);
        }
        ++errors;
    }
    const bool run = !stress || !figma_ui::navigation.empty();
    const bool actions = !run || RunActions(ctx, frame);
    std::printf("Width %g @%gx, layout/asset errors %d, text errors %d, actions %s, PNG not checked\n",
        width, scale, errors, textErrors, !run || figma_ui::steps.empty() ? "not tested" : actions ? "passed" : "failed");
    return !complete || errors || textErrors || !actions || (strict && figma_ui::issueCount) ? 1 : 0;
}

#if IDEX_HAS_APPLICATION
int Snapshot(const std::string& path, bool afterActions) {
    using Microsoft::WRL::ComPtr;
    ui::Context ctx;
    ctx.SetViewport(figma_ui::size, 1);
    auto* frame = BuildFrame(ctx);
    if (!frame) return 1;
    ctx.Update(0);
    if (afterActions) {
        if (!RunActions(ctx, frame)) return 1;
        // Model one second of idle time so the last transition and its readout agree.
        for (int i = 0; i < 60; ++i) ctx.Update(1.0f / 60);
    }
    ctx.Update(0);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> dc;
    dx11::DeviceOptions options;
    options.forceWarp = true;
    if (!dx11::CreateDevice(options, device.GetAddressOf(), dc.GetAddressOf())) return 3;
    dx11::Backend backend(device.Get(), dc.Get());
    if (!backend.IsValid()) return 3;
    Renderer renderer(backend);
    return demo::SaveFrame(ctx, backend, renderer, path.c_str(), figma_ui::transparent) ? 0 : 3;
}

bool ParseLimit(const std::string& arg, unsigned& result) {
    auto r = std::from_chars(arg.data(), arg.data() + arg.size(), result);
    return r.ec == std::errc{} && r.ptr == arg.data() + arg.size();
}

int Compare(const std::vector<std::string>& args) {
    unsigned tolerance = 0, allowance = 0;
    if (args.size() == 5 && (!ParseLimit(args[3], tolerance) || tolerance > 255 ||
                             !ParseLimit(args[4], allowance))) return 2;
    const auto a = ImageData::FromFile(args[1]), b = ImageData::FromFile(args[2]);
    if (a.Empty() || b.Empty() || a.width != b.width || a.height != b.height ||
        a.width != int(std::round(figma_ui::size.x)) || a.height != int(std::round(figma_ui::size.y))) {
        std::fprintf(stderr, "Expected 1x PNGs for %gx%g, got %dx%d and %dx%d\n",
                     figma_ui::size.x, figma_ui::size.y, a.width, a.height, b.width, b.height);
        return 2;
    }
    unsigned differences = 0, peak = 0;
    for (size_t i = 0; i < a.pixels.size(); i += 4) {
        unsigned delta = 0;
        for (size_t j = i; j < i + 4; ++j)
            delta = std::max(delta, unsigned(std::abs(int(a.pixels[j]) - int(b.pixels[j]))));
        peak = std::max(delta, peak);
        if (delta > tolerance && ++differences == 1)
            std::printf("First mismatch (%zu,%zu)\n", i / 4 % a.width, i / 4 / a.width);
    }
    std::printf("PNG: %u / %zu pixels exceed %u, peak delta %u, allowed %u\n",
                differences, a.pixels.size() / 4, tolerance, peak, allowance);
    return differences > allowance ? 1 : 0;
}
#endif
} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args;
#ifdef IDEX_PLATFORM_WIN32
    // CRT narrow argv uses the active code page. Keep all filenames UTF-8 internally.
    auto wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!wide) return 2;
    for (int i = 1; i < argc; ++i) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        if (!n) { LocalFree(wide); return 2; }
        std::string value(size_t(n), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, value.data(), n, nullptr, nullptr);
        value.pop_back();
        args.push_back(std::move(value));
    }
    LocalFree(wide);
    (void)argv;
    win32::LoadSystemFonts();
#else
    args.assign(argv + 1, argv + argc);
#endif
    if (args.size() == 1 && (args[0] == "--check" || args[0] == "--strict"))
        return Check(figma_ui::size.x, 1, false, args[0] == "--strict");
    if (args.size() == 1 && args[0] == "--responsive") {
        int failed = 0;
        for (float ratio : {0.8f, 1.25f})
            for (float scale : {1.0f, 1.5f, 2.0f})
                failed |= Check(figma_ui::size.x * ratio, scale, true, false);
        return failed;
    }
#if IDEX_HAS_APPLICATION
    if (args.empty()) {
        AppDesc desc;
        desc.title = "ideX Figma preview";
        desc.width = int(std::ceil(figma_ui::size.x));
        desc.height = int(std::ceil(figma_ui::size.y));
        desc.minWidth = desc.minHeight = 1;
        desc.resizable = false;
        desc.clearColor = Theme::Dark().background;
        Application app(desc);
        if (!app.IsValid() || !BuildFrame(app.Context())) return 1;
        return app.Run();
    }
    if (args.size() == 2 && (args[0] == "--screenshot" || args[0] == "--after-actions"))
        return Snapshot(args[1], args[0] == "--after-actions");
    if ((args.size() == 3 || args.size() == 5) && args[0] == "--compare") return Compare(args);
#endif
    std::fputs("Use --check, --strict, --responsive or (Win32/DX11) --screenshot out.png, "
               "--after-actions out.png, --compare reference.png out.png [delta pixels]\n", stderr);
    return 2;
}
