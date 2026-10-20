// Kept apart from Win32Platform.cpp: only programs that load system fonts link against Font.
#include "ideX/platform/win32/Win32Fonts.h"

#include "ideX/platform/win32/Win32Platform.h"

#include <windows.h>

namespace ideX::win32 {

std::string SystemFontPath(std::string_view fileName) {
    const std::wstring name = Utf8ToWide(fileName);
    auto exists = [](const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; };

    wchar_t dir[MAX_PATH];
    UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring path = std::wstring(dir, n) + L"\\Fonts\\" + name;
        if (exists(path)) return WideToUtf8(path);
    }
    // Fonts installed "for the current user only".
    wchar_t local[MAX_PATH];
    DWORD m = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (m > 0 && m < MAX_PATH) {
        std::wstring path = std::wstring(local, m) + L"\\Microsoft\\Windows\\Fonts\\" + name;
        if (exists(path)) return WideToUtf8(path);
    }
    return {};
}

SystemFonts LoadSystemFonts(bool setDefault) {
    SystemFonts fonts;
    auto load = [](std::string_view file) -> FontPtr {
        std::string path = SystemFontPath(file);
        return path.empty() ? nullptr : Font::LoadFromFile(path);
    };
    fonts.ui = load("segoeui.ttf");
    fonts.icons = load("SegoeIcons.ttf");  // Segoe Fluent Icons
    if (!fonts.icons) fonts.icons = load("segmdl2.ttf");  // Segoe MDL2 Assets
    if (fonts.ui) {
        if (fonts.icons) fonts.ui->AddFallback(fonts.icons);
        if (FontPtr symbols = load("seguisym.ttf")) fonts.ui->AddFallback(symbols);
        if (FontPtr emoji = load("seguiemj.ttf")) fonts.ui->AddFallback(emoji);
        if (setDefault) Font::SetDefault(fonts.ui);
    }
    return fonts;
}

int AddCjkFallbacks(const FontPtr& font, bool japanese, bool chinese, bool korean) {
    if (!font) return 0;
    int added = 0;
    auto attach = [&](std::string_view file) {
        std::string path = SystemFontPath(file);
        if (FontPtr f = path.empty() ? nullptr : Font::LoadFromFile(path)) {
            font->AddFallback(std::move(f));
            ++added;
        }
    };
    if (japanese) attach("YuGothM.ttc");
    if (chinese) attach("msyh.ttc");
    if (korean) attach("malgun.ttf");
    return added;
}

} // namespace ideX::win32
