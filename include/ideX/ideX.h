#pragma once

// ideX umbrella header: core types, drawing, animation and the UI toolkit.
#include "ideX/core/Base.h"
#include "ideX/core/Color.h"
#include "ideX/core/Input.h"
#include "ideX/core/Math.h"

#include "ideX/render/DrawList.h"
#include "ideX/render/Font.h"
#include "ideX/render/Paint.h"
#include "ideX/render/Path.h"
#include "ideX/render/Svg.h"
#include "ideX/render/Texture.h"

#include "ideX/anim/Anim.h"

#include "ideX/ui/Context.h"
#include "ideX/ui/Layout.h"
#include "ideX/ui/Popup.h"
#include "ideX/ui/Style.h"
#include "ideX/ui/Theme.h"
#include "ideX/ui/Widget.h"
#include "ideX/ui/Widgets.h"

// ImGui-style frame API (CreateContext / NewFrame / Render / GetDrawData).
#include "ideX/Integration.h"

// The application helper (window + device + renderer) exists once the platform and
// backend tracks are present.
#if __has_include("ideX/app/Application.h")
#include "ideX/app/Application.h"
#endif
