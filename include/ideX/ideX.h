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

// Application requires Win32 and D3D11. CMake exports IDEX_HAS_APPLICATION as 0 or 1.
// With the raw drop-in build, no definition is required on Windows; users who call
// Application must also compile ideX_app.cpp, ideX_win32.cpp and ideX_dx11.cpp.
#if defined(_WIN32) && (!defined(IDEX_HAS_APPLICATION) || IDEX_HAS_APPLICATION) && __has_include("ideX/app/Application.h")
#include "ideX/app/Application.h"
#endif
