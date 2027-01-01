#pragma once

#include "ideX/ideX.h"

namespace ideX::dx11 { class Backend; }

// Pages of the ideX showcase. Each builds its content into a tab page.
namespace demo {

void BuildWidgetsPage(ideX::ui::Widget* page, ideX::ui::Context& ctx);
void BuildDrawListPage(ideX::ui::Widget* page);
void BuildEffectsPage(ideX::ui::Widget* page);
void BuildAnimationsPage(ideX::ui::Widget* page);
void BuildSvgPage(ideX::ui::Widget* page);
void BuildControlsPage(ideX::ui::Widget* page, ideX::ui::Context& ctx);
void BuildDragDropPage(ideX::ui::Widget* page);

// Card with a title, used by every page.
ideX::ui::Widget* Card(ideX::ui::Widget* parent, std::string_view title, std::string_view subtitle = {});

// Renders the last frame of `app` offscreen and saves it as a PNG (`--screenshot`).
bool SaveScreenshot(ideX::Application& app, const char* path);
bool SaveFrame(ideX::ui::Context& ctx, ideX::dx11::Backend& backend,
               ideX::Renderer& renderer, const char* path, bool transparent = false);

} // namespace demo
