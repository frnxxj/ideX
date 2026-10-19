// SVG page: single-color icons (SvgIcon, tinted from the theme), a gradient illustration, fit modes
// and fill rules. All documents are embedded; each is parsed once and shared by its widgets.
#include "Showcase.h"

#include <array>
#include <string>

using namespace ideX;
using namespace ideX::ui;

namespace demo {

namespace {

// 24x24 outline icons in the usual icon-set style: stroke = currentColor, tinted by SvgIcon.
constexpr const char* kIconHead =
    R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" )"
    R"(stroke-width="2" stroke-linecap="round" stroke-linejoin="round">)";

struct IconDef {
    const char* name;
    const char* body;
};

constexpr std::array<IconDef, 10> kIcons = {{
    {"Home", R"(<path d="M3 11 L12 3 L21 11"/><path d="M5 10 V21 H19 V10"/><path d="M10 21 V14 H14 V21"/>)"},
    {"Search", R"(<circle cx="11" cy="11" r="7"/><path d="M21 21 L16 16"/>)"},
    {"Heart", R"(<path d="M12 20 C12 20 3 14.5 3 8.5 C3 5.5 5.3 3.5 8 3.5 C9.8 3.5 11.2 4.5 12 6 )"
              R"(C12.8 4.5 14.2 3.5 16 3.5 C18.7 3.5 21 5.5 21 8.5 C21 14.5 12 20 12 20 Z"/>)"},
    {"Star", R"(<polygon points="12,3 14.35,9.26 21.03,9.56 15.8,13.74 17.58,20.19 12,16.5 6.42,20.19 )"
             R"(8.2,13.74 2.97,9.56 9.65,9.26"/>)"},
    {"Bell", R"(<path d="M6 16 V11 C6 7.7 8.7 5 12 5 C15.3 5 18 7.7 18 11 V16 L20 18 H4 Z"/><path d="M10 21 H14"/>)"},
    {"Done", R"(<circle cx="12" cy="12" r="9"/><path d="M8 12.5 L11 15.5 L16 9.5"/>)"},
    {"Sliders", R"(<path d="M4 7 H14 M18 7 H20 M4 17 H6 M10 17 H20"/><circle cx="16" cy="7" r="2"/>)"
                R"(<circle cx="8" cy="17" r="2"/>)"},
    {"Cloud", R"(<path d="M7 18 H17 A4 4 0 0 0 17 10 A5.5 5.5 0 0 0 6.5 11 A3.5 3.5 0 0 0 7 18 Z"/>)"},
    {"Bolt", R"(<path d="M13 2 L4 14 H11 L10 22 L20 9 H13 Z" fill="currentColor"/>)"},
    {"Trash", R"(<path d="M4 7 H20 M9 7 V4 H15 V7 M6 7 L7 20 H17 L18 7"/><path d="M10 11 V16 M14 11 V16"/>)"},
}};

// Dusk landscape: linear / radial gradients (bounding-box and user-space units, a rotated
// gradientTransform), group opacity, dashed strokes, an even-odd ring and smooth Beziers.
constexpr const char* kIllustration = R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 320 200">
  <defs>
    <linearGradient id="sky" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#1e1b4b"/>
      <stop offset="0.55" stop-color="#7c3aed"/>
      <stop offset="1" stop-color="#f472b6"/>
    </linearGradient>
    <radialGradient id="glow" cx="0.5" cy="0.5" r="0.5">
      <stop offset="0" stop-color="#fff7ed"/>
      <stop offset="0.45" stop-color="#fdba74" stop-opacity="0.9"/>
      <stop offset="1" stop-color="#fb923c" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="far" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#8b5cf6"/>
      <stop offset="1" stop-color="#3b0764"/>
    </linearGradient>
    <linearGradient id="near" gradientUnits="userSpaceOnUse" x1="0" y1="140" x2="0" y2="200">
      <stop offset="0" stop-color="#2e1065"/>
      <stop offset="1" stop-color="#0b0420"/>
    </linearGradient>
    <linearGradient id="planet" x1="0" y1="0" x2="1" y2="0" gradientTransform="rotate(45 0.5 0.5)">
      <stop offset="0" stop-color="#fde68a"/>
      <stop offset="1" stop-color="#f59e0b"/>
    </linearGradient>
    <radialGradient id="lake" gradientUnits="userSpaceOnUse" cx="160" cy="186" r="60"
                    gradientTransform="translate(160 186) scale(2.4 0.35) translate(-160 -186)">
      <stop offset="0" stop-color="#f9a8d4" stop-opacity="0.75"/>
      <stop offset="1" stop-color="#f9a8d4" stop-opacity="0"/>
    </radialGradient>
  </defs>
  <rect width="320" height="200" fill="url(#sky)"/>
  <g fill="#ffffff" opacity="0.8">
    <circle cx="30" cy="22" r="1.2"/><circle cx="96" cy="40" r="0.9"/><circle cx="140" cy="16" r="1.4"/>
    <circle cx="182" cy="34" r="0.8"/><circle cx="292" cy="24" r="1.1"/><circle cx="260" cy="48" r="0.7"/>
    <circle cx="118" cy="62" r="0.8"/><circle cx="20" cy="70" r="0.9"/>
  </g>
  <circle cx="232" cy="96" r="62" fill="url(#glow)"/>
  <circle cx="232" cy="96" r="24" fill="#fff7ed"/>
  <ellipse cx="62" cy="58" rx="34" ry="10" fill="none" stroke="#fde68a" stroke-width="1.5"
           stroke-dasharray="5 4" stroke-linecap="round" transform="rotate(-18 62 58)"/>
  <circle cx="62" cy="58" r="15" fill="url(#planet)"/>
  <path fill-rule="evenodd" fill="#fde68a" opacity="0.55"
        d="M62 36 A22 22 0 1 1 61.99 36 Z M62 40 A18 18 0 1 0 62.01 40 Z" transform="rotate(-18 62 58)"/>
  <path d="M0 150 L48 100 L84 128 L132 72 L184 138 L220 112 L262 142 L320 104 L320 200 L0 200 Z"
        fill="url(#far)" opacity="0.9"/>
  <path d="M132 72 L146 88 L138 86 L132 94 L124 86 L118 88 Z" fill="#ede9fe" opacity="0.8"/>
  <path d="M0 168 C60 140 110 162 160 152 S260 132 320 162 L320 200 L0 200 Z" fill="url(#near)"/>
  <ellipse cx="160" cy="186" rx="150" ry="22" fill="url(#lake)"/>
  <g fill="#ffffff" opacity="0.22">
    <path d="M30 120 C30 112 42 110 46 116 C50 106 66 108 66 118 C74 118 74 128 66 128 L34 128 C26 128 26 120 30 120 Z"/>
    <path d="M250 64 C250 58 258 57 261 61 C264 54 275 56 275 63 C281 63 281 70 275 70 L253 70 C247 70 247 64 250 64 Z"/>
  </g>
</svg>)svg";

// Pentagram as one self-crossing path: the center has winding number 2.
std::string StarDoc(const char* rule) {
    return std::string(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">)"
                       R"(<path d="M50 4 L77 88 L6 36 L94 36 L23 88 Z" fill-rule=")") +
           rule + R"(" fill="currentColor" stroke="currentColor" stroke-width="2" stroke-linejoin="round"/></svg>)";
}

Widget* HRow(Widget* parent, float gap) {
    auto* row = parent->Add<Widget>();
    row->layout.Row().Gap(gap);
    row->layout.align = Align::Center;
    return row;
}

Widget* VColumn(Widget* parent, float gap) {
    auto* col = parent->Add<Widget>();
    col->layout.gap = gap;
    col->layout.align = Align::Center;
    return col;
}

// Icon that lights up in the accent color under the mouse (follows theme switches).
class HoverIcon final : public SvgIcon {
public:
    using SvgIcon::SvgIcon;
    void OnUpdate(float dt) override {
        hoverColor = GetTheme().accent;
        SvgIcon::OnUpdate(dt);
    }
};

// Accent-tinted icon (follows theme / accent switches).
class AccentIcon final : public SvgIcon {
public:
    using SvgIcon::SvgIcon;
    void OnUpdate(float dt) override {
        color = GetTheme().accent;
        SvgIcon::OnUpdate(dt);
    }
};

} // namespace

void BuildSvgPage(Widget* page) {
    auto* scroll = page->Add<ScrollView>();
    scroll->layout.height = Length::Fill();
    Widget* content = scroll->Content();
    content->layout.padding = EdgeInsets(0.0f, 0.0f, 12.0f, 8.0f);
    content->layout.gap = 14.0f;
    content->layout.Row().Gap(14.0f);
    content->layout.align = Align::Start;

    Widget* left = content->Add<Widget>();
    left->layout.gap = 14.0f;
    Widget* right = content->Add<Widget>();
    right->layout.gap = 14.0f;

    // Each document is parsed once; widgets share it (and its cached meshes).
    std::vector<SvgImagePtr> icons;
    for (const IconDef& d : kIcons) icons.push_back(SvgImage::FromMemory(std::string(kIconHead) + d.body + "</svg>"));

    {
        Widget* card = Card(left, "Icons", "Embedded SVG icons tinted from the theme. Hover one: the color animates.");
        Widget* grid = HRow(card, 18.0f);
        for (size_t i = 0; i < icons.size(); ++i) {
            Widget* cell = VColumn(grid, 6.0f);
            auto* icon = cell->Add<HoverIcon>(icons[i], 24.0f);
            icon->hitTestVisible = true;
            icon->tooltip = kIcons[i].name;
            cell->Add<Label>(kIcons[i].name, Label::Role::Small);
        }
        card->Add<Label>("Any size from the same cached document", Label::Role::Muted);
        Widget* sizes = HRow(card, 16.0f);
        for (float s : {12.0f, 16.0f, 24.0f, 32.0f, 48.0f, 64.0f}) sizes->Add<AccentIcon>(icons[2], s);
        card->Add<Label>("Disabled and muted", Label::Role::Muted);
        Widget* states = HRow(card, 16.0f);
        for (size_t i : {0u, 4u, 5u, 8u}) {
            auto* icon = states->Add<SvgIcon>(icons[i], 28.0f);
            icon->enabled = false;
        }
        for (size_t i : {1u, 6u, 7u, 9u}) {
            auto* icon = states->Add<SvgIcon>(icons[i], 28.0f);
            icon->color = Color::Hex(0x94A3B8u);
        }
    }
    {
        Widget* card = Card(left, "Fill rules", "One self-crossing path: non-zero fills the center, even-odd leaves it empty.");
        Widget* row = HRow(card, 28.0f);
        for (const char* rule : {"nonzero", "evenodd"}) {
            Widget* cell = VColumn(row, 6.0f);
            cell->Add<AccentIcon>(SvgImage::FromMemory(StarDoc(rule)), 96.0f);
            cell->Add<Label>(std::string("fill-rule=\"") + rule + "\"", Label::Role::Small);
        }
    }

    SvgImagePtr art = SvgImage::FromMemory(kIllustration);
    {
        Widget* card = Card(right, "Gradient illustration",
                            "Linear and radial gradients with transforms, opacity groups, dashes, an even-odd ring.");
        auto* picture = card->Add<SvgIcon>(art, 250.0f);
        picture->tint = false;
    }
    {
        Widget* card = Card(right, "Fit modes", "DrawList::Svg into a fixed box: contain, cover (clipped), stretch.");
        Widget* row = HRow(card, 12.0f);
        const std::pair<SvgFit, const char*> fits[] = {
            {SvgFit::Contain, "contain"}, {SvgFit::Cover, "cover"}, {SvgFit::Stretch, "stretch"}};
        for (const auto& [fit, name] : fits) {
            Widget* cell = VColumn(row, 6.0f);
            auto* box = cell->Add<Panel>(Panel::Variant::Surface);
            box->layout.width = 128.0f;
            box->layout.height = 128.0f;
            box->layout.padding = EdgeInsets(0.0f);
            auto* picture = box->Add<SvgIcon>(art);
            picture->tint = false;
            picture->fit = fit;
            picture->layout.width = Length::Fill();
            picture->layout.height = Length::Fill();
            cell->Add<Label>(name, Label::Role::Small);
        }
    }
}

} // namespace demo
