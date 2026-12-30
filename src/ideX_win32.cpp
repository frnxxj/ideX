// ideX drop-in build: Win32 platform layer and the ImGui-style backend (ideX/impl/ideX_impl_win32.h).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "platform/win32/Win32Platform.cpp"
#include "platform/win32/Win32Fonts.cpp"
#include "platform/win32/Win32Accessibility.cpp"
#include "platform/win32/Win32ScreenColor.cpp"
#include "platform/win32/Win32DragDrop.cpp"
#include "impl/ideX_impl_win32.cpp"

#if defined(_MSC_VER)
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")
#endif
