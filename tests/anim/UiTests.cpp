// Headless tests of the UI toolkit: layout, input routing, focus, popups, widgets.
// Built against the real DrawList / Font when track A is present, otherwise against
// the stubs in tests/anim/stubs (IDEX_TEST_STUBS).
#include "ideX/ideX.h"
#include "TestRunner.h"

#include <string>

using namespace ideX;
using namespace ideX::ui;

#ifdef IDEX_TEST_STUB_DRAWLIST
namespace ideX {
extern int g_stubDrawCalls;
int StubStackDepth();
} // namespace ideX
#endif

namespace {

struct FakePlatform final : IPlatformServices {
    Cursor cursor = Cursor::Arrow;
    std::string clipboard;
    double time = 0.0;
    void SetCursor(Cursor c) override { cursor = c; }
    std::string GetClipboardText() override { return clipboard; }
    void SetClipboardText(std::string_view t) override { clipboard = std::string(t); }
    double TimeSeconds() override { return time; }
    // Eyedropper: off unless a test turns it on; the pending pick is completed by the test.
    bool canPick = false;
    std::function<void(std::optional<Color>)> pick;
    bool CanPickScreenColor() const override { return canPick; }
    bool PickScreenColor(std::function<void(std::optional<Color>)> done) override {
        if (!canPick) return false;
        pick = std::move(done);
        return true;
    }
};

struct Fixture {
    FakePlatform platform;
    Context ctx;
    Widget* root;

    explicit Fixture(Vec2 size = {400.0f, 300.0f}) {
        ctx.SetPlatformServices(&platform);
        ctx.SetViewport(size, 1.0f);
        root = ctx.Root();
    }
    void Frame(float dt = 1.0f / 60.0f) {
        platform.time += dt;
        ctx.Update(dt);
        ctx.Render();
    }
    void Settle(float seconds = 2.0f) {
        for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f) Frame();
    }
    void Move(Vec2 p) { ctx.OnMouseMove(p); }
    void Down(Vec2 p, int clicks = 1) {
        ctx.OnMouseMove(p);
        ctx.OnMouseButton(MouseButton::Left, true, p, {}, clicks);
    }
    void Up(Vec2 p) { ctx.OnMouseButton(MouseButton::Left, false, p, {}); }
    void Click(Vec2 p, int clicks = 1) {
        Down(p, clicks);
        Up(p);
    }
    void Key(ideX::Key k, KeyMods mods = {}) {
        ctx.OnKey(k, true, false, mods);
        ctx.OnKey(k, false, false, mods);
    }
    void Type(std::string_view s) {
        for (size_t i = 0; i < s.size();) ctx.OnTextInput(utf8::Decode(s, i));
    }
};

KeyMods Ctrl() { KeyMods m; m.ctrl = true; return m; }
KeyMods Shift() { KeyMods m; m.shift = true; return m; }

// Records enter / leave / click order.
class Probe : public Widget {
public:
    int enters = 0, leaves = 0, downs = 0;
    void OnMouseEnter() override { ++enters; }
    void OnMouseLeave() override { ++leaves; }
    bool OnMouseDown(const MouseEvent& e) override {
        ++downs;
        return Widget::OnMouseDown(e);
    }
};

// Width of one character of the test font (stub monospace font, or the TextBox fallback without a font).
float GetCharWidthForTests(TextBox* tb) {
    const Theme& t = tb->GetTheme();
    const FontPtr& f = t.Font();
    return f ? f->MeasureWidth("a", t.fontSize) : t.fontSize * 0.55f;
}

Widget* Box(Widget* parent, Length w, Length h) {
    auto* b = parent->Add<Widget>();
    b->layout.width = w;
    b->layout.height = h;
    return b;
}

} // namespace

// ===========================================================================
// Layout
// ===========================================================================
TEST(Layout_RowFillAndFixed) {
    Fixture f;
    f.root->layout.padding = EdgeInsets(10.0f);
    auto* row = f.root->Add<Widget>();
    row->layout.Row().Gap(10.0f);
    row->layout.height = 40;
    Widget* a = Box(row, 50, Length::Auto());
    Widget* b = Box(row, Length::Fill(1), Length::Auto());
    Widget* c = Box(row, Length::Fill(2), Length::Auto());
    f.Frame();
    CHECK_NEAR(row->Bounds().w, 380.0f, 1e-3f);
    CHECK_NEAR(a->Bounds().x, 10.0f, 1e-3f);
    CHECK_NEAR(a->Bounds().w, 50.0f, 1e-3f);
    CHECK_NEAR(b->Bounds().x, 70.0f, 1e-3f);
    CHECK_NEAR(b->Bounds().w, 310.0f / 3.0f, 1e-2f);
    CHECK_NEAR(c->Bounds().w, 620.0f / 3.0f, 1e-2f);
    CHECK_NEAR(c->Bounds().Right(), 390.0f, 1e-2f);
    CHECK_NEAR(a->Bounds().h, 40.0f, 1e-3f);  // stretched on the cross axis

    // Max width on a Fill item: frozen at the limit, the rest goes to the other one.
    b->layout.maxWidth = 30.0f;
    f.Frame();
    CHECK_NEAR(b->Bounds().w, 30.0f, 1e-3f);
    CHECK_NEAR(c->Bounds().w, 280.0f, 1e-2f);
}

TEST(Layout_JustifyAndAlign) {
    Fixture f;
    f.root->layout.padding = EdgeInsets(10.0f);
    auto* row = f.root->Add<Widget>();
    row->layout.Row();
    row->layout.height = 60;
    row->layout.justify = Justify::SpaceBetween;
    row->layout.align = Align::Center;
    Widget* a = Box(row, 20, 20);
    Widget* b = Box(row, 20, 20);
    Widget* c = Box(row, 20, 20);
    c->layout.alignSelf = AlignSelf::End;
    f.Frame();
    CHECK_NEAR(a->Bounds().x, 10.0f, 1e-3f);
    CHECK_NEAR(b->Bounds().x, 190.0f, 1e-3f);
    CHECK_NEAR(c->Bounds().x, 370.0f, 1e-3f);
    CHECK_NEAR(a->Bounds().y, row->Bounds().y + 20.0f, 1e-3f);
    CHECK_NEAR(c->Bounds().y, row->Bounds().y + 40.0f, 1e-3f);

    row->layout.justify = Justify::Center;
    c->visible = false;  // hidden children take no space
    f.Frame();
    CHECK_NEAR(a->Bounds().x, 10.0f + 170.0f, 1e-3f);
    CHECK_NEAR(b->Bounds().x, 10.0f + 190.0f, 1e-3f);

    row->layout.justify = Justify::SpaceEvenly;
    f.Frame();
    CHECK_NEAR(a->Bounds().x, 10.0f + 340.0f / 3.0f, 1e-2f);
}

TEST(Layout_NestedAutoSizePercentMargins) {
    Fixture f;
    f.root->layout.padding = EdgeInsets(10.0f);
    auto* panel = f.root->Add<Widget>();
    panel->layout.padding = EdgeInsets(8.0f);
    panel->layout.alignSelf = AlignSelf::Start;  // shrink-wrap instead of stretching
    Widget* c1 = Box(panel, 100, 20);
    c1->layout.margin = EdgeInsets(4.0f);
    Widget* c2 = Box(panel, Length::Percent(50), 10);
    f.Frame();
    // Content width = max(100 + 8, 50% of 364) = 182; like CSS, the percentage then resolves
    // against the final (shrink-wrapped) content box: 50% of 182.
    CHECK_NEAR(panel->Bounds().w, 198.0f, 1e-3f);
    CHECK_NEAR(panel->Bounds().h, 8.0f + 28.0f + 10.0f + 8.0f, 1e-3f);
    CHECK_NEAR(c1->Bounds().x, panel->Bounds().x + 12.0f, 1e-3f);
    CHECK_NEAR(c1->Bounds().y, panel->Bounds().y + 12.0f, 1e-3f);
    CHECK_NEAR(c2->Bounds().w, 91.0f, 1e-3f);

    // Row of columns: each column sizes to its content.
    auto* row = f.root->Add<Widget>();
    row->layout.Row().Gap(5.0f);
    row->layout.alignSelf = AlignSelf::Start;
    auto* col1 = row->Add<Widget>();
    Box(col1, 30, 10);
    Box(col1, 40, 10);
    auto* col2 = row->Add<Widget>();
    col2->layout.minWidth = 70.0f;
    Box(col2, 20, 50);
    f.Frame();
    CHECK_NEAR(col1->Bounds().w, 40.0f, 1e-3f);
    CHECK_NEAR(col2->Bounds().w, 70.0f, 1e-3f);
    CHECK_NEAR(row->Bounds().w, 115.0f, 1e-3f);
    CHECK_NEAR(row->Bounds().h, 50.0f, 1e-3f);
    CHECK_NEAR(col1->Bounds().h, 50.0f, 1e-3f);  // stretched to the row height
}

TEST(Layout_StackAndFloating) {
    Fixture f;
    auto* stack = f.root->Add<Widget>();
    stack->layout.mode = LayoutMode::Stack;
    stack->layout.height = 100;
    stack->layout.padding = EdgeInsets(10.0f);
    Widget* full = stack->Add<Widget>();
    Widget* centered = Box(stack, 20, 20);
    centered->layout.alignSelf = AlignSelf::Center;
    Widget* floating = Box(stack, 10, 10);
    floating->layout.floating = true;
    floating->layout.position = {5.0f, 7.0f};
    f.Frame();
    CHECK(full->Bounds() == Rect(10, 10, 380, 80));
    CHECK(centered->Bounds() == Rect(190, 40, 20, 20));
    CHECK(floating->Bounds() == Rect(15, 17, 10, 10));
}

// ===========================================================================
// Input
// ===========================================================================
TEST(Input_ClickZOrderAndDisabled) {
    Fixture f;
    auto* stack = f.root->Add<Panel>();
    stack->layout.mode = LayoutMode::Stack;
    stack->layout.height = 100;
    auto* b1 = stack->Add<Button>("A");
    auto* b2 = stack->Add<Button>("B");  // on top of b1
    int c1 = 0, c2 = 0;
    b1->onClick = [&] { ++c1; };
    b2->onClick = [&] { ++c2; };
    f.Frame();
    Vec2 p = b2->Bounds().Center();
    f.Click(p);
    CHECK(c2 == 1 && c1 == 0);

    // Disabled widgets swallow hits (nothing behind them gets clicked) but do not fire.
    b2->enabled = false;
    f.Click(p);
    CHECK(c2 == 1 && c1 == 0);
    // Hidden widgets are skipped.
    b2->visible = false;
    f.Frame();
    f.Click(p);
    CHECK(c1 == 1);

    // Press inside, release outside: no click; mouse moves while pressed keep the capture.
    f.Down(p);
    CHECK(b1->IsPressed());
    f.Move({p.x, 250.0f});
    f.Up({p.x, 250.0f});
    CHECK(c1 == 1);
    CHECK(!b1->IsPressed());

    // A plain widget with onClick is clickable; labels are transparent to the mouse.
    auto* card = f.root->Add<Widget>();
    card->layout.height = 40;
    auto* label = card->Add<Label>("text");
    int cardClicks = 0;
    card->onClick = [&] { ++cardClicks; };
    f.Frame();
    f.Click(label->Bounds().Center());
    CHECK(cardClicks == 1);
}

TEST(Input_HoverChainEnterLeave) {
    Fixture f;
    auto* outer = f.root->Add<Probe>();
    outer->layout.height = 100;
    outer->layout.padding = EdgeInsets(20.0f);
    auto* inner = outer->Add<Probe>();
    inner->layout.height = 40;
    f.Frame();
    f.Move(inner->Bounds().Center());
    CHECK(outer->enters == 1 && inner->enters == 1);
    CHECK(outer->IsHovered() && inner->IsHovered());
    f.Move({outer->Bounds().x + 5.0f, outer->Bounds().y + 5.0f});
    CHECK(inner->leaves == 1 && outer->leaves == 0);
    CHECK(outer->IsHovered() && !inner->IsHovered());
    f.Move({200.0f, 280.0f});
    CHECK(outer->leaves == 1);
    f.Move(inner->Bounds().Center());
    f.ctx.OnMouseLeave();
    CHECK(!outer->IsHovered() && !inner->IsHovered());
    CHECK(f.ctx.HoveredWidget() == nullptr);
}

TEST(Input_CaptureDragSlider) {
    Fixture f;
    auto* s = f.root->Add<Slider>(0.0f, 100.0f, 50.0f);
    float changed = -1.0f;
    s->onChange = [&](float v) { changed = v; };
    f.Frame();
    Rect r = s->Bounds();
    f.Down({r.x + 12.0f, r.Center().y});
    CHECK(s->Value() < 5.0f);
    f.Move({1000.0f, 290.0f});  // far outside: still routed to the slider
    CHECK_NEAR(s->Value(), 100.0f, 1e-4f);
    CHECK_NEAR(changed, 100.0f, 1e-4f);
    f.Up({1000.0f, 290.0f});
    f.Move({r.x + 20.0f, r.Center().y});
    CHECK_NEAR(s->Value(), 100.0f, 1e-4f);  // released: moves no longer drag
    // Keyboard.
    f.Key(Key::Home);
    CHECK_NEAR(s->Value(), 0.0f, 1e-4f);
    s->step = 10.0f;
    f.Key(Key::Right);
    CHECK_NEAR(s->Value(), 10.0f, 1e-4f);
}

TEST(Focus_TabNavigation) {
    Fixture f;
    auto* b1 = f.root->Add<Button>("1");
    auto* b2 = f.root->Add<Button>("2");
    b2->enabled = false;
    auto* b3 = f.root->Add<Button>("3");
    b3->visible = false;
    auto* b4 = f.root->Add<Button>("4");
    auto* tb = f.root->Add<TextBox>("abc");
    int clicks = 0;
    b1->onClick = [&] { ++clicks; };
    f.Frame();
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == b1);
    CHECK(b1->IsFocusVisible());
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == b4);
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == tb);
    CHECK(tb->SelectedText() == "abc");  // tabbing into a field selects it
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == b1);
    f.Key(Key::Tab, Shift());
    CHECK(f.ctx.Focused() == tb);
    f.Key(Key::Tab, Shift());
    f.Key(Key::Tab, Shift());
    CHECK(f.ctx.Focused() == b1);
    f.Key(Key::Enter);
    CHECK(clicks == 1);
    // Mouse focus is not "visible"; clicking empty space clears focus.
    f.Click(b4->Bounds().Center());
    CHECK(f.ctx.Focused() == b4 && !b4->IsFocusVisible());
    f.Click({390.0f, 290.0f});
    CHECK(f.ctx.Focused() == nullptr);
}

// RTTI-free type queries: WidgetCast / FindById<T> / TypeName through IDEX_WIDGET_TYPE.
class FancyButton : public Button {
public:
    IDEX_WIDGET_TYPE(FancyButton, Button)
    using Button::Button;
};

TEST(Widget_TypeTags) {
    Fixture f;
    auto* plain = f.root->Add<Widget>();
    auto* button = f.root->Add<Button>("b");
    auto* fancy = f.root->Add<FancyButton>("f");
    fancy->id = "fancy";
    button->id = "button";
    CHECK(WidgetCast<Button>(button) == button);
    CHECK(WidgetCast<Button>(fancy) == fancy);            // derived classes match their bases
    CHECK(WidgetCast<FancyButton>(button) == nullptr);
    CHECK(WidgetCast<Button>(plain) == nullptr);
    CHECK(WidgetCast<Widget>(plain) == plain);
    CHECK(WidgetCast<Label>(static_cast<Widget*>(nullptr)) == nullptr);
    CHECK(f.root->FindById<FancyButton>("fancy") == fancy);
    CHECK(f.root->FindById<Button>("fancy") == fancy);
    CHECK(f.root->FindById<FancyButton>("button") == nullptr);
    CHECK(f.root->FindById<Slider>("button") == nullptr);
    CHECK(std::string(fancy->TypeName()) == "FancyButton");
    CHECK(std::string(plain->TypeName()) == "Widget");
    const Widget* cw = button;
    CHECK(WidgetCast<Button>(cw) == button);
    CHECK(Button::StaticWidgetType() != FancyButton::StaticWidgetType());
}

// Directional focus navigation (arrow keys) and Enter / Space activation.
TEST(Focus_DirectionalNavigation) {
    Fixture f({600.0f, 400.0f});
    // 3 x 2 grid of buttons, plus a slider (consumes Left / Right) and a single-line text box below.
    Button* grid[2][3] = {};
    int clicks[2][3] = {};
    for (int r = 0; r < 2; ++r) {
        auto* row = f.root->Add<Widget>();
        row->layout.Row().Gap(20.0f);
        for (int c = 0; c < 3; ++c) {
            grid[r][c] = row->Add<Button>("b" + std::to_string(r) + std::to_string(c));
            grid[r][c]->layout.width = 100;
            int* counter = &clicks[r][c];
            grid[r][c]->onClick = [counter] { ++*counter; };
        }
    }
    auto* slider = f.root->Add<Slider>(0.0f, 10.0f, 5.0f);
    slider->step = 1.0f;
    auto* field = f.root->Add<TextBox>("text");
    f.Frame();

    // Nothing focused: arrows do nothing (they may belong to the application).
    f.Key(Key::Right);
    CHECK(f.ctx.Focused() == nullptr);
    CHECK(f.ctx.MoveFocus(Context::FocusDirection::Right));  // the API starts at the first widget
    CHECK(f.ctx.Focused() == grid[0][0]);
    CHECK(grid[0][0]->IsFocusVisible());
    f.Key(Key::Right);
    CHECK(f.ctx.Focused() == grid[0][1]);
    f.Key(Key::Right);
    CHECK(f.ctx.Focused() == grid[0][2]);
    f.Key(Key::Right);  // nothing further right: stays
    CHECK(f.ctx.Focused() == grid[0][2]);
    f.Key(Key::Down);   // straight below
    CHECK(f.ctx.Focused() == grid[1][2]);
    f.Key(Key::Left);
    CHECK(f.ctx.Focused() == grid[1][1]);
    f.Key(Key::Up);
    CHECK(f.ctx.Focused() == grid[0][1]);
    // Activation: Enter and Space click the focused widget.
    f.Key(Key::Enter);
    f.Key(Key::Space);
    CHECK(clicks[0][1] == 2);
    // Down from the bottom row reaches the slider; the slider uses Left / Right itself.
    f.Key(Key::Down);
    f.Key(Key::Down);
    CHECK(f.ctx.Focused() == slider);
    f.Key(Key::Right);
    CHECK(f.ctx.Focused() == slider && slider->Value() == 6.0f);
    // Up / Down are used by the slider too; a single-line text box leaves them free.
    field->Focus();
    f.Key(Key::Up);
    CHECK(f.ctx.Focused() != field);
    // Shift / Ctrl + arrows never navigate.
    grid[0][0]->Focus();
    f.Key(Key::Right, Shift());
    f.Key(Key::Right, Ctrl());
    CHECK(f.ctx.Focused() == grid[0][0]);
    // Invisible and disabled widgets are skipped.
    grid[0][1]->enabled = false;
    f.Key(Key::Right);
    CHECK(f.ctx.Focused() == grid[0][2]);
    grid[0][1]->enabled = true;
    // An open dialog scopes the navigation.
    auto* dlg = f.ctx.Overlay()->Add<Dialog>("Scoped");
    Button* ok = dlg->AddButton("OK");
    Button* cancel = dlg->AddButton("Cancel");
    dlg->Show();
    f.Settle(0.5f);
    CHECK(f.ctx.Focused() == ok);
    f.Key(Key::Right);
    CHECK(f.ctx.Focused() == cancel);
    f.Key(Key::Up);  // nothing above inside the dialog: stays inside
    CHECK(f.ctx.Focused() == cancel);
    f.Key(Key::Escape);
    f.Settle(0.5f);
}

TEST(Tree_DeferredRemoval) {
    Fixture f;
    auto* list = f.root->Add<Widget>();
    Button* self = list->Add<Button>("remove me");
    auto* other = list->Add<Button>("clear all");
    for (int i = 0; i < 3; ++i) list->Add<Label>("x");
    self->onClick = [self] { self->Remove(); };
    other->onClick = [list] { list->ClearChildren(); };
    f.Frame();
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == self);
    f.Click(self->Bounds().Center());
    CHECK(list->ChildCount() == 4);
    CHECK(f.ctx.Focused() == nullptr);
    f.Frame();
    f.Click(other->Bounds().Center());
    CHECK(list->ChildCount() == 0);
    CHECK(f.ctx.HoveredWidget() != other);
    f.Frame();
    f.Move({10.0f, 10.0f});
    f.Frame();
}

TEST(Popup_ComboBox) {
    Fixture f;
    auto* combo = f.root->Add<ComboBox>(std::vector<std::string>{"One", "Two", "Three"});
    combo->layout.alignSelf = AlignSelf::Start;
    int changed = -1;
    combo->onChange = [&](int i) { changed = i; };
    f.Frame();
    f.Click(combo->Bounds().Center());
    CHECK(combo->IsOpen());
    CHECK(f.ctx.Focused() == combo);
    f.Settle(1.0f);
    f.Key(Key::Down);
    f.Key(Key::Enter);
    CHECK(combo->Selected() == 1 && changed == 1);
    CHECK(!combo->IsOpen());

    // Outside click closes; a click on the combo itself toggles.
    f.Click(combo->Bounds().Center());
    CHECK(combo->IsOpen());
    f.Click(combo->Bounds().Center());
    CHECK(!combo->IsOpen());
    f.Click(combo->Bounds().Center());
    f.Settle(1.0f);
    f.Click({390.0f, 290.0f});
    CHECK(!combo->IsOpen());
    f.Key(Key::Escape);

    // Pick with the mouse: find the third row in the popup.
    f.Click(combo->Bounds().Center());
    f.Settle(1.0f);
    Popup* popup = nullptr;
    for (auto& c : f.ctx.Overlay()->Children())
        if (auto* p = WidgetCast<Popup>(c.get())) popup = p;
    CHECK(popup && popup->IsOpen());
    if (popup) {
        auto* sv = WidgetCast<ScrollView>(popup->Child(0));
        CHECK(sv != nullptr);
        if (sv) {
            Widget* row = nullptr;
            int k = 0;
            for (auto& c : sv->Content()->Children())
                if (!c->IsRemoved() && k++ == 2) row = c.get();
            CHECK(row != nullptr);
            if (row) {
                CHECK(popup->Bounds().y >= combo->Bounds().Bottom());  // opens below
                f.Click(row->ScreenBounds().Center());
                CHECK(combo->Selected() == 2);
                CHECK(!combo->IsOpen());
            }
        }
    }
    // Escape closes an open popup; removing the owner while open is safe.
    f.Click(combo->Bounds().Center());
    f.Key(Key::Escape);
    CHECK(!combo->IsOpen());
    f.Click(combo->Bounds().Center());
    combo->Remove();
    f.Settle(0.5f);
    for (auto& c : f.ctx.Overlay()->Children()) CHECK(WidgetCast<Popup>(c.get()) == nullptr || c->IsRemoved());
}

TEST(TextBox_Editing) {
    Fixture f;
    auto* tb = f.root->Add<TextBox>();
    std::string last;
    tb->onChange = [&](const std::string& s) { last = s; };
    f.Frame();
    f.Click(tb->Bounds().Center());
    CHECK(tb->IsFocused());
    f.Type("hello world");
    CHECK(tb->Text() == "hello world" && last == "hello world");
    CHECK(tb->Caret() == 11);
    f.Key(Key::Left, Ctrl());
    CHECK(tb->Caret() == 6);
    KeyMods shift = Shift();
    f.Key(Key::End, shift);
    CHECK(tb->SelectedText() == "world");
    f.Key(Key::C, Ctrl());
    CHECK(f.platform.clipboard == "world");
    f.Key(Key::Backspace);
    CHECK(tb->Text() == "hello ");
    f.Key(Key::V, Ctrl());
    CHECK(tb->Text() == "hello world");
    f.Key(Key::Home);
    for (int i = 0; i < 5; ++i) f.Key(Key::Right, shift);
    CHECK(tb->SelectedText() == "hello");
    f.Type("J");
    CHECK(tb->Text() == "J world");
    f.Key(Key::Backspace, Ctrl());
    CHECK(tb->Text() == " world");
    f.Key(Key::A, Ctrl());
    f.Key(Key::X, Ctrl());
    CHECK(tb->Text().empty() && f.platform.clipboard == " world");
    // UTF-8: one code point, two bytes.
    f.Type("\xD0\x96");
    CHECK(tb->Text().size() == 2 && tb->Caret() == 2);
    f.Key(Key::Backspace);
    CHECK(tb->Text().empty());
    // Length limit (code points).
    tb->maxLength = 3;
    f.Type("abcdef");
    CHECK(tb->Text() == "abc");
    // Mouse: click places the caret, double click selects a word.
    tb->maxLength = 0;
    tb->SetText("one two three");
    f.Settle(0.5f);
    float charW = GetCharWidthForTests(tb);
    Rect area = tb->ContentRect();
    f.Click({area.x + charW * 5.0f + 1.0f, area.Center().y});
    CHECK(tb->Caret() == 5);
    f.Click({area.x + charW * 5.0f + 1.0f, area.Center().y}, 2);
    CHECK(tb->SelectedText() == "two");
    int submitted = 0;
    tb->onSubmit = [&](const std::string&) { ++submitted; };
    f.Key(Key::Enter);
    CHECK(submitted == 1);
}

TEST(TextBox_UndoRedo) {
    Fixture f;
    auto* tb = f.root->Add<TextBox>();
    f.Frame();
    tb->Focus();
    f.Type("hello world");
    CHECK(tb->CanUndo());
    // Typing is coalesced word by word: one undo removes "world", the next " hello".
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text() == "hello ");
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text().empty());
    CHECK(!tb->CanUndo());
    f.Key(Key::Y, Ctrl());
    CHECK(tb->Text() == "hello ");
    KeyMods ctrlShift = Ctrl();
    ctrlShift.shift = true;
    f.Key(Key::Z, ctrlShift);
    CHECK(tb->Text() == "hello world");
    CHECK(tb->Caret() == 11);
    CHECK(!tb->CanRedo());
    // Backspaces coalesce; moving the caret starts a new step.
    f.Key(Key::Backspace);
    f.Key(Key::Backspace);
    CHECK(tb->Text() == "hello wor");
    f.Key(Key::Home);
    f.Type("X");
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text() == "hello wor");
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text() == "hello world");
    // A new edit clears the redo stack; selection replacement and paste are single steps.
    f.Key(Key::A, Ctrl());
    f.Type("new");
    CHECK(tb->Text() == "new");
    CHECK(!tb->CanRedo());
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text() == "hello world");
    CHECK(tb->SelectedText() == "hello world");  // selection restored
    f.platform.clipboard = "paste";
    f.Key(Key::End);
    f.Key(Key::V, Ctrl());
    CHECK(tb->Text() == "hello worldpaste");
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text() == "hello world");
    // SetText resets the history; undoLimit bounds it.
    tb->SetText("fresh");
    CHECK(!tb->CanUndo() && !tb->CanRedo());
    tb->undoLimit = 3;
    for (int i = 0; i < 10; ++i) {
        f.Key(Key::End);
        f.Type(" w");
    }
    int steps = 0;
    while (tb->CanUndo() && steps < 50) {
        tb->Undo();
        ++steps;
    }
    CHECK(steps == 3);
    // Read-only: no edits, no undo.
    tb->readOnly = true;
    std::string before = tb->Text();
    f.Type("zzz");
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text() == before);
}

TEST(TextBox_MultilineCaret) {
    Fixture f({600.0f, 400.0f});
    auto* tb = f.root->Add<TextBox>();
    tb->multiline = true;
    tb->layout.width = 200;  // content width 180 = 23 chars of the fallback metrics
    tb->visibleLines = 3;
    f.Frame();
    tb->Focus();
    f.Type("first");
    f.Key(Key::Enter);  // inserts a line break
    f.Type("second line");
    f.Key(Key::Enter);
    f.Type("x");
    CHECK(tb->Text() == "first\nsecond line\nx");
    f.Frame();
    CHECK(tb->LineCount() == 3);
    CHECK(tb->LineOfCaret() == 2);
    // Up keeps the column (goal x), clamped to shorter lines.
    f.Key(Key::Up);
    CHECK(tb->LineOfCaret() == 1);
    CHECK(tb->Caret() == 6 + 1);  // "second line" starts at 6; column 1
    f.Key(Key::End);
    CHECK(tb->Caret() == 17);     // end of "second line"
    f.Key(Key::Up);
    CHECK(tb->Caret() == 5);      // end of "first" (shorter)
    f.Key(Key::Down);
    CHECK(tb->Caret() == 17);     // goal column remembered
    f.Key(Key::Home);
    CHECK(tb->Caret() == 6);
    f.Key(Key::Down, Shift());
    CHECK(tb->SelectedText() == "second line\n");
    f.Key(Key::Up);  // collapses and moves
    CHECK(!tb->HasSelection());
    // Ctrl+Home / Ctrl+End: whole document; Enter does not submit, Ctrl+Enter does.
    f.Key(Key::End, Ctrl());
    CHECK(tb->Caret() == tb->Text().size());
    int submitted = 0;
    tb->onSubmit = [&](const std::string&) { ++submitted; };
    f.Key(Key::Enter, Ctrl());
    CHECK(submitted == 1);
    f.Key(Key::Home, Ctrl());
    CHECK(tb->Caret() == 0);

    // Word wrapping: a long paragraph becomes several visual lines.
    tb->SetText("alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho sigma tau upsilon");
    f.Frame();
    size_t lines = tb->LineCount();
    CHECK(lines >= 5);
    f.Key(Key::Home, Ctrl());
    f.Key(Key::Down);
    CHECK(tb->LineOfCaret() == 1);
    f.Key(Key::End);
    CHECK(tb->LineOfCaret() == 1);
    f.Key(Key::PageDown);
    CHECK(tb->LineOfCaret() == std::min<size_t>(lines - 1, 1 + 2));
    // Vertical scrolling keeps the caret visible (3 rows visible).
    f.Key(Key::End, Ctrl());
    f.Settle(1.0f);
    CHECK(tb->ScrollOffset().y > 1.0f);
    // Mouse: clicking a row places the caret on that row; dragging selects across rows.
    Rect area = tb->ContentRect();
    float lh = tb->GetTheme().fontSize * 1.3f;
    f.Key(Key::Home, Ctrl());
    f.Settle(1.0f);
    CHECK(tb->ScrollOffset().y < 0.5f);
    f.Down({area.x + 1.0f, area.y + lh * 0.5f});
    f.Move({area.x + 40.0f, area.y + lh * 1.5f});
    f.Up({area.x + 40.0f, area.y + lh * 1.5f});
    CHECK(tb->LineOfCaret() == 1);
    CHECK(tb->HasSelection() && tb->SelectedText().size() > 5);
    // Single-line mode leaves Up / Down unhandled (directional focus navigation).
    tb->multiline = false;
    f.Frame();
    size_t caret = tb->Caret();
    f.Key(Key::Up);
    CHECK(tb->Caret() == caret);
}

TEST(TextBox_PasswordAndMaxLength) {
    Fixture f;
    auto* tb = f.root->Add<TextBox>();
    tb->password = true;
    f.Frame();
    tb->Focus();
    f.Type("s3cr\xC3\xA9t");  // 6 code points, one of them 2 bytes
    CHECK(tb->Text() == "s3cr\xC3\xA9t");
    // Copy / cut never expose the password; word jumps go to the ends.
    f.platform.clipboard = "unchanged";
    f.Key(Key::A, Ctrl());
    f.Key(Key::C, Ctrl());
    f.Key(Key::X, Ctrl());
    CHECK(f.platform.clipboard == "unchanged");
    CHECK(tb->Text() == "s3cr\xC3\xA9t");
    f.Key(Key::End);
    f.Key(Key::Left, Ctrl());
    CHECK(tb->Caret() == 0);
    // Caret moves by code point.
    f.Key(Key::End);
    f.Key(Key::Left);
    CHECK(tb->Caret() == 6);  // before "t", after the 2-byte code point
    // The mask is laid out per code point: a click after 2 mask glyphs lands at byte 2.
    f.Frame();
    Rect area = tb->ContentRect();
    float charW = GetCharWidthForTests(tb);
    f.Click({area.x + charW * 2.0f + 1.0f, area.Center().y});
    CHECK(tb->Caret() == 2);
    // maxLength counts code points and also limits paste.
    tb->password = false;
    tb->SetText("");
    tb->maxLength = 4;
    f.Type("ab\xC3\xA9" "cdef");
    CHECK(tb->Text() == "ab\xC3\xA9" "c");
    f.platform.clipboard = "zzz";
    f.Key(Key::V, Ctrl());
    CHECK(tb->Text() == "ab\xC3\xA9" "c");
    f.Key(Key::A, Ctrl());
    f.Key(Key::V, Ctrl());
    CHECK(tb->Text() == "zzz");
    // Single-line paste flattens line breaks.
    tb->maxLength = 0;
    f.platform.clipboard = "a\r\nb";
    f.Key(Key::V, Ctrl());
    CHECK(tb->Text() == "zzza b");
}

TEST(TextBox_ImeComposition) {
    Fixture f;
    auto* tb = f.root->Add<TextBox>("ab");
    f.Frame();
    tb->Focus();
    tb->SetCaret(1);
    Rect caret;
    CHECK(f.ctx.TextInputCaret(caret));
    CHECK(caret.x >= tb->ScreenBounds().x && caret.x <= tb->ScreenBounds().Right());
    CompositionEvent e;
    e.type = CompositionEvent::Type::Start;
    f.ctx.OnComposition(e);
    CHECK(tb->IsComposing());
    e.type = CompositionEvent::Type::Update;
    e.text = "\xE3\x81\x8B";  // U+304B
    e.caret = e.text.size();
    f.ctx.OnComposition(e);
    CHECK(tb->CompositionText() == e.text);
    CHECK(tb->Text() == "ab");  // not committed yet
    f.Frame();
    Rect during;
    CHECK(f.ctx.TextInputCaret(during));
    CHECK(during.x > caret.x);  // the caret follows the composition string
    e.type = CompositionEvent::Type::End;
    e.text.clear();
    f.ctx.OnComposition(e);
    f.ctx.OnTextInput(0x304B);  // the committed result arrives as text input
    CHECK(!tb->IsComposing());
    CHECK(tb->Text() == "a\xE3\x81\x8B" "b");
    f.Key(Key::Z, Ctrl());
    CHECK(tb->Text() == "ab");
    // No text input focused: no IME caret.
    tb->readOnly = true;
    CHECK(!f.ctx.TextInputCaret(caret));
    f.ctx.SetFocus(nullptr);
    CHECK(!f.ctx.TextInputCaret(caret));
}

TEST(ScrollView_WheelClampAndClip) {
    Fixture f;
    auto* above = f.root->Add<Button>("above");
    auto* sv = f.root->Add<ScrollView>();
    sv->layout.height = 100;
    std::vector<Widget*> items;
    for (int i = 0; i < 20; ++i) {
        auto* b = sv->Add<Button>("item " + std::to_string(i));
        b->layout.height = 30;
        items.push_back(b);
    }
    f.Frame();
    CHECK(items[0]->Parent() == sv->Content());
    CHECK_NEAR(sv->MaxScroll().y, 20 * 30 + 19 * 8 - 100.0f, 1e-3f);
    float top0 = items[0]->Bounds().y;
    f.ctx.OnMouseWheel({0.0f, -1.0f}, sv->Bounds().Center());
    f.Settle(1.5f);
    CHECK_NEAR(sv->ScrollOffset().y, sv->wheelStep, 0.05f);
    CHECK_NEAR(items[0]->Bounds().y, top0 - sv->wheelStep, 0.3f);
    for (int i = 0; i < 40; ++i) f.ctx.OnMouseWheel({0.0f, -1.0f}, sv->Bounds().Center());
    f.Settle(1.5f);
    CHECK_NEAR(sv->ScrollOffset().y, sv->MaxScroll().y, 0.05f);
    // Items scrolled above the viewport overlap the "above" button but are clipped away.
    CHECK(f.ctx.HitTest(above->Bounds().Center()) == above);
    // Keyboard focus inside scrolls the item into view.
    sv->ScrollTo({0.0f, 0.0f}, false);
    f.Frame();
    f.ctx.SetFocus(items[15], true);
    f.Settle(1.5f);
    Rect vis = sv->ContentRect();
    CHECK(items[15]->Bounds().y >= vis.y - 0.5f && items[15]->Bounds().Bottom() <= vis.Bottom() + 0.5f);
}

TEST(Widgets_TogglesTabsWindows) {
    Fixture f({600.0f, 400.0f});
    auto* cb = f.root->Add<Checkbox>("check");
    auto* tg = f.root->Add<Toggle>("toggle");
    int cbChanges = 0;
    bool tgOn = false;
    cb->onChange = [&](bool) { ++cbChanges; };
    tg->onChange = [&](bool on) { tgOn = on; };
    auto* tabs = f.root->Add<Tabs>();
    Widget* p0 = tabs->AddTab("One");
    Widget* p1 = tabs->AddTab("Two");
    Widget* p2 = tabs->AddTab("Three");
    p0->Add<Label>("page 0");
    p1->Add<Label>("page 1");
    p2->Add<Label>("page 2");
    f.Settle(0.5f);
    f.Click(cb->Bounds().Center());
    CHECK(cb->IsChecked() && cbChanges == 1);
    f.Key(Key::Space);
    CHECK(!cb->IsChecked() && cbChanges == 2);
    f.Click(tg->Bounds().Center());
    CHECK(tg->IsOn() && tgOn);

    CHECK(tabs->Selected() == 0 && p0->visible && !p1->visible);
    // Header buttons are the children of the tabs' first internal child.
    Widget* header = tabs->Child(0);
    f.Click(header->Child(2)->Bounds().Center());
    CHECK(tabs->Selected() == 2);
    f.Settle(1.0f);
    CHECK(!p0->visible && p2->visible);
    CHECK(f.ctx.Focused() == header);
    f.Key(Key::Left);
    CHECK(tabs->Selected() == 1);

    // Windows: z-order on click, drag by the title bar, close button.
    auto* w1 = f.root->Add<Window>("W1", Vec2{20.0f, 20.0f}, Vec2{200.0f, 150.0f});
    auto* w2 = f.root->Add<Window>("W2", Vec2{60.0f, 60.0f}, Vec2{200.0f, 150.0f});
    bool closed = false;
    w1->onClose = [&] { closed = true; };
    f.Settle(1.0f);
    CHECK(w2->IsFrontmost() && !w1->IsFrontmost());
    f.Click({30.0f, 30.0f});
    CHECK(w1->IsFrontmost());
    f.Down({30.0f, 30.0f});
    f.Move({130.0f, 80.0f});
    f.Up({130.0f, 80.0f});
    CHECK(w1->layout.position == Vec2(120.0f, 70.0f));
    f.Settle(0.5f);
    Rect title = w1->Bounds();
    Vec2 closeBtn{title.Right() - Window::kTitleHeight * 0.5f - 2.0f, title.y + Window::kTitleHeight * 0.5f};
    f.Click(closeBtn);
    CHECK(!w1->IsOpen());
    f.Settle(1.0f);
    CHECK(closed && !w1->visible);
}

TEST(Redraw_IdleAndContinuous) {
    Fixture f;
    auto* b = f.root->Add<Button>("idle");
    b->tooltip = "tip";
    f.Settle(3.0f);
    CHECK(!f.ctx.NeedsRedraw());
    f.Move(b->Bounds().Center());
    CHECK(f.ctx.NeedsRedraw());
    f.Settle(0.3f);
    // Tooltip pending: a timed wake-up, not a busy loop.
    CHECK(f.ctx.TimeUntilNextRedraw() > 0.0);
    f.Settle(1.5f);
    Widget* tip = nullptr;
    for (auto& c : f.ctx.Overlay()->Children())
        if (auto* t = WidgetCast<Tooltip>(c.get())) tip = t;
    CHECK(tip && tip->visible && static_cast<Tooltip*>(tip)->Text() == "tip");
    CHECK(!f.ctx.NeedsRedraw());
    f.Move({390.0f, 290.0f});
    f.Settle(1.0f);
    CHECK(tip && !tip->visible);
    CHECK(!f.ctx.NeedsRedraw());

    // A spinner keeps frames coming only while it is visible.
    auto* sp = f.root->Add<Spinner>();
    f.Settle(0.5f);
    CHECK(f.ctx.NeedsRedraw());
    sp->visible = false;
    f.Frame();
    f.Frame();
    CHECK(!f.ctx.NeedsRedraw());

    // Theme switch animates colors.
    f.root->Add<Label>("themed");
    f.Settle(0.5f);
    f.ctx.SetTheme(Theme::Light());
    f.Frame();
    CHECK(f.ctx.NeedsRedraw());
    f.Settle(1.0f);
    CHECK(!f.ctx.NeedsRedraw());
}

TEST(Tooltip_SuppressedAfterClick) {
    Fixture f;
    auto* b = f.root->Add<Button>("click");
    b->tooltip = "tip";
    f.Settle(0.5f);
    // Move and click within the same frame: the click must keep the tooltip away.
    f.Click(b->Bounds().Center());
    f.Settle(1.5f);
    for (auto& c : f.ctx.Overlay()->Children())
        if (auto* t = WidgetCast<Tooltip>(c.get())) CHECK(!t->IsShown() && !t->visible);
    // Leaving and coming back shows it again.
    f.Move({390.0f, 290.0f});
    f.Frame();
    f.Move(b->Bounds().Center());
    f.Settle(1.5f);
    bool shown = false;
    for (auto& c : f.ctx.Overlay()->Children())
        if (auto* t = WidgetCast<Tooltip>(c.get())) shown = t->IsShown();
    CHECK(shown);
}

TEST(Tooltip_ComboInsideTabsScroll) {
    Fixture f({800.0f, 600.0f});
    auto* tabs = f.root->Add<Tabs>();
    tabs->layout.height = Length::Fill();
    Widget* page = tabs->AddTab("A");
    auto* sv = page->Add<ScrollView>();
    sv->layout.height = Length::Fill();
    auto* card = sv->Add<Panel>(Panel::Variant::Card);
    auto* combo = card->Add<ComboBox>(std::vector<std::string>{"x", "y"});
    combo->tooltip = "tip";
    f.Settle(1.0f);
    Vec2 p = combo->Bounds().Center();
    f.Move(p);
    f.Frame();
    f.Frame();
    f.Down(p);
    f.Frame();
    f.Up(p);
    f.ctx.OnMouseLeave();  // what Win32 sends after ReleaseCapture
    f.Frame();
    f.Move(p);
    f.Settle(1.5f);
    CHECK(combo->IsOpen());
    for (auto& c : f.ctx.Overlay()->Children())
        if (auto* t = WidgetCast<Tooltip>(c.get())) {
            CHECK(!t->IsShown());
            if (t->IsShown()) std::printf("  tooltip shown: %s\n", t->Text().c_str());
        }
}

// Builds one of everything.
// ===========================================================================
// Widgets of issue #14
// ===========================================================================
static MenuPopup* TopMenu(Fixture& f) {
    MenuPopup* top = nullptr;
    for (auto& c : f.ctx.Overlay()->Children())
        if (auto* m = WidgetCast<MenuPopup>(c.get()); m && m->IsOpen() && !m->IsRemoved()) top = m;
    return top;
}

TEST(Menu_BarKeyboardAndContext) {
    Fixture f({600.0f, 400.0f});
    auto* bar = f.root->Add<MenuBar>();
    int opened = 0, saved = 0;
    bool wrap = false;
    Menu& file = bar->AddMenu("File");
    file.Add("Open", [&] { ++opened; }, "Ctrl+O");
    file.AddSeparator();
    file.Add("Save", [&] { ++saved; }, "Ctrl+S");
    Menu& recent = file.AddSubmenu("Recent");
    recent.Add("a.txt", [&] { opened += 10; });
    Menu& view = bar->AddMenu("View");
    view.AddCheck("Word wrap", false, [&](bool on) { wrap = on; });
    f.Frame();

    // Mouse: click a title, click an item.
    f.Click(bar->LocalToScreen().Apply(bar->TitleRect(0).Center()));
    f.Settle(0.4f);
    MenuPopup* m = TopMenu(f);
    CHECK(m != nullptr && bar->OpenIndex() == 0);
    if (m) {
        f.Click(m->ScreenBounds().Pos() + m->ItemRect(0).Center() - m->Bounds().Pos());
        CHECK(opened == 1);
        CHECK(!m->IsOpen());
    }
    f.Settle(0.5f);
    CHECK(TopMenu(f) == nullptr);

    // Keyboard: focus the bar, Down opens; Down skips the separator; Enter activates.
    bar->Focus();
    f.Key(Key::Down);
    m = TopMenu(f);
    CHECK(m != nullptr && f.ctx.Focused() == m);
    if (m) {
        CHECK(m->Highlighted() == 0);
        f.Key(Key::Down);
        CHECK(m->Highlighted() == 2);  // "Save" (separator skipped)
        f.Key(Key::Down);
        CHECK(m->Highlighted() == 3);  // "Recent"
        f.Key(Key::Right);             // opens the submenu and focuses it
        MenuPopup* sub = m->OpenSubmenu();
        CHECK(sub != nullptr && f.ctx.Focused() == sub);
        f.Key(Key::Left);              // back to the parent
        CHECK(f.ctx.Focused() == m);
        f.Key(Key::Right);
        f.Key(Key::Enter);             // activates "a.txt", closes the whole chain
        CHECK(opened == 11);
        CHECK(!m->IsOpen());
    }
    f.Settle(0.5f);
    // Right on a plain item switches to the next bar menu; check items toggle.
    bar->Focus();
    f.Key(Key::Enter);
    f.Key(Key::Right);
    m = TopMenu(f);
    CHECK(bar->OpenIndex() == 1);
    f.Key(Key::Enter);
    CHECK(wrap);
    CHECK(view.items[0].checked);
    f.Key(Key::Escape);
    f.Settle(0.5f);

    // Context menu: right click on a widget with contextMenu, Escape closes, Shift+F10 opens it too.
    auto* target = f.root->Add<Button>("target");
    auto ctxMenu = std::make_shared<Menu>();
    int renamed = 0;
    ctxMenu->Add("Rename", [&] { ++renamed; });
    target->contextMenu = ctxMenu;
    f.Frame();
    Vec2 p = target->Bounds().Center();
    f.ctx.OnMouseButton(MouseButton::Right, true, p, {});
    f.ctx.OnMouseButton(MouseButton::Right, false, p, {});
    m = TopMenu(f);
    CHECK(m != nullptr && m->GetMenu() == ctxMenu.get());
    f.Key(Key::Escape);
    CHECK(TopMenu(f) == nullptr);
    f.Settle(0.5f);
    target->Focus();
    KeyMods shift = Shift();
    f.Key(Key::F10, shift);
    m = TopMenu(f);
    CHECK(m != nullptr);
    f.Key(Key::Down);
    f.Key(Key::Enter);
    CHECK(renamed == 1);
    f.Settle(0.5f);
    // Closed menu popups remove themselves from the overlay.
    int menus = 0;
    for (auto& c : f.ctx.Overlay()->Children())
        if (WidgetCast<MenuPopup>(c.get()) && !c->IsRemoved()) ++menus;
    CHECK(menus == 0);
}

TEST(RadioGroup_SelectionAndArrows) {
    Fixture f;
    auto* g = f.root->Add<RadioGroup>();
    int changes = 0, last = -2;
    g->onChange = [&](int i) { ++changes; last = i; };
    auto* a = g->AddOption("A");
    auto* b = g->AddOption("B");
    auto* c = g->AddOption("C");
    f.Frame();
    CHECK(g->Selected() == -1 && !a->IsChecked());
    f.Click(b->Bounds().Center());
    CHECK(g->Selected() == 1 && b->IsChecked() && !a->IsChecked());
    CHECK(changes == 1 && last == 1);
    CHECK(f.ctx.Focused() == b);
    f.Key(Key::Down);
    CHECK(g->Selected() == 2 && f.ctx.Focused() == c);
    f.Key(Key::Down);  // wraps
    CHECK(g->Selected() == 0 && f.ctx.Focused() == a);
    b->enabled = false;
    f.Key(Key::Down);  // skips the disabled option
    CHECK(g->Selected() == 2);
    f.Key(Key::Up);
    CHECK(g->Selected() == 0);
    g->SetSelected(2, false);
    CHECK(c->IsChecked() && changes == 5);  // notify = false: no callback
    CHECK(c->IndexInGroup() == 2 && c->Group() == g);
    f.Settle(0.5f);
}

TEST(NumberBox_StepDragTypeClamp) {
    Fixture f;
    auto* n = f.root->Add<NumberBox>(5.0, 0.0, 10.0, 0.5);
    double last = -1.0;
    n->onChange = [&](double v) { last = v; };
    f.Frame();
    CHECK(n->Editor()->Text() == "5.0");
    // Spin buttons (top half = up), clamped at the maximum.
    Rect b = n->Bounds();
    f.Click({b.Right() - 8.0f, b.y + b.h * 0.25f});
    CHECK(n->Value() == 5.5 && last == 5.5);
    f.Click({b.Right() - 8.0f, b.y + b.h * 0.75f});
    CHECK(n->Value() == 5.0);
    n->SetValue(42.0);
    CHECK(n->Value() == 10.0);
    // Drag: 4 px per step to the left.
    n->SetValue(5.0);
    f.Down({b.x + 30.0f, b.Center().y});
    f.Move({b.x + 30.0f - 16.0f, b.Center().y});
    CHECK(n->IsDragging());
    CHECK_NEAR(n->Value(), 3.0, 1e-9);
    f.Up({b.x + 14.0f, b.Center().y});
    CHECK(!n->IsEditing());
    // Click without dragging edits; typing + Enter commits; invalid text reverts.
    f.Click({b.x + 30.0f, b.Center().y});
    CHECK(n->IsEditing());
    f.Type("7.25");
    f.Key(Key::Enter);
    CHECK(n->Value() == 7.25);
    CHECK(n->Editor()->Text() == "7.3" || n->Editor()->Text() == "7.2");  // formatted with step precision
    f.Key(Key::A, Ctrl());
    f.Type("abc");
    f.Key(Key::Enter);
    CHECK(n->Value() == 7.25);
    // Keyboard steps while editing (Up / Down are not used by the single-line editor).
    f.Key(Key::Up);
    CHECK(n->Value() == 7.75);
    f.Key(Key::PageDown);
    CHECK(n->Value() == 2.75);
    // Snapping and the leaving-the-field commit.
    n->snap = true;
    n->SetValue(3.1);
    CHECK(n->Value() == 3.0);
    f.Key(Key::A, Ctrl());
    f.Type("4");
    f.ctx.SetFocus(nullptr);
    f.Frame();
    CHECK(n->Value() == 4.0);
    CHECK(n->Editor()->Text() == "4.0");
}

TEST(ColorPicker_HsvHexKeyboard) {
    Fixture f({400.0f, 500.0f});
    auto* p = f.root->Add<ColorPicker>(Color::Hex(0xFF0000u));
    Color last;
    int changes = 0;
    p->onChange = [&](Color c) { last = c; ++changes; };
    f.Frame();
    HSV h = p->GetHSV();
    CHECK_NEAR(h.h, 0.0f, 0.5f);
    CHECK_NEAR(h.s, 1.0f, 1e-3f);
    CHECK_NEAR(h.v, 1.0f, 1e-3f);
    // Clicking the bottom-left corner of the square: black (hue kept).
    Rect sv = p->SVRect();
    f.Click({sv.x + 0.5f, sv.Bottom() - 0.5f});
    CHECK(changes == 1);
    CHECK(last.r < 0.02f && last.g < 0.02f && last.b < 0.02f);
    // Hue bar middle = cyan-ish hue 180.
    Rect hue = p->HueRect();
    p->SetColor(Colors::White, false);
    f.Click({hue.x + hue.w * 0.5f, hue.Center().y});
    CHECK_NEAR(p->GetHSV().h, 180.0f, 3.0f);
    // Alpha bar.
    Rect alpha = p->AlphaRect();
    f.Click({alpha.x + alpha.w * 0.25f, alpha.Center().y});
    CHECK_NEAR(p->GetColor().a, 0.25f, 0.02f);
    // Hex field: typing a color and Enter.
    TextBox* hex = nullptr;
    for (auto& c : p->Children())
        if (auto* tb = WidgetCast<TextBox>(c.get())) hex = tb;
    CHECK(hex != nullptr);
    if (hex) {
        hex->Focus();
        hex->SelectAll();
        f.Type("#336699");
        f.Key(Key::Enter);
        CHECK(p->GetColor().ToHexString() == "#336699");
        hex->SelectAll();
        f.Type("zz");
        f.Key(Key::Enter);  // invalid: reverts
        CHECK(p->GetColor().ToHexString() == "#336699");
        CHECK(hex->Text() == "#336699");
    }
    // Keyboard on the picker itself.
    p->Focus();
    HSV before = p->GetHSV();
    f.Key(Key::Right);
    CHECK(p->GetHSV().s > before.s);
    f.Key(Key::Down);
    CHECK(p->GetHSV().v < before.v);
    f.Key(Key::Right, Ctrl());
    CHECK(p->GetHSV().h > before.h);
    f.Settle(0.5f);
}

TEST(ColorFormat_FormatAndParse) {
    const Color c = Color::Hex(0x915151u);
    CHECK(FormatColor(c, ColorFormat::Hex) == "#915151");
    CHECK(FormatColor(c, ColorFormat::Rgb) == "145, 81, 81");
    CHECK(FormatColor(c, ColorFormat::Rgb, true, true) == "rgb(145 81 81)");
    CHECK(FormatColor(c, ColorFormat::Hsl, true, true) == "hsl(0 28% 44%)");
    CHECK(FormatColor(c, ColorFormat::Hsv) == "0, 44%, 57%");
    CHECK(FormatColor(c.WithAlpha(0.5f), ColorFormat::Hex) == "#91515180");
    CHECK(FormatColor(c.WithAlpha(0.5f), ColorFormat::Rgb, true, true) == "rgb(145 81 81 / 50%)");
    CHECK(FormatColor(c.WithAlpha(0.5f), ColorFormat::Rgb, false) == "145, 81, 81");
    CHECK(FormatColor(c, ColorFormat::Oklch, true, true).rfind("oklch(", 0) == 0);

    // Every format reads back what it writes, up to its display precision: whole percents / degrees are
    // within 2 / 255; OKLCH (3 decimals of chroma) within 4 for saturated colors near the gamut edge.
    for (Color sample : {c, Color::Hex(0x3B6FF5u), Color::Hex(0x10E080u).WithAlpha(0.75f), Colors::White, Colors::Black}) {
        for (int i = 0; i < int(ColorFormat::Count); ++i) {
            for (bool css : {false, true}) {
                const ColorFormat fmt = ColorFormat(i);
                const int tol = fmt == ColorFormat::Oklch ? 4 : 2;
                Color back;
                const std::string s = FormatColor(sample, fmt, true, css);
                CHECK(ParseColor(s, back, fmt));
                const RGBA8 a = sample.ToRGBA8(), b = back.ToRGBA8();
                CHECK(std::abs(a.r - b.r) <= tol && std::abs(a.g - b.g) <= tol && std::abs(a.b - b.b) <= tol &&
                      std::abs(a.a - b.a) <= 2);
            }
        }
    }

    Color out;
    CHECK(ParseColor("rgba(255, 0, 0, 0.5)", out) && out.ToRGBA8().r == 255 && out.ToRGBA8().a == 128);
    CHECK(ParseColor("HSL(120deg 100% 50%)", out) && out.ToHexString() == "#00ff00");
    CHECK(ParseColor("  #ABC ", out) && out.ToHexString() == "#aabbcc");
    CHECK(ParseColor("336699", out, ColorFormat::Hex) && out.ToHexString() == "#336699");
    CHECK(ParseColor("0 0 255", out, ColorFormat::Hex) && out.ToHexString() == "#0000ff");  // bare list in HEX: RGB
    CHECK(ParseColor("240, 100%, 100%", out, ColorFormat::Hsv) && out.ToHexString() == "#0000ff");
    CHECK(!ParseColor("336699", out, ColorFormat::Rgb));
    CHECK(!ParseColor("#12345", out));
    CHECK(!ParseColor("rgb(1, 2)", out));
    CHECK(!ParseColor("cmyk(1 2 3 4)", out));
    CHECK(!ParseColor("1, 2, 3, 4, 5", out, ColorFormat::Rgb));
    CHECK(!ParseColor("red", out));
    CHECK(!ParseColor("rgb(nan 0 0)", out));
    CHECK(!ParseColor("hsl(inf 50% 50%)", out));
    CHECK(!ParseColor("rgb(255 0 0 / -inf)", out));
}

TEST(ColorPicker_FormatsMenuClipboardEyedropper) {
    Fixture f({500.0f, 520.0f});
    auto* p = f.root->Add<ColorPicker>(Color::Hex(0x915151u));
    int changes = 0;
    p->onChange = [&](Color) { ++changes; };
    f.Frame();
    TextBox* field = nullptr;
    Button* eyedropper = nullptr;
    for (auto& c : p->Children()) {
        if (auto* tb = WidgetCast<TextBox>(c.get())) field = tb;
        if (auto* b = WidgetCast<Button>(c.get())) eyedropper = b;
    }
    CHECK(field && eyedropper);
    if (!field || !eyedropper) return;
    CHECK(!eyedropper->visible);  // the platform has no eyedropper

    // Format switch: the field follows, and accepts any format.
    p->SetFormat(ColorFormat::Rgb);
    CHECK(field->Text() == "145, 81, 81");
    field->Focus();
    field->SelectAll();
    f.Type("hsl(240 100% 50%)");
    f.Key(Key::Enter);
    CHECK(p->GetColor().ToHexString() == "#0000ff");
    CHECK(field->Text() == "0, 0, 255");

    // Ctrl+C / Ctrl+V on the picker: CSS text in the current format.
    p->Focus();
    f.Key(Key::C, Ctrl());
    CHECK(f.platform.clipboard == "rgb(0 0 255)");
    f.platform.clipboard = "#00ff00";
    f.Key(Key::V, Ctrl());
    CHECK(p->GetColor().ToHexString() == "#00ff00");

    // Right click: copy in any format, paste.
    f.ctx.OnMouseButton(MouseButton::Right, true, p->SVRect().Center(), {}, 1);
    f.ctx.OnMouseButton(MouseButton::Right, false, p->SVRect().Center(), {}, 1);
    f.Frame();
    MenuPopup* menu = TopMenu(f);
    CHECK(menu != nullptr);
    if (menu) {
        Menu* m = menu->GetMenu();
        CHECK(m->items[0].text == "Copy HEX" && m->items[0].shortcut == "#00ff00");
        CHECK(m->items[2].shortcut == "hsl(120 100% 50%)");
        bool hasPick = false;
        for (const auto& item : m->items) hasPick |= item.text == "Pick from screen";
        CHECK(!hasPick);
        menu->Activate(4);  // Copy OKLCH
        CHECK(f.platform.clipboard.rfind("oklch(", 0) == 0);
        f.Frame();
    }

    // Eyedropper: the picked color keeps the current alpha.
    f.platform.canPick = true;
    p->SetColor(Color::Hex(0x000000u).WithAlpha(0.5f));
    f.Frame();
    CHECK(eyedropper->visible);
    f.Click(eyedropper->Bounds().Center());
    CHECK(static_cast<bool>(f.platform.pick));
    const int before = changes;
    f.platform.pick(Color::Hex(0xFF8000u));
    CHECK(p->GetColor().ToHexString(true) == "#ff800080");
    CHECK(changes == before + 1);
    // Cancelled pick: nothing changes. A pick finishing after the picker is gone does nothing.
    f.Click(eyedropper->Bounds().Center());
    f.platform.pick(std::nullopt);
    CHECK(p->GetColor().ToHexString(true) == "#ff800080");
    f.Click(eyedropper->Bounds().Center());
    auto late = std::move(f.platform.pick);
    p->Remove();
    f.Frame();
    late(Colors::Red);
}

TEST(VirtualList_LargeCountScrollKeys) {
    Fixture f({400.0f, 400.0f});
    auto* list = f.root->Add<VirtualList>();
    list->itemCount = 1000000;
    list->itemHeight = 20.0f;
    list->layout.height = 200;
    int activated = -1;
    std::vector<size_t> painted;
    list->itemText = [](size_t i) { return "Item " + std::to_string(i); };
    list->onPaintItem = [&](DrawList&, size_t i, const Rect&, const RowState&) { painted.push_back(i); };
    list->onActivate = [&](int i) { activated = i; };
    f.Frame();
    // Only the visible rows are painted (about 200 / 20 + 1).
    CHECK(painted.size() <= 12 && !painted.empty());
    CHECK(list->VisibleRowCount() <= 12);
    list->Focus();
    f.Key(Key::End);
    CHECK(list->Selected() == 999999);
    f.Settle(1.0f);
    CHECK_NEAR(list->ScrollOffset(), list->MaxScroll(), 8.0f);  // float precision at 2e7 DIPs
    painted.clear();
    f.Frame();
    CHECK(!painted.empty() && painted.back() == 999999);
    f.Key(Key::Home);
    f.Key(Key::Down);
    f.Key(Key::Down);
    CHECK(list->Selected() == 2);
    f.Key(Key::PageDown);
    CHECK(list->Selected() > 2 && list->Selected() < 20);
    f.Key(Key::Enter);
    CHECK(activated == list->Selected());
    // Mouse: click selects, double click activates, wheel scrolls.
    f.Settle(1.0f);
    Rect r0 = list->RowRect(list->FirstVisibleRow() + 1);
    f.Click(r0.Center());
    CHECK(list->Selected() == int(list->FirstVisibleRow() + 1));
    f.Click(r0.Center(), 2);
    CHECK(activated == list->Selected());
    double before = list->ScrollOffset();
    f.ctx.OnMouseWheel({0.0f, -2.0f}, r0.Center());
    f.Settle(1.0f);
    CHECK(list->ScrollOffset() > before);
}

TEST(TextBox_HistoryLimitsAndSelection) {
    TextBox b;
    for (int i = 0; i < 5; ++i) b.InsertText("a");
    b.undoLimit = 2;
    b.InsertText("b");
    b.Undo();
    b.Undo();
    b.Undo();
    CHECK(b.Text() == "aaaa" && !b.CanUndo());
    b.Redo();
    b.InsertText("x");
    CHECK(!b.CanRedo() && b.Text() == "aaaaax");
    b.undoLimit = 0;
    b.Undo();
    CHECK(!b.CanUndo() && !b.CanRedo());
    b.undoLimit = 20;
    b.undoByteLimit = 6;
    b.SetText("abc");
    b.InsertText("d");
    b.InsertText("e");
    b.Undo();
    CHECK(b.Text() == "abcd" && !b.CanUndo());
    b.Redo();
    CHECK(b.Text() == "abcde");
    b.SetText("abcdefg");
    b.InsertText("h");
    CHECK(!b.CanUndo());
    b.SetText("\xC3\xA9");
    b.SelectAll();
    b.InsertText("x");
    b.Undo();
    CHECK(b.SelectedText() == "\xC3\xA9");
    b.Redo();
    CHECK(b.Text() == "x" && !b.HasSelection());
}

TEST(TextBox_UnwrappedWidths) {
    Fixture f({150, 160});
    auto* b = f.root->Add<TextBox>();
    b->multiline = true;
    b->wrap = false;
    b->layout.width = 100;
    f.Frame();
    b->Focus();
    b->SetText("\n\nabc" + std::string(80, ' '));
    f.Settle();
    CHECK(b->LineCount() == 3 && b->ScrollOffset().x > 0);
    b->SetText("ok\n");
    f.Settle();
    CHECK(b->LineCount() == 2 && b->ScrollOffset().x < 0.1f);
}

TEST(TreeView_BulkSelectionAndCachedRows) {
    Fixture f;
    auto* t = f.root->Add<TreeView>();
    TreeNode* p = t->AddNode("p");
    TreeNode* q = p->Add("q");
    TreeNode* leaf = q->Add("leaf");
    t->SelectNode(leaf, false);
    for (int i = 0; i < 500; ++i) CHECK(t->NodeAt(2) == leaf);
    TreeNode* later = q->Add("later");
    CHECK(t->RowCount() == 4 && t->NodeAt(3) == later);
    int changes = 0;
    t->onNodeSelect = [&](TreeNode* n) {
        ++changes;
        CHECK(n == p && t->Selected() == 0 && t->RowCount() == 1);
    };
    t->ExpandAll(false);
    t->ExpandAll(false);
    t->ExpandAll(true);
    CHECK(t->SelectedNode() == p && changes == 1);
    t->SelectNode(later, false);
    q->Clear();
    CHECK(t->NodeAt(2) == nullptr && t->SelectedNode() == nullptr);
    t->ExpandAll(false);
    CHECK(changes == 1 && t->Selected() == -1);
}

TEST(Table_NumericKeysAndCustomOrder) {
    Table t;
    t.AddColumn("number").Numeric();
    t.rows = {{"nan"}, {"2"}, {"12px"}, {"-5"}, {"2.0 "}, {}, {"inf"}, {"0"}};
    for (bool ascending : {true, false}) {
        t.SortBy(0, ascending);
        const size_t up[] = {3, 7, 1, 4, 0, 2, 5, 6};
        const size_t down[] = {1, 4, 7, 3, 0, 2, 5, 6};
        for (size_t i = 0; i < t.rows.size(); ++i) CHECK(t.DataRow(i) == (ascending ? up[i] : down[i]));
    }
    t.compare = [](size_t a, size_t b, int) { return a < b; };
    t.SortBy(0, false);
    CHECK(t.DataRow(0) == 7 && t.DataRow(7) == 0);
}

TEST(VirtualList_ShortThumbTrack) {
    struct SmallTable : Table { using VirtualList::ThumbRect; };
    Fixture f;
    auto* t = f.root->Add<SmallTable>();
    t->rows.resize(50);
    for (float height : {0.0f, 18.0f, 24.0f, 25.0f}) {
        t->layout.height = height + t->headerHeight + 4.0f;
        t->Invalidate();
        f.Frame();
        CHECK_NEAR(t->RowsArea().h, height, 0.01f);
        CHECK(t->ThumbRect().IsEmpty() == (height <= 24.0f));
    }
}

TEST(DockSpace_UnattachedAndNested) {
    DockSpace dock;
    auto* a = dock.AddPanel("A");
    auto* b = dock.AddPanel("B");
    auto* c = dock.AddPanel("C");
    CHECK(dock.Dock(b, a, DockSpace::Side::Left));
    CHECK(dock.Dock(c, b, DockSpace::Side::Top));
    dock.Arrange({0, 0, 500, 300});
    CHECK(c->Bounds().Bottom() < b->Bounds().y && b->Bounds().Right() < a->Bounds().x);
    CHECK(dock.Dock(c, a, DockSpace::Side::Center));
    dock.Arrange({0, 0, 500, 300});
    CHECK(!a->visible && b->visible && c->visible);
    CHECK(dock.Activate(a));
    CHECK(a->visible && !c->visible);
    a->Remove();
    CHECK(c->visible);
    dock.Arrange({0, 0, 4, 3});
    CHECK(b->Bounds().w >= 0 && c->Bounds().h >= 0);
    dock.ClearChildren();
    CHECK(dock.ChildCount() == 0);
}

TEST(DockSpace_PanelsAndDividers) {
    Fixture f({600, 400});
    auto* dock = f.root->Add<DockSpace>();
    dock->layout.height = 360;
    auto* a = dock->AddPanel("Editor");
    auto* input = a->Add<TextBox>();
    input->SetText("persistent");
    auto* b = dock->AddPanel("Toolbox");
    auto* c = dock->AddPanel("Notes");
    f.Frame();
    CHECK(a->visible && !b->visible && !c->visible);
    CHECK(!dock->Dock(a, a, DockSpace::Side::Top));
    CHECK(!dock->Dock(input, b, DockSpace::Side::Left));
    f.Click(dock->TabRect(b).Center());
    f.Frame();
    CHECK(b->visible && !a->visible);
    const Rect initial = dock->ContentRect();
    const Vec2 right{initial.Right() - 10, initial.Center().y};
    f.Down(dock->TabRect(b).Center());
    f.Move(right);
    f.Frame();
    f.Key(Key::Escape);
    f.Up(right);
    f.Frame();
    CHECK(!a->visible && b->visible);
    f.Down(dock->TabRect(b).Center());
    f.Move(right);
    f.Up(right);
    f.Frame();
    CHECK(a->visible && b->visible && a->Bounds().Right() < b->Bounds().x);
    const float oldWidth = a->Bounds().w;
    Vec2 grip{a->Bounds().Right() + 3, initial.Center().y};
    f.Down(grip);
    f.Move(grip + Vec2{50, 0});
    f.Up(grip + Vec2{50, 0});
    f.Frame();
    CHECK_NEAR(a->Bounds().w, oldWidth + 50, 0.1f);
    CHECK(dock->Dock(c, b, DockSpace::Side::Bottom, 0.4f));
    f.Frame();
    CHECK(c->Bounds().y > b->Bounds().Bottom() && a->Bounds().h > b->Bounds().h);
    f.Down(dock->TabRect(c).Center());
    f.Move(a->Bounds().Center());
    f.Up(a->Bounds().Center());
    f.Frame();
    CHECK(!a->visible && c->visible && b->visible);
    CHECK_NEAR(c->Bounds().h, b->Bounds().h, 0.01f);
    c->Remove();
    f.Frame();
    CHECK(a->visible && input->Text() == "persistent");
    b->Remove();
    f.Frame();
    CHECK_NEAR(a->Bounds().w, initial.w, 0.01f);
    dock->ClearChildren();
    f.Frame();
    auto* replacement = dock->AddPanel("New");
    f.Frame();
    CHECK(replacement->visible && !dock->TabRect(replacement).IsEmpty());
}

TEST(Table_FirstSortPreservesSelection) {
    Fixture f;
    for (bool ascending : {false, true}) {
        auto* t = f.root->Add<Table>();
        t->AddColumn("Name");
        t->rows = {{"b"}, {"a"}};
        t->SetSelected(0, false);
        t->SortBy(0, ascending);
        CHECK(t->Selected() == (ascending ? 1 : 0));
        CHECK(t->DataRow(size_t(t->Selected())) == 0);
        f.Frame();
        t->SortBy(0, !ascending);
        CHECK(t->DataRow(size_t(t->Selected())) == 0);
        t->rows.clear();
        t->Refresh();
        CHECK(t->Selected() == -1);
    }
}

TEST(Table_SortResize) {
    Fixture f({500.0f, 400.0f});
    auto* t = f.root->Add<Table>();
    t->AddColumn("Name", 150);
    t->AddColumn("Size", 80).Numeric();
    t->rows = {{"b.txt", "300"}, {"a.txt", "1200"}, {"c.txt", "45"}};
    t->layout.height = 200;
    f.Frame();
    CHECK(t->RowCount() == 3);
    CHECK(t->RowData(0)[0] == "b.txt");  // data order
    // Click the "Name" header: ascending, again: descending.
    Rect c = t->ContentRect();
    Vec2 nameHeader{c.x + 40.0f, c.y + t->headerHeight * 0.5f};
    f.Click(nameHeader);
    CHECK(t->SortColumn() == 0 && t->SortAscending());
    CHECK(t->RowData(0)[0] == "a.txt" && t->RowData(2)[0] == "c.txt");
    f.Click(nameHeader);
    CHECK(!t->SortAscending() && t->RowData(0)[0] == "c.txt");
    // Numeric sort (not lexicographic) and the selection follows its data row.
    t->SetSelected(0);  // c.txt
    t->SortBy(1, true);
    CHECK(t->RowData(0)[1] == "45" && t->RowData(2)[1] == "1200");
    CHECK(t->Selected() >= 0 && t->RowData(size_t(t->Selected()))[0] == "c.txt");
    // Ctrl+1 sorts by the first column from the keyboard.
    t->Focus();
    f.Key(Key::Num1, Ctrl());
    CHECK(t->SortColumn() == 0);
    // Drag the separator after "Name" to resize it; min width is respected.
    Vec2 sep{c.x + 150.0f, c.y + t->headerHeight * 0.5f};
    CHECK(t->SeparatorAt(sep) == 0);
    f.Down(sep);
    f.Move(sep + Vec2{40.0f, 0.0f});
    f.Up(sep + Vec2{40.0f, 0.0f});
    CHECK_NEAR(t->columns[0].width, 190.0f, 0.5f);
    CHECK(t->SortColumn() == 0);  // resizing does not sort
    f.Down(sep + Vec2{40.0f, 0.0f});
    f.Move(sep + Vec2{-400.0f, 0.0f});
    f.Up(sep + Vec2{-400.0f, 0.0f});
    CHECK_NEAR(t->columns[0].width, t->columns[0].minWidth, 0.5f);
    // Rows changed: Refresh keeps the sort.
    t->rows.push_back({"0.txt", "1"});
    t->Refresh();
    CHECK(t->RowData(0)[0] == "0.txt");
}

TEST(TreeView_ExpandCollapseKeys) {
    Fixture f({400.0f, 400.0f});
    auto* tree = f.root->Add<TreeView>();
    tree->layout.height = 300;
    TreeNode* src = tree->AddNode("src");
    TreeNode* ui = src->Add("ui");
    ui->Add("Button.cpp");
    ui->Add("Menu.cpp");
    src->Add("main.cpp");
    tree->AddNode("README.md");
    TreeNode* activated = nullptr;
    tree->onNodeActivate = [&](TreeNode* n) { activated = n; };
    f.Frame();
    CHECK(tree->RowCount() == 2);  // collapsed: src, README.md
    tree->Focus();
    f.Key(Key::Down);
    CHECK(tree->SelectedNode() == src);
    f.Key(Key::Right);  // expand
    f.Frame();
    CHECK(src->IsExpanded() && tree->RowCount() == 4);
    f.Key(Key::Right);  // into the first child
    CHECK(tree->SelectedNode() == ui);
    f.Key(Key::Enter);  // activate toggles
    CHECK(activated == ui && ui->IsExpanded());
    f.Frame();
    CHECK(tree->RowCount() == 6);
    f.Key(Key::Down);
    CHECK(tree->SelectedNode()->text == "Button.cpp");
    CHECK(tree->SelectedNode()->Depth() == 2);
    f.Key(Key::Left);  // leaf: to the parent
    CHECK(tree->SelectedNode() == ui);
    f.Key(Key::Left);  // collapse
    f.Frame();
    CHECK(!ui->IsExpanded() && tree->RowCount() == 4);
    // Collapsing an ancestor of the selection moves the selection to it.
    tree->SelectNode(ui->Children()[1].get());
    CHECK(ui->IsExpanded());  // SelectNode reveals the node
    tree->SetExpanded(src, false);
    CHECK(tree->SelectedNode() == src);
    // Clicking the chevron toggles.
    f.Frame();
    int row = tree->RowOf(src);
    Rect rr = tree->RowRect(size_t(row));
    f.Click({rr.x + 6.0f + 8.0f, rr.Center().y});
    CHECK(src->IsExpanded());
    // Removing the selected node from the model is safe.
    tree->SelectNode(src->Children()[1].get());
    src->Clear();
    f.Frame();
    CHECK(tree->SelectedNode() == nullptr);
    tree->ExpandAll();
    f.Settle(0.5f);
}

TEST(Dialog_ModalFocusTrapEscape) {
    Fixture f({600.0f, 400.0f});
    auto* opener = f.root->Add<Button>("open");
    auto* behind = f.root->Add<Button>("behind");
    int behindClicks = 0, deleted = 0;
    behind->onClick = [&] { ++behindClicks; };
    auto* dlg = f.ctx.Overlay()->Add<Dialog>("Delete?");
    auto* field = dlg->Add<TextBox>("name");
    Button* cancel = dlg->AddButton("Cancel");
    Button* del = dlg->AddButton("Delete", ButtonVariant::Danger, [&] { ++deleted; });
    f.Frame();
    opener->Focus();
    dlg->Show();
    f.Settle(0.5f);
    CHECK(dlg->IsOpen());
    CHECK(f.ctx.Focused() == field);  // first focusable inside
    // Focus trap: Tab cycles inside the dialog only.
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == cancel);
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == del);
    f.Key(Key::Tab);
    CHECK(f.ctx.Focused() == field);
    // The UI behind does not get clicks.
    f.Click(behind->Bounds().Center());
    CHECK(behindClicks == 0);
    CHECK(dlg->IsOpen());
    // Escape closes and returns the focus.
    f.Key(Key::Escape);
    CHECK(!dlg->IsOpen());
    CHECK(f.ctx.Focused() == opener);
    f.Settle(0.5f);
    f.Click(behind->Bounds().Center());
    CHECK(behindClicks == 1);
    // A button closes and runs its action.
    dlg->Show();
    f.Settle(0.5f);
    f.Click(del->ScreenBounds().Center());
    CHECK(deleted == 1 && !dlg->IsOpen());
    f.Settle(0.5f);
}

TEST(Splitter_DragKeysMinimums) {
    Fixture f({600.0f, 300.0f});
    auto* s = f.root->Add<Splitter>(Splitter::Orientation::Horizontal, 0.5f);
    s->layout.height = Length::Fill();
    auto* left = s->Add<Label>("left");
    auto* right = s->Add<Label>("right");
    f.Frame();
    CHECK(left->Parent() == s->First() && right->Parent() == s->Second());
    float total = s->ContentRect().w - s->handleSize;
    CHECK_NEAR(s->First()->Bounds().w, std::round(total * 0.5f), 1.0f);
    // Drag the handle 60 px to the right.
    Vec2 h = s->Handle()->Bounds().Center();
    f.Down(h);
    f.Move(h + Vec2{60.0f, 0.0f});
    f.Up(h + Vec2{60.0f, 0.0f});
    f.Frame();
    CHECK_NEAR(s->First()->Bounds().w, std::round(total * 0.5f) + 60.0f, 1.5f);
    // Minimum sizes.
    f.Down(s->Handle()->Bounds().Center());
    f.Move({5.0f, h.y});
    f.Up({5.0f, h.y});
    f.Frame();
    CHECK_NEAR(s->First()->Bounds().w, s->minFirst, 1.0f);
    // Keyboard: focus the handle; Right moves it (springs to the target).
    s->Handle()->Focus();
    float r = s->Ratio();
    f.Key(Key::Right);
    CHECK(s->Ratio() > r);
    f.Key(Key::End);
    f.Settle(1.0f);
    CHECK_NEAR(s->Second()->Bounds().w, s->minSecond, 1.0f);
    f.Key(Key::Enter);  // back to the initial ratio
    f.Settle(1.0f);
    CHECK_NEAR(s->Ratio(), 0.5f, 1e-3f);
    CHECK_NEAR(s->First()->Bounds().w, std::round(total * 0.5f), 1.0f);
}

static void BuildGallery(Widget* root) {
    auto* tabs = root->Add<Tabs>();
    Widget* page = tabs->AddTab("Widgets");
    tabs->AddTab("Other");
    auto* row = page->Add<Panel>(Panel::Variant::Card);
    row->layout.Row();
    row->Add<Button>("Primary", ButtonVariant::Primary);
    row->Add<Button>("Secondary");
    row->Add<Button>("Ghost", ButtonVariant::Ghost);
    page->Add<Checkbox>("Check", true);
    page->Add<Toggle>("Toggle", true);
    page->Add<Slider>(0.0f, 1.0f, 0.3f);
    page->Add<ProgressBar>(0.6f);
    page->Add<TextBox>("text", "placeholder");
    page->Add<ComboBox>(std::vector<std::string>{"a", "b"});
    page->Add<Separator>();
    auto* sv = page->Add<ScrollView>();
    sv->layout.height = 80;
    for (int i = 0; i < 10; ++i) sv->Add<Label>("row");
    auto* glass = page->Add<Panel>(Panel::Variant::Glass);
    glass->Add<Label>("glass", Label::Role::Title);
    root->Add<Window>("Window", Vec2{200.0f, 40.0f}, Vec2{180.0f, 120.0f})->Add<Label>("inside");
}

// Group opacity: a fading container is one layer; leaves and the opt-out multiply per primitive.
static int CountCmds(const DrawList& dl, DrawCmdType type, float* opacity = nullptr) {
    int n = 0;
    for (const DrawCmd& c : dl.Cmds())
        if (c.type == type) {
            ++n;
            if (opacity) *opacity = c.layer.opacity;
        }
    return n;
}

TEST(Render_GroupOpacity) {
    Fixture f;
    auto* panel = f.root->Add<Panel>(Panel::Variant::Card);
    panel->layout.mode = LayoutMode::Stack;
    panel->layout.width = 200;
    auto* a = panel->Add<Panel>(Panel::Variant::Card);
    a->layout.width = 120;
    a->layout.height = 80;
    auto* b = panel->Add<Panel>(Panel::Variant::Card);
    b->layout.width = 80;
    b->layout.height = 60;
    f.Frame();
    CHECK(CountCmds(f.ctx.Render(), DrawCmdType::PushLayer) == 0);  // opaque: no layers

    panel->opacity = 0.5f;
    f.Frame();
    float layerOpacity = 0.0f;
    const DrawList& dl = f.ctx.Render();
    CHECK(CountCmds(dl, DrawCmdType::PushLayer, &layerOpacity) == 1);
    CHECK(CountCmds(dl, DrawCmdType::PopLayer) == 1);
    CHECK_NEAR(layerOpacity, 0.5f, 1e-4f);
    CHECK(f.ctx.GroupLayerCount() == 1);
    // The layer covers the subtree (plus room for shadows), not the whole viewport.
    for (const DrawCmd& c : dl.Cmds())
        if (c.type == DrawCmdType::PushLayer) CHECK(c.rect.Contains(panel->Bounds().Center()) && c.rect.w < 400.0f);

    // A fading leaf stays on the per-primitive path.
    panel->opacity = 1.0f;
    b->opacity = 0.5f;
    f.Frame();
    CHECK(CountCmds(f.ctx.Render(), DrawCmdType::PushLayer) == 0);

    // Opt-out, and subtrees with backdrop blur (a layer has nothing behind it to blur).
    panel->opacity = 0.5f;
    panel->groupOpacity = false;
    f.Frame();
    CHECK(CountCmds(f.ctx.Render(), DrawCmdType::PushLayer) == 0);
    panel->groupOpacity = true;
    a->variant = Panel::Variant::Glass;
    f.Frame();
    CHECK(CountCmds(f.ctx.Render(), DrawCmdType::PushLayer) == 0);
}

TEST(Render_FullTreeIsBalanced) {
    Fixture f({800.0f, 600.0f});
    BuildGallery(f.root);
    f.Settle(1.0f);
#ifdef IDEX_TEST_STUB_DRAWLIST
    g_stubDrawCalls = 0;
    f.ctx.Render();
    CHECK(g_stubDrawCalls > 30);
    CHECK(StubStackDepth() == 0);  // every Push has its Pop
#endif
    CHECK(!f.ctx.NeedsRedraw());
}

TEST(Frame_SteadyStateAllocatesNothing) {
    Fixture f({800.0f, 600.0f});
    BuildGallery(f.root);
    f.Move({300.0f, 200.0f});
    f.Settle(2.0f);
    long long before = g_allocations.load();
    for (int i = 0; i < 20; ++i) f.Frame();
    long long after = g_allocations.load();
    CHECK(after == before);
    if (after != before) std::printf("  %lld allocations in 20 frames\n", after - before);
}

TEST(SvgIcon_SizeTintAndColorAnimation) {
    Fixture f;
    f.root->layout.align = Align::Start;
    auto img = SvgImage::FromMemory(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 16"><rect width="32" height="16" fill="currentColor"/></svg>)");
    CHECK(img != nullptr);
    if (!img) return;
    auto* icon = f.root->Add<SvgIcon>(img, 20.0f);
    auto* natural = f.root->Add<SvgIcon>(img);
    f.Frame();
    CHECK_NEAR(icon->Bounds().w, 40.0f, 1e-3f);  // width follows the 2:1 aspect ratio
    CHECK_NEAR(icon->Bounds().h, 20.0f, 1e-3f);
    CHECK_NEAR(natural->Bounds().w, 32.0f, 1e-3f);
    CHECK(icon->CurrentColor().ToHex() == f.ctx.GetTheme().text.ToHex());
    CHECK(img->CachedScaleCount() == 2);  // drawn at two scales, tessellated once each

    // A new color animates instead of jumping.
    const Color red(1.0f, 0.0f, 0.0f);
    icon->color = red;
    f.Frame();
    CHECK(icon->CurrentColor().ToHex() != red.ToHex());
    f.Settle();
    CHECK(icon->CurrentColor().ToHex() == red.ToHex());
    CHECK(img->CachedScaleCount() == 2);
}

TEST(Text_SpacingLabelAndTextBox) {
    Fixture f({600.0f, 400.0f});
    // Label: its own spacing wins, otherwise the theme's.
    auto* label = f.root->Add<Label>("one line");
    TextSpacing s;
    s.lineHeight = LineHeight::Px(30.0f);
    label->spacing = s;
    f.Frame();
    CHECK_NEAR(label->DesiredSize().y, 30.0f, 0.01f);
    CHECK(label->ResolvedSpacing() == s);

    Theme theme = f.ctx.GetTheme();
    theme.textSpacing.lineHeight = LineHeight::Percent(200.0f);
    f.ctx.SetTheme(theme);
    auto* themed = f.root->Add<Label>("themed");
    f.Frame();
    CHECK_NEAR(themed->DesiredSize().y, 2.0f * theme.fontSize, 0.01f);  // 200 % of the font size
    CHECK_NEAR(label->DesiredSize().y, 30.0f, 0.01f);                   // unaffected: own spacing

    // TextBox rows take the line height: three lines are three rows of 24, the caret moves by rows.
    auto* tb = f.root->Add<TextBox>();
    tb->multiline = true;
    tb->layout.width = 300;
    tb->visibleLines = 3;
    TextSpacing tbs;
    tbs.lineHeight = LineHeight::Px(24.0f);
    tbs.paragraphSpacing = 50.0f;  // ignored by the editor: uniform rows
    tb->spacing = tbs;
    f.Frame();
    tb->Focus();
    f.Type("a");
    f.Key(Key::Enter);
    f.Type("b");
    f.Key(Key::Enter);
    f.Type("c");
    f.Frame();
    CHECK(tb->LineCount() == 3);
    // Clicks pick rows of 24: y 5 -> row 0, y 29 -> row 1, y 53 -> row 2.
    const Rect area = tb->ContentRect();
    for (int row = 0; row < 3; ++row) {
        f.Click({area.x + 2.0f, area.y + 5.0f + 24.0f * float(row)});
        CHECK(tb->LineOfCaret() == size_t(row));
    }
    CHECK_NEAR(tb->ContentRect().h, 72.0f, 0.5f);  // visibleLines x line height
}

// ===========================================================================
// Drag and drop
// ===========================================================================
namespace {

// Source `a` (left) and target `b` (right) in a row; `b` accepts "card" drags (Ctrl = copy).
struct DragFixture : Fixture {
    Widget* a;
    Widget* b;
    int drops = 0;
    int droppedValue = 0;
    int ends = 0;
    DropEffect endEffect = DropEffect::Copy;
    bool accept = true;

    DragFixture() {
        root->layout.Row().Gap(20.0f);
        a = Box(root, 100, 100);
        b = Box(root, 100, 100);
        a->onDragStart = [](DragData& d) {
            d.type = "card";
            d.value = 7;
            return true;
        };
        a->onDragEnd = [this](const DragData& d, DropEffect e) {
            ++ends;
            endEffect = e;
            CHECK(d.Is("card"));
        };
        b->onDragOver = [this](const DragEvent& e) {
            if (!accept || !e.data.Is("card")) return DropEffect::None;
            return e.mods.ctrl ? DropEffect::Copy : DropEffect::Move;
        };
        b->onDrop = [this](const DragEvent& e) {
            ++drops;
            droppedValue = std::any_cast<int>(e.data.value);
        };
        Frame();
    }
    Vec2 A() const { return a->Bounds().Center(); }
    Vec2 B() const { return b->Bounds().Center(); }
};

} // namespace

TEST(DragDrop_MoveBetweenWidgets) {
    DragFixture f;
    f.Down(f.A());
    f.Move(f.A() + Vec2{2.0f, 0.0f});  // below the threshold: still a press
    CHECK(!f.ctx.IsDragging());
    f.Move(f.A() + Vec2{10.0f, 0.0f});
    CHECK(f.ctx.IsDragging());
    if (!(f.ctx.IsDragging())) return;
    CHECK(f.a->IsDragged());
    CHECK(f.ctx.CurrentDrag()->source == f.a);
    CHECK(f.ctx.DropTarget() == nullptr);  // over the source, which accepts nothing
    CHECK(f.platform.cursor == Cursor::NotAllowed);
    CHECK(f.ctx.HoveredWidget() == nullptr);  // nothing is hovered while dragging

    f.Move(f.B());
    CHECK(f.ctx.DropTarget() == f.b);
    CHECK(f.b->IsDragOver());
    CHECK(f.ctx.CurrentDropEffect() == DropEffect::Move);
    CHECK(f.platform.cursor == Cursor::Arrow);
    f.Frame();  // renders the ghost and the drop highlight
    CHECK(f.ctx.DropTarget() == f.b);

    f.Up(f.B());
    CHECK(!f.ctx.IsDragging());
    CHECK(f.drops == 1 && f.droppedValue == 7);
    CHECK(f.ends == 1 && f.endEffect == DropEffect::Move);
    CHECK(!f.a->IsDragged() && !f.b->IsDragOver());
    CHECK(f.ctx.HoveredWidget() == f.b);  // hover comes back after the drop
}

TEST(DragDrop_ModifiersRejectionAndEscape) {
    DragFixture f;
    f.Down(f.A());
    f.Move(f.B());
    CHECK(f.ctx.DropTarget() == f.b);
    if (!(f.ctx.DropTarget() == f.b)) return;
    f.ctx.OnKey(Key::LeftCtrl, true, false, Ctrl());  // Ctrl switches move -> copy while hovering
    CHECK(f.ctx.CurrentDropEffect() == DropEffect::Copy);
    f.ctx.OnKey(Key::LeftCtrl, false, false, {});
    CHECK(f.ctx.CurrentDropEffect() == DropEffect::Move);

    f.ctx.OnKey(Key::Escape, true, false, {});
    CHECK(!f.ctx.IsDragging());
    CHECK(f.ends == 1 && f.endEffect == DropEffect::None);
    f.Up(f.B());
    CHECK(f.drops == 0);

    // A target that refuses: released over it, nothing is dropped.
    f.accept = false;
    f.Down(f.A());
    f.Move(f.B());
    CHECK(f.ctx.IsDragging() && f.ctx.DropTarget() == nullptr);
    f.Up(f.B());
    CHECK(f.drops == 0 && f.ends == 2 && f.endEffect == DropEffect::None);
}

TEST(DragDrop_NoClickAfterDragAndCapturingChildren) {
    DragFixture f;
    int clicks = 0;
    f.a->onClick = [&] { ++clicks; };  // a clickable card still drags
    f.Down(f.A());
    f.Move(f.A() + Vec2{0.0f, 20.0f});
    CHECK(f.ctx.IsDragging());
    f.Up(f.A());
    CHECK(clicks == 0 && f.ends == 1);
    f.Click(f.A());
    CHECK(clicks == 1);

    // A child that takes the press (here: clickable) owns the gesture: dragging from it does not drag
    // the card. Plain children (labels, icons) do not take the press: dragging from them drags the card.
    f.a->layout.padding = EdgeInsets(10.0f);
    auto* button = f.a->Add<Widget>();
    button->layout.width = 30;
    button->layout.height = 30;
    int buttonClicks = 0;
    button->onClick = [&] { ++buttonClicks; };
    auto* label = f.a->Add<Widget>();
    label->layout.width = 30;
    label->layout.height = 30;
    f.Frame();
    f.Down(button->Bounds().Center());
    f.Move(f.B());
    CHECK(!f.ctx.IsDragging());
    f.Up(f.B());
    f.Down(label->Bounds().Center());
    f.Move(f.B());
    CHECK(f.ctx.IsDragging() && f.ctx.CurrentDrag()->source == f.a);
    f.Up(f.B());
    CHECK(f.drops == 1 && buttonClicks == 0);
}

TEST(DragDrop_TargetBubblesAndSourceRemoval) {
    DragFixture f;
    // A child of the target that accepts nothing: the drop goes to its accepting parent.
    auto* inner = f.b->Add<Widget>();
    inner->layout.width = Length::Fill();
    inner->layout.height = Length::Fill();
    f.Frame();
    // The drop moves the card: the target removes the source; the source still hears about the result.
    f.b->onDrop = [&](const DragEvent& e) {
        ++f.drops;
        e.data.source->Remove();
    };
    f.Down(f.A());
    f.Move(inner->Bounds().Center());
    CHECK(f.ctx.DropTarget() == f.b);
    f.Up(inner->Bounds().Center());
    CHECK(f.drops == 1 && f.ends == 1 && f.endEffect == DropEffect::Move);
    f.Frame();
    CHECK(f.root->ChildCount() == 1);  // the source is gone, nothing dangles
    f.Move({5.0f, 5.0f});
    f.Frame();
}

TEST(DragDrop_SourceRemovedDuringDrag) {
    DragFixture f;
    f.Down(f.A());
    f.Move(f.B());
    CHECK(f.ctx.IsDragging());
    if (!(f.ctx.IsDragging())) return;
    f.a->Remove();
    f.Frame();  // destroyed: the drag continues without a source or ghost
    CHECK(f.ctx.IsDragging() && f.ctx.CurrentDrag()->source == nullptr);
    f.Up(f.B());
    CHECK(f.drops == 1 && f.ends == 0);
}

TEST(DragDrop_ExternalFiles) {
    DragFixture f;
    std::vector<std::string> got;
    f.b->onDragOver = [](const DragEvent& e) { return e.external && e.data.HasFiles() ? DropEffect::Copy : DropEffect::None; };
    f.b->onDrop = [&](const DragEvent& e) { got = e.data.files; };

    ExternalDragData data;
    data.files = {"C:/photos/a.png", "C:/photos/b.jpg"};
    CHECK(f.ctx.OnExternalDragEnter(data, f.A(), {}) == DropEffect::None);
    CHECK(f.ctx.IsDragging());
    if (!(f.ctx.IsDragging())) return;
    CHECK(f.ctx.CurrentDrag()->Is(kDragFiles) && f.ctx.CurrentDrag()->source == nullptr);
    CHECK(f.ctx.OnExternalDragOver(f.B(), {}) == DropEffect::Copy);
    CHECK(f.b->IsDragOver());
    f.Frame();
    CHECK(f.ctx.OnExternalDrop(f.B(), {}) == DropEffect::Copy);
    CHECK(got.size() == 2 && got[1] == "C:/photos/b.jpg");
    CHECK(!f.ctx.IsDragging() && !f.b->IsDragOver());

    // Text that leaves the window again.
    ExternalDragData text;
    text.text = "hello";
    CHECK(f.ctx.OnExternalDragEnter(text, f.B(), {}) == DropEffect::None);  // b wants files only
    CHECK(f.ctx.CurrentDrag()->Is(kDragText) && f.ctx.CurrentDrag()->text == "hello");
    f.ctx.OnExternalDragLeave();
    CHECK(!f.ctx.IsDragging());
    CHECK(f.ctx.OnExternalDragOver(f.B(), {}) == DropEffect::None);  // no drag: ignored
}

TEST(TextBox_CompositionCancelAndReplace) {
    TextBox b("abcd");
    b.SetCaret(1);
    b.SetCaret(3, true);
    int changes = 0;
    b.onChange = [&](const std::string&) { ++changes; };
    for (bool masked : {false, true}) {
        b.password = masked;
        b.OnComposition({CompositionEvent::Type::Start, "", 0});
        b.OnComposition({CompositionEvent::Type::Update, "\xE3\x81\x8B", 3});
        CHECK(b.LineCount() == 1 && b.Text() == "abcd");
        b.OnComposition({CompositionEvent::Type::End, "", 0});
        CHECK(b.SelectedText() == "bc" && changes == 0 && !b.CanUndo());
    }
    b.OnTextInput('x');
    CHECK(b.Text() == "axd" && changes == 1);
    b.Undo();
    CHECK(b.Text() == "abcd");
    b.SetText("abcd");
    CHECK(!b.HasSelection() && b.Caret() == 4 && !b.CanUndo());
    b.maxLength = 3;
    CHECK(b.SetAccessibleValue("a\nbc"));
    CHECK(b.Text() == "a b");
}

TEST(NumberBox_DecimalInput) {
    NumberBox b(7, 0, 100, 0.1);
    auto enter = [&](const char* s) {
        b.Editor()->SetText(s);
        b.Editor()->OnKeyDown({Key::Enter});
        return b.Value();
    };
    CHECK(enter("   ") == 7);
    CHECK(enter(" +1,5 ") == 1.5);
    CHECK(enter("2.5") == 2.5);
    CHECK(enter("3.4x") == 2.5);
    CHECK(enter("inf") == 2.5);
}

TEST(Slider_PartialStep) {
    Slider s(0, 10, 0);
    s.step = 3;
    s.OnKeyDown({Key::End});
    CHECK(s.Value() == 10);
    s.OnKeyDown({Key::Left});
    CHECK(s.Value() == 9);
    s.OnKeyDown({Key::Right});
    CHECK(s.Value() == 10);
}

TEST(VirtualList_PreciseRowCenters) {
    VirtualList list;
    list.itemCount = 10000000;
    list.Arrange({0, 0, 300, 300});
    list.ScrollToRow(list.itemCount - 1, false);
    CHECK(list.ScrollOffset() == list.MaxScroll());
    for (size_t i = list.itemCount - 9; i < list.itemCount; ++i) {
        auto center = list.RowRect(i).Center();
        CHECK(list.RowsArea().Contains(center));
        CHECK(list.RowAt(center) == int(i));
    }
}

TEST(TextBox_GraphemeNavigation) {
    for (auto cluster : {"e\xCC\x81", "\xF0\x9F\x87\xA9\xF0\x9F\x87\xAA",
                         "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB"}) {
        TextBox box(std::string("a") + cluster + "b");
        box.SetCaret(1);
        box.OnKeyDown({Key::Right});
        CHECK(box.Caret() == box.Text().size() - 1);
        box.OnKeyDown({Key::Backspace});
        CHECK(box.Text() == "ab");
        box.Undo();
        box.OnKeyDown({Key::Left});
        CHECK(box.Caret() == 1);
        box.OnKeyDown({Key::Delete});
        CHECK(box.Text() == "ab");
    }
}

int main() {
    Font::SetDefault(Font::LoadFromMemory({}));
    return RunAllTests();
}
