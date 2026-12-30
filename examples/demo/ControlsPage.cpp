// Controls page: menus, radio buttons, numeric input, color picker, tree, table, virtual list,
// splitter and a modal dialog.
#include "Showcase.h"

#include <cstdio>
#include <functional>
#include <memory>
#include <string>

using namespace ideX;
using namespace ideX::ui;

namespace demo {
namespace {

Widget* ControlsRow(Widget* parent, float gap = 10.0f) {
    auto* row = parent->Add<Widget>();
    row->layout.Row().Gap(gap);
    row->layout.align = Align::Center;
    return row;
}

const char* kFileNames[] = {"main.cpp", "Context.cpp", "Widget.cpp", "Menu.cpp", "Table.cpp", "README.md",
                            "logo.svg", "theme.json", "build.log", "notes.txt"};

} // namespace

void BuildControlsPage(Widget* page, Context& ctx) {
    // --- Menu bar ---------------------------------------------------------------------
    auto status = std::make_shared<Label*>(nullptr);  // status line, created further down
    auto say = [status](std::string s) {
        if (*status) (*status)->text = std::move(s);
    };
    auto* bar = page->Add<MenuBar>();
    bar->style.Radius(ctx.GetTheme().radius).Fill(ctx.GetTheme().surface).Stroke(ctx.GetTheme().border, 1.0f);
    Menu& file = bar->AddMenu("File");
    file.Add("New", [say] { say("File > New"); }, "Ctrl+N");
    file.Add("Open...", [say] { say("File > Open..."); }, "Ctrl+O");
    Menu& recent = file.AddSubmenu("Open recent");
    for (const char* name : {"project.idx", "scene.json", "notes.md"}) recent.Add(name, [say, name] { say(std::string("Open recent > ") + name); });
    file.AddSeparator();
    file.Add("Save", [say] { say("File > Save"); }, "Ctrl+S");
    file.Add("Save as...", [say] { say("File > Save as..."); }, "Ctrl+Shift+S").enabled = false;
    file.AddSeparator();
    file.Add("Exit", [say] { say("File > Exit (not really)"); }, "Alt+F4");
    Menu& edit = bar->AddMenu("Edit");
    edit.Add("Undo", [say] { say("Edit > Undo"); }, "Ctrl+Z");
    edit.Add("Redo", [say] { say("Edit > Redo"); }, "Ctrl+Y");
    edit.AddSeparator();
    edit.Add("Cut", [say] { say("Edit > Cut"); }, "Ctrl+X");
    edit.Add("Copy", [say] { say("Edit > Copy"); }, "Ctrl+C");
    edit.Add("Paste", [say] { say("Edit > Paste"); }, "Ctrl+V");
    Menu& view = bar->AddMenu("View");
    view.AddCheck("Status bar", true, [say](bool on) { say(on ? "Status bar on" : "Status bar off"); });
    view.AddCheck("Word wrap", false, [say](bool on) { say(on ? "Word wrap on" : "Word wrap off"); });
    Menu& zoom = view.AddSubmenu("Zoom");
    zoom.Add("Zoom in", [say] { say("Zoom in"); }, "Ctrl+=");
    zoom.Add("Zoom out", [say] { say("Zoom out"); }, "Ctrl+-");
    bar->AddMenu("Help").Add("About ideX", [say] { say("ideX: retained UI with springs"); });

    auto* scroll = page->Add<ScrollView>();
    scroll->layout.height = Length::Fill();
    Widget* content = scroll->Content();
    content->layout.padding = EdgeInsets(0.0f, 4.0f, 12.0f, 8.0f);
    content->layout.Row().Gap(14.0f);
    content->layout.align = Align::Start;
    auto* left = content->Add<Widget>();
    left->layout.gap = 14.0f;
    left->layout.width = Length::Fill();
    auto* right = content->Add<Widget>();
    right->layout.gap = 14.0f;
    right->layout.width = Length::Fill(1.4f);

    // --- Typography: TextSpacing ---------------------------------------------------------------
    {
        Widget* card = Card(left, "Typography", "Line height, letter spacing and paragraph spacing (TextSpacing), as in Figma.");
        auto* sample = card->Add<Label>(
            "Retained widgets, analytic springs and SDF shapes. Long text wraps at word boundaries and every "
            "line box follows the line height.\nA new paragraph starts after the paragraph spacing.");
        sample->wrap = true;
        sample->layout.width = Length::Fill();
        auto spacing = std::make_shared<TextSpacing>();
        spacing->lineHeight = LineHeight::Percent(140.0f);
        spacing->paragraphSpacing = 8.0f;
        sample->spacing = *spacing;

        auto addSlider = [&](const char* name, float mn, float mx, float v, float step,
                             std::function<void(float)> apply, const char* format) {
            Widget* row = ControlsRow(card);
            auto* caption = row->Add<Label>(name, Label::Role::Small);
            caption->layout.width = Length::Px(118.0f);
            auto* slider = row->Add<Slider>(mn, mx, v);
            slider->step = step;
            slider->layout.width = Length::Fill();
            auto* value = row->Add<Label>("", Label::Role::Small);
            value->layout.width = Length::Px(52.0f);
            value->align = TextAlign::Right;
            auto show = [value, format](float x) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), format, double(x));
                value->text = buf;
            };
            show(v);
            slider->onChange = [sample, spacing, apply, show](float x) {
                apply(x);
                sample->spacing = *spacing;
                show(x);
            };
        };
        addSlider("Line height", 80.0f, 240.0f, 140.0f, 5.0f,
                  [spacing](float x) { spacing->lineHeight = LineHeight::Percent(x); }, "%.0f %%");
        addSlider("Letter spacing", -1.0f, 6.0f, 0.0f, 0.25f,
                  [spacing](float x) { spacing->letterSpacing = LetterSpacing::Px(x); }, "%.2f px");
        addSlider("Paragraph spacing", 0.0f, 32.0f, 8.0f, 1.0f,
                  [spacing](float x) { spacing->paragraphSpacing = x; }, "%.0f px");
    }

    // --- Choices and numbers ------------------------------------------------------------
    {
        Widget* card = Card(left, "Choices & numbers", "Radio group (arrow keys move the choice), drag / spin / type numbers.");
        Widget* row = ControlsRow(card, 28.0f);
        row->layout.align = Align::Start;
        auto* group = row->Add<RadioGroup>();
        group->AddOption("Small");
        group->AddOption("Medium");
        group->AddOption("Large");
        group->SetSelected(1, false);
        group->onChange = [say](int i) { say("Size: " + std::to_string(i)); };
        auto* nums = row->Add<Widget>();
        nums->layout.gap = 8.0f;
        Widget* r1 = ControlsRow(nums);
        r1->Add<Label>("Width")->layout.minWidth = 56.0f;
        auto* width = r1->Add<NumberBox>(320.0, 0.0, 4096.0, 1.0);
        width->suffix = " px";
        width->tooltip = "Drag sideways, click to type, spin buttons or Up / Down";
        Widget* r2 = ControlsRow(nums);
        r2->Add<Label>("Opacity")->layout.minWidth = 56.0f;
        auto* opacity = r2->Add<NumberBox>(80.0, 0.0, 100.0, 5.0);
        opacity->suffix = " %";
        opacity->snap = true;
        Widget* r3 = ControlsRow(nums);
        r3->Add<Label>("Scale")->layout.minWidth = 56.0f;
        auto* scale = r3->Add<NumberBox>(1.0, 0.1, 8.0, 0.05);
        scale->prefix = "x";
        width->onChange = [say](double v) { say("Width: " + std::to_string(int(v))); };
    }

    // --- Color picker ----------------------------------------------------------------------
    {
        Widget* card = Card(left, "Color picker",
                             "Square + hue + alpha; eyedropper, HEX / RGB / HSL / HSV / OKLCH, right click to copy or paste. "
                             "Arrows (Ctrl = hue / alpha) when focused.");
        Widget* row = ControlsRow(card, 16.0f);
        row->layout.align = Align::Start;
        auto* picker = row->Add<ColorPicker>(Color::Hex(0x5B8CFFu));
        picker->layout.width = 280;
        auto* preview = row->Add<Widget>();
        preview->layout.Size(96, 96);
        auto shown = std::make_shared<Animated<Color>>(picker->GetColor());
        preview->onPaint = [shown](DrawList& dl, const Rect& r) {
            dl.FillRect(r, shown->Value(), CornerRadii(18.0f));
            dl.Shadow(r, CornerRadii(18.0f), {{0.0f, 6.0f}, 18.0f, 0.0f, shown->Value().WithAlpha(0.35f)});
        };
        picker->onChange = [shown, preview](Color c) {
            shown->Set(c, Spring::FromResponse(0.25f, 0.9f));
            preview->Invalidate();
        };
    }

    // --- Dialog and context menu ----------------------------------------------------------
    {
        Widget* card = Card(left, "Dialog & context menu", "Modal dialog: blurred backdrop, focus trap, Escape. Right click (or Shift+F10) the area below.");
        Widget* row = ControlsRow(card);
        auto* dlg = ctx.Overlay()->Add<Dialog>("Delete 3 files?");
        auto* msg = dlg->Add<Label>("The files are moved to the recycle bin. You can undo this from the Edit menu.", Label::Role::Muted);
        msg->wrap = true;
        dlg->Add<Checkbox>("Don't ask again");
        dlg->AddButton("Cancel", ButtonVariant::Secondary, [say] { say("Dialog: cancelled"); });
        dlg->AddButton("Delete", ButtonVariant::Danger, [say] { say("Dialog: deleted"); });
        auto* open = row->Add<Button>("Open dialog", ButtonVariant::Primary);
        open->onClick = [dlg] { dlg->Show(); };

        auto* area = card->Add<Panel>(Panel::Variant::Outline);
        area->layout.height = 64;
        area->layout.align = Align::Center;
        area->layout.justify = Justify::Center;
        area->focusable = true;
        area->Add<Label>("Right click here", Label::Role::Muted)->align = TextAlign::Center;
        auto menu = std::make_shared<Menu>();
        menu->Add("Cut", [say] { say("Context: Cut"); }, "Ctrl+X");
        menu->Add("Copy", [say] { say("Context: Copy"); }, "Ctrl+C");
        menu->Add("Paste", [say] { say("Context: Paste"); }, "Ctrl+V");
        menu->AddSeparator();
        Menu& sort = menu->AddSubmenu("Sort by");
        sort.Add("Name", [say] { say("Context: Sort by name"); });
        sort.Add("Date", [say] { say("Context: Sort by date"); });
        menu->AddCheck("Pinned", false, [say](bool on) { say(on ? "Context: pinned" : "Context: unpinned"); });
        area->contextMenu = menu;

        *status = card->Add<Label>("Pick something from a menu...", Label::Role::Small);
    }

    // --- Tree + table in a splitter ----------------------------------------------------------
    {
        Widget* card = Card(right, "Tree, table & splitter", "Drag the divider (or focus it and use the arrows). Click headers to sort, drag separators to resize.");
        auto* split = card->Add<Splitter>(Splitter::Orientation::Horizontal, 0.38f);
        split->layout.height = 300;
        auto* tree = split->First()->Add<TreeView>();
        tree->layout.height = Length::Fill();
        TreeNode* src = tree->AddNode("src");
        src->icon = "\xEE\xA2\xB7";  // folder
        TreeNode* ui = src->Add("ui");
        ui->icon = "\xEE\xA2\xB7";
        for (const char* n : {"Context.cpp", "Widget.cpp", "Popup.cpp"}) ui->Add(n);
        TreeNode* widgets = ui->Add("widgets");
        widgets->icon = "\xEE\xA2\xB7";
        for (const char* n : {"Button.cpp", "Menu.cpp", "Table.cpp", "TreeView.cpp", "Splitter.cpp"}) widgets->Add(n);
        TreeNode* render = src->Add("render");
        render->icon = "\xEE\xA2\xB7";
        for (const char* n : {"DrawList.cpp", "Font.cpp", "Svg.cpp"}) render->Add(n);
        tree->AddNode("README.md");
        tree->AddNode("CMakeLists.txt");
        tree->SetExpanded(src, true);
        tree->SetExpanded(ui, true);
        tree->onNodeActivate = [say](TreeNode* n) { say("Tree: " + n->text); };

        auto* table = split->Second()->Add<Table>();
        table->layout.height = Length::Fill();
        table->AddColumn("Name", 150);
        table->AddColumn("Size (KB)", 90).Numeric();
        table->AddColumn("Kind", 90);
        for (int i = 0; i < 60; ++i) {
            const char* name = kFileNames[i % 10];
            char size[16];
            std::snprintf(size, sizeof(size), "%d", (i * 7919) % 2000 + 1);
            std::string kind = std::string(name).substr(std::string(name).find('.') + 1);
            table->rows.push_back({std::to_string(i + 1) + "_" + name, size, kind});
        }
        table->SortBy(1, false);
        table->onActivate = [say, table](int row) { say("Table: " + table->RowData(size_t(row))[0]); };
    }

    {
        Widget* card = Card(right, "Docking", "Drag a tab to an edge to split, or to the center to group. Escape cancels.");
        auto* dock = card->Add<DockSpace>();
        dock->layout.height = 230;
        auto* editor = dock->AddPanel("Editor");
        auto* text = editor->Add<TextBox>();
        text->multiline = true;
        text->layout.height = Length::Fill();
        text->SetText("Edit this text and move the tab.\nThe contents stay with the panel.");
        auto* tools = dock->AddPanel("Tools");
        tools->Add<Checkbox>("Show guides");
        tools->Add<Checkbox>("Snap to grid");
        dock->Dock(tools, editor, DockSpace::Side::Right, 0.4f);
        dock->AddPanel("Notes")->Add<Label>("Drop another tab here to group it.");
    }

    // --- Virtual list -----------------------------------------------------------------------
    {
        Widget* card = Card(right, "Virtual list", "100 000 rows; only the visible ones are drawn. Arrows, PageUp / PageDown, Home / End.");
        auto* list = card->Add<VirtualList>();
        list->itemCount = 100000;
        list->itemHeight = 30.0f;
        list->layout.height = 220;
        list->onPaintItem = [list](DrawList& dl, size_t i, const Rect& r, const RowState& s) {
            const Theme& t = list->GetTheme();
            Color dot = Color(HSL{float(i * 37 % 360), 0.65f, 0.6f});
            dl.FillCircle({r.x + 16.0f, r.Center().y}, 5.0f, dot);
            char buf[48];
            std::snprintf(buf, sizeof(buf), "Row %zu", i + 1);
            TextOptions left;
            left.valign = TextVAlign::Center;
            dl.Text(t.Font(), t.fontSize, Rect{r.x + 30.0f, r.y, r.w - 120.0f, r.h}, buf, s.selected ? t.text : t.text.MultiplyAlpha(0.85f),
                    left);
            std::snprintf(buf, sizeof(buf), "%zu KB", (i * 2654435761u) % 9973);
            TextOptions right = left;
            right.align = TextAlign::Right;
            dl.Text(t.Font(), t.fontSizeSmall, Rect{r.x, r.y, r.w - 14.0f, r.h}, buf, t.textMuted, right);
        };
        list->onActivate = [say](int i) { say("Virtual list: row " + std::to_string(i + 1)); };
        list->SetSelected(0, false);
    }
}

} // namespace demo
