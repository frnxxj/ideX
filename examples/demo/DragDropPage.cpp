// Drag and drop page: a small task board (cards move between columns, Ctrl copies, the bin deletes)
// and a drop zone for image files dragged from Explorer, decoded into ideX::Textures.
#include "Showcase.h"

#include <string>

using namespace ideX;
using namespace ideX::ui;

namespace demo {

namespace {

constexpr std::string_view kTaskType = "demo/task";

// Child index of `column` where a task dropped at local `y` goes (before the first card whose middle is
// below it). The column's header label stays first.
int InsertIndex(Widget* column, float y) {
    for (size_t i = 0; i < column->ChildCount(); ++i) {
        Widget* c = column->Child(i);
        if (c->id == "task" && y < c->Bounds().Center().y) return int(i);
    }
    return int(column->ChildCount());
}

Widget* AddTask(Widget* column, const std::string& text, int index = -1) {
    auto owned = std::make_unique<Panel>(Panel::Variant::Card);
    Panel* card = owned.get();
    card->id = "task";
    card->layout.padding = EdgeInsets(12.0f, 10.0f);
    card->cursor = Cursor::Hand;
    card->Add<Label>(text)->wrap = true;
    card->onDragStart = [text](DragData& d) {
        d.type = kTaskType;
        d.text = text;
        return true;
    };
    // Moved elsewhere: the card leaves this column (a copy stays). While dragged, its slot stays dimmed.
    card->onDragEnd = [card](const DragData&, DropEffect effect) {
        if (effect == DropEffect::Move) card->Remove();
    };
    card->onUpdate = [card](float) { card->opacity = card->IsDragged() ? 0.35f : 1.0f; };
    column->AddChild(std::move(owned), index);
    return card;
}

void AddColumn(Widget* board, const char* title, std::initializer_list<const char*> tasks) {
    auto* column = board->Add<Panel>(Panel::Variant::Surface);
    column->layout.width = Length::Fill();
    column->layout.minHeight = 300.0f;
    column->layout.padding = EdgeInsets(10.0f);
    column->layout.gap = 8.0f;
    column->Add<Label>(title, Label::Role::Muted);
    for (const char* t : tasks) AddTask(column, t);

    column->onDragOver = [](const DragEvent& e) {
        if (!e.data.Is(kTaskType)) return DropEffect::None;
        return e.mods.ctrl ? DropEffect::Copy : DropEffect::Move;
    };
    column->onDrop = [column](const DragEvent& e) { AddTask(column, e.data.text, InsertIndex(column, e.pos.y)); };
    // Insertion line where the card will land.
    column->onPaint = [column](DrawList& dl, const Rect& r) {
        if (!column->IsDragOver()) return;
        const float y = column->ScreenToLocal(column->GetContext()->MousePos()).y;
        const size_t at = size_t(InsertIndex(column, y));
        const float lineY = at < column->ChildCount() ? column->Child(at)->Bounds().y - 4.0f
                                                      : column->Child(column->ChildCount() - 1)->Bounds().Bottom() + 4.0f;
        dl.FillRect({r.x + 10.0f, lineY - 1.5f, r.w - 20.0f, 3.0f}, column->GetTheme().accent, 1.5f);
    };
}

std::string FileName(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// One entry of the image list: thumbnail, name and size (or why it could not be decoded).
void AddImageRow(Widget* list, TexturePtr texture, const std::string& name, const std::string& detail) {
    auto owned = std::make_unique<Widget>();
    Widget* row = owned.get();
    row->layout.Row().Gap(12.0f);
    row->layout.align = Align::Center;
    auto* thumb = row->Add<Image>(std::move(texture), Image::Fit::Cover);
    thumb->layout.Size(Length::Px(72.0f), Length::Px(72.0f));
    thumb->radius = CornerRadii(8.0f);
    thumb->style = BoxStyle().Fill(Color::White(0.06f)).Radius(8.0f);
    auto* text = row->Add<Widget>();
    text->layout.gap = 2.0f;
    text->layout.width = Length::Fill();
    text->Add<Label>(name)->wrap = true;
    text->Add<Label>(detail, Label::Role::Small);
    list->AddChild(std::move(owned), 0);  // newest first
}

// A generated image (no file needed): Texture::FromPixels with an Oklch hue sweep.
TexturePtr SampleTexture() {
    constexpr int kSize = 96;
    std::vector<u32> px(size_t(kSize) * kSize);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            const float h = 360.0f * float(x) / float(kSize);
            const float l = 0.45f + 0.4f * float(y) / float(kSize);
            px[size_t(y) * kSize + size_t(x)] = Color::FromOklch(l, 0.14f, h).PackRGBA();
        }
    return Texture::FromPixels(kSize, kSize, px.data());
}

} // namespace

void BuildDragDropPage(Widget* page) {
    auto* scroll = page->Add<ScrollView>();
    scroll->layout.height = Length::Fill();
    Widget* content = scroll->Content();
    content->layout.padding = EdgeInsets(0.0f, 0.0f, 12.0f, 8.0f);
    content->layout.Row().Gap(14.0f);
    content->layout.align = Align::Start;

    // --- Task board -------------------------------------------------------------------------
    Widget* boardCard = Card(content, "Task board",
                             "Drag cards between the columns. Hold Ctrl to copy instead of move, press Escape to "
                             "cancel, drop on the bin to delete.");
    boardCard->layout.width = Length::Fill(3);
    auto* board = boardCard->Add<Widget>();
    board->layout.Row().Gap(10.0f);
    board->layout.align = Align::Start;
    AddColumn(board, "To do", {"Write the release notes", "Tag v0.2.0", "Docking prototype"});
    AddColumn(board, "In progress", {"Drag and drop", "Image loading"});
    AddColumn(board, "Done", {"Text spacing", "Accessibility"});

    auto* bin = boardCard->Add<Panel>(Panel::Variant::Outline);
    bin->layout.padding = EdgeInsets(14.0f);
    bin->layout.align = Align::Center;
    bin->Add<Label>("Drop a card here to delete it", Label::Role::Muted);
    bin->onDragOver = [](const DragEvent& e) { return e.data.Is(kTaskType) ? DropEffect::Move : DropEffect::None; };
    bin->onDrop = [](const DragEvent&) {};  // taking it is enough: the card removes itself on a move

    // --- Images from other applications -----------------------------------------------------------
    Widget* imageCard = Card(content, "Images from Explorer",
                             "Drop image files here (PNG, JPEG, GIF, BMP, TIFF, WebP, ...). Each is decoded with "
                             "Texture::FromFile (WIC, EXIF orientation applied, downscaled to 512 px) and drawn "
                             "with an Image widget. Dropped text is shown too.");
    imageCard->layout.width = Length::Fill(2);
    auto* zone = imageCard->Add<Panel>(Panel::Variant::Outline);
    zone->layout.padding = EdgeInsets(14.0f);
    zone->layout.gap = 12.0f;
    zone->layout.minHeight = 240.0f;
    auto* hint = zone->Add<Label>("Drop files here", Label::Role::Muted);
    auto* list = zone->Add<Widget>();
    list->layout.gap = 10.0f;
    AddImageRow(list, SampleTexture(), "Generated", "96 x 96, Texture::FromPixels");

    zone->onDragOver = [](const DragEvent& e) {
        return e.data.HasFiles() || e.data.Is(kDragText) ? DropEffect::Copy : DropEffect::None;
    };
    zone->onDrop = [list, hint](const DragEvent& e) {
        if (!e.data.HasFiles()) {
            hint->text = "Text: " + e.data.text.substr(0, 200);
            return;
        }
        for (const std::string& path : e.data.files) {
            std::string error;
            auto texture = Texture::FromFile(path, {.maxSize = 512}, &error);
            const std::string detail = texture ? std::to_string(texture->Width()) + " x " + std::to_string(texture->Height())
                                               : "Not an image: " + error;
            AddImageRow(list, texture, FileName(path), detail);
        }
        hint->text = std::to_string(e.data.files.size()) + (e.data.files.size() == 1 ? " file dropped" : " files dropped");
    };
}

} // namespace demo
