// Headless stand-in for DrawList, used by the UI tests only while track A's
// src/render/DrawList.cpp is not in the tree (see tests/anim/CMakeLists.txt).
// It records nothing except counters, which is enough to drive Context::Render().
#include "ideX/render/DrawList.h"

namespace ideX {

int g_stubDrawCalls = 0;  // read by the tests

namespace {
const Transform2D kIdentity{};
int g_stackDepth = 0;
} // namespace

DrawList::DrawList() = default;
void DrawList::Reset(float pixelScale) {
    pixelScale_ = pixelScale;
    g_stackDepth = 0;
}
void DrawList::PushClipRect(const Rect&, float, bool) { ++g_stackDepth; }
void DrawList::PopClipRect() { --g_stackDepth; }
Rect DrawList::ClipRect() const { return Rect::Infinite(); }
bool DrawList::IsVisible(const Rect&) const { return true; }
void DrawList::PushTransform(const Transform2D&) { ++g_stackDepth; }
void DrawList::PopTransform() { --g_stackDepth; }
const Transform2D& DrawList::Transform() const { return kIdentity; }
void DrawList::PushOpacity(float) { ++g_stackDepth; }
void DrawList::PopOpacity() { --g_stackDepth; }
float DrawList::Opacity() const { return 1.0f; }
void DrawList::PushLayer(const LayerDesc&) { ++g_stackDepth; }
void DrawList::PopLayer() { --g_stackDepth; }
void DrawList::FillRect(const Rect&, const Paint&, const CornerRadii&) { ++g_stubDrawCalls; }
void DrawList::FillRect4(const Rect&, Color, Color, Color, Color, const CornerRadii&) { ++g_stubDrawCalls; }
void DrawList::StrokeRect(const Rect&, const Paint&, float, const CornerRadii&, StrokeAlign) { ++g_stubDrawCalls; }
void DrawList::FillCircle(Vec2, float, const Paint&) { ++g_stubDrawCalls; }
void DrawList::StrokeCircle(Vec2, float, const Paint&, float) { ++g_stubDrawCalls; }
void DrawList::FillEllipse(Vec2, Vec2, const Paint&) { ++g_stubDrawCalls; }
void DrawList::StrokeEllipse(Vec2, Vec2, const Paint&, float) { ++g_stubDrawCalls; }
void DrawList::Line(Vec2, Vec2, const Paint&, float, LineCap) { ++g_stubDrawCalls; }
void DrawList::Arc(Vec2, float, float, float, const Paint&, float, LineCap) { ++g_stubDrawCalls; }
void DrawList::Polyline(std::span<const Vec2>, const Paint&, const StrokeStyle&, bool) { ++g_stubDrawCalls; }
void DrawList::FillPolygon(std::span<const Vec2>, const Paint&) { ++g_stubDrawCalls; }
void DrawList::Bezier(Vec2, Vec2, Vec2, Vec2, const Paint&, const StrokeStyle&) { ++g_stubDrawCalls; }
void DrawList::FillPath(const Path&, const Paint&) { ++g_stubDrawCalls; }
void DrawList::StrokePath(const Path&, const Paint&, const StrokeStyle&) { ++g_stubDrawCalls; }
void DrawList::Shadow(const Rect&, const CornerRadii&, const ShadowDesc&) { ++g_stubDrawCalls; }
void DrawList::BackdropBlur(const Rect&, float, const CornerRadii&) { ++g_stubDrawCalls; }
void DrawList::Noise(const Rect&, const NoiseDesc&, const CornerRadii&) { ++g_stubDrawCalls; }
void DrawList::Image(ITexture*, const Rect&, const Rect&, Color, const CornerRadii&) { ++g_stubDrawCalls; }
void DrawList::Text(const FontPtr&, float, Vec2, std::string_view, const Paint&) { ++g_stubDrawCalls; }
void DrawList::Text(const FontPtr&, float, const Rect&, std::string_view, const Paint&, const TextOptions&) {
    ++g_stubDrawCalls;
}

int StubStackDepth() { return g_stackDepth; }

} // namespace ideX
