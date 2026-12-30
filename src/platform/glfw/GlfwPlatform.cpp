#include "ideX/platform/glfw/GlfwPlatform.h"
#include "ideX/ui/Context.h"

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <array>
#include <unordered_map>

namespace ideX::glfw {
namespace {

Key TranslateKey(int key) {
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) return Key(int(Key::A) + key - GLFW_KEY_A);
    if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) return Key(int(Key::Num0) + key - GLFW_KEY_0);
    if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) return Key(int(Key::Num0) + key - GLFW_KEY_KP_0);
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F12) return Key(int(Key::F1) + key - GLFW_KEY_F1);
    switch (key) {
    case GLFW_KEY_TAB: return Key::Tab;
    case GLFW_KEY_LEFT: return Key::Left;
    case GLFW_KEY_RIGHT: return Key::Right;
    case GLFW_KEY_UP: return Key::Up;
    case GLFW_KEY_DOWN: return Key::Down;
    case GLFW_KEY_PAGE_UP: return Key::PageUp;
    case GLFW_KEY_PAGE_DOWN: return Key::PageDown;
    case GLFW_KEY_HOME: return Key::Home;
    case GLFW_KEY_END: return Key::End;
    case GLFW_KEY_INSERT: return Key::Insert;
    case GLFW_KEY_DELETE: return Key::Delete;
    case GLFW_KEY_BACKSPACE: return Key::Backspace;
    case GLFW_KEY_SPACE: return Key::Space;
    case GLFW_KEY_ENTER: return Key::Enter;
    case GLFW_KEY_KP_ENTER: return Key::Enter;
    case GLFW_KEY_ESCAPE: return Key::Escape;
    case GLFW_KEY_LEFT_SHIFT: return Key::LeftShift;
    case GLFW_KEY_RIGHT_SHIFT: return Key::RightShift;
    case GLFW_KEY_LEFT_CONTROL: return Key::LeftCtrl;
    case GLFW_KEY_RIGHT_CONTROL: return Key::RightCtrl;
    case GLFW_KEY_LEFT_ALT: return Key::LeftAlt;
    case GLFW_KEY_RIGHT_ALT: return Key::RightAlt;
    case GLFW_KEY_LEFT_SUPER: return Key::LeftSuper;
    case GLFW_KEY_RIGHT_SUPER: return Key::RightSuper;
    default: return Key::None;
    }
}

KeyMods Modifiers(int m) {
    return {bool(m & GLFW_MOD_CONTROL), bool(m & GLFW_MOD_SHIFT), bool(m & GLFW_MOD_ALT), bool(m & GLFW_MOD_SUPER)};
}

} // namespace

struct Platform::Impl {
    GLFWwindow* window;
    ui::Context& context;
    IPlatformServices* previous;
    Vec2 toDip{1, 1};
    Vec2 lastPos{};
    double lastTime = -1;
    int lastButton = -1, clicks = 0;
    std::array<GLFWcursor*, size_t(Cursor::Wait) + 1> cursors{};

    // GLFW calls these callbacks on the main thread. Leave the host's user pointer untouched.
    static inline std::unordered_map<GLFWwindow*, Impl*> bindings;
    static Impl& Get(GLFWwindow* w) { return *bindings.at(w); }

    Vec2 Point(double x, double y) const { return {float(x) * toDip.x, float(y) * toDip.y}; }
    Vec2 CursorPos() const {
        double x, y;
        glfwGetCursorPos(window, &x, &y);
        return Point(x, y);
    }

    void Resize() {
        int width, height, fw, fh;
        float sx, sy;
        glfwGetWindowSize(window, &width, &height);
        glfwGetFramebufferSize(window, &fw, &fh);
        glfwGetWindowContentScale(window, &sx, &sy);
        if (width <= 0 || height <= 0 || fw <= 0 || fh <= 0) return;
        // GLFW screen coordinates may be pixels (Win32) or points (Retina).
        const float scale = sx > 0 ? sx : 1.0f;
        const Vec2 size{float(fw) / scale, float(fh) / scale};
        toDip = {size.x / float(width), size.y / float(height)};
        context.SetViewport(size, scale);
    }

    void Button(int button, int action, int mods) {
        if (button < 0 || button >= int(MouseButton::Count)) return;
        const Vec2 pos = CursorPos();
        if (action == GLFW_PRESS) {
            const double now = glfwGetTime();
            const bool multi = button == lastButton && now - lastTime <= 0.4 && Vec2::Distance(pos, lastPos) <= 4;
            clicks = multi ? clicks + 1 : 1;
            lastTime = now;
            lastButton = button;
            lastPos = pos;
        }
        context.OnMouseButton(MouseButton(button), action == GLFW_PRESS, pos, Modifiers(mods), clicks);
    }

    void Drop(int n, const char** paths) {
        if (n <= 0 || context.IsDragging()) return;
        ExternalDragData data;
        data.files.assign(paths, paths + n);
        const Vec2 p = CursorPos();
        const auto mods = context.Mods();
        context.OnExternalDragEnter(data, p, mods);
        context.OnExternalDrop(p, mods);
    }

    GLFWcursorposfun prevCursorPos = nullptr;
    static void HandleCursorPos(GLFWwindow* w, double x, double y) {
        auto& s = Get(w);
        const auto prev = s.prevCursorPos;
        s.context.OnMouseMove(s.Point(x, y));
        if (prev) prev(w, x, y);
    }

    GLFWcursorenterfun prevCursorEnter = nullptr;
    static void HandleCursorEnter(GLFWwindow* w, int entered) {
        auto& s = Get(w);
        const auto prev = s.prevCursorEnter;
        if (!entered) s.context.OnMouseLeave();
        if (prev) prev(w, entered);
    }

    GLFWmousebuttonfun prevMouseButton = nullptr;
    static void HandleMouseButton(GLFWwindow* w, int button, int action, int mods) {
        auto& s = Get(w);
        const auto prev = s.prevMouseButton;
        s.Button(button, action, mods);
        if (prev) prev(w, button, action, mods);
    }

    GLFWscrollfun prevScroll = nullptr;
    static void HandleScroll(GLFWwindow* w, double x, double y) {
        auto& s = Get(w);
        const auto prev = s.prevScroll;
        s.context.OnMouseWheel({float(x), float(y)}, s.CursorPos());
        if (prev) prev(w, x, y);
    }

    GLFWkeyfun prevKey = nullptr;
    static void HandleKey(GLFWwindow* w, int key, int scancode, int action, int mods) {
        auto& s = Get(w);
        const auto prev = s.prevKey;
        if (Key k = TranslateKey(key); k != Key::None)
            s.context.OnKey(k, action != GLFW_RELEASE, action == GLFW_REPEAT, Modifiers(mods));
        if (prev) prev(w, key, scancode, action, mods);
    }

    GLFWcharfun prevChar = nullptr;
    static void HandleChar(GLFWwindow* w, unsigned int cp) {
        auto& s = Get(w);
        const auto prev = s.prevChar;
        s.context.OnTextInput(cp);
        if (prev) prev(w, cp);
    }

    GLFWwindowfocusfun prevWindowFocus = nullptr;
    static void HandleWindowFocus(GLFWwindow* w, int focused) {
        auto& s = Get(w);
        const auto prev = s.prevWindowFocus;
        if (!focused) {
            s.lastButton = -1;
            s.context.OnFocusLost();
        } else {
            s.context.Invalidate();
        }
        if (prev) prev(w, focused);
    }

    GLFWframebuffersizefun prevFramebufferSize = nullptr;
    static void HandleFramebufferSize(GLFWwindow* w, int x, int y) {
        auto& s = Get(w);
        const auto prev = s.prevFramebufferSize;
        s.Resize();
        if (prev) prev(w, x, y);
    }

    GLFWwindowsizefun prevWindowSize = nullptr;
    static void HandleWindowSize(GLFWwindow* w, int x, int y) {
        auto& s = Get(w);
        const auto prev = s.prevWindowSize;
        s.Resize();
        if (prev) prev(w, x, y);
    }

    GLFWwindowcontentscalefun prevWindowContentScale = nullptr;
    static void HandleWindowContentScale(GLFWwindow* w, float x, float y) {
        auto& s = Get(w);
        const auto prev = s.prevWindowContentScale;
        s.Resize();
        if (prev) prev(w, x, y);
    }

    GLFWdropfun prevDrop = nullptr;
    static void HandleDrop(GLFWwindow* w, int n, const char** paths) {
        auto& s = Get(w);
        const auto prev = s.prevDrop;
        s.Drop(n, paths);
        if (prev) prev(w, n, paths);
    }

    void Install() {
        bindings.emplace(window, this);
        prevCursorPos = glfwSetCursorPosCallback(window, HandleCursorPos);
        prevCursorEnter = glfwSetCursorEnterCallback(window, HandleCursorEnter);
        prevMouseButton = glfwSetMouseButtonCallback(window, HandleMouseButton);
        prevScroll = glfwSetScrollCallback(window, HandleScroll);
        prevKey = glfwSetKeyCallback(window, HandleKey);
        prevChar = glfwSetCharCallback(window, HandleChar);
        prevWindowFocus = glfwSetWindowFocusCallback(window, HandleWindowFocus);
        prevFramebufferSize = glfwSetFramebufferSizeCallback(window, HandleFramebufferSize);
        prevWindowSize = glfwSetWindowSizeCallback(window, HandleWindowSize);
        prevWindowContentScale = glfwSetWindowContentScaleCallback(window, HandleWindowContentScale);
        prevDrop = glfwSetDropCallback(window, HandleDrop);
    }

    void Uninstall() {
        glfwSetCursorPosCallback(window, prevCursorPos);
        glfwSetCursorEnterCallback(window, prevCursorEnter);
        glfwSetMouseButtonCallback(window, prevMouseButton);
        glfwSetScrollCallback(window, prevScroll);
        glfwSetKeyCallback(window, prevKey);
        glfwSetCharCallback(window, prevChar);
        glfwSetWindowFocusCallback(window, prevWindowFocus);
        glfwSetFramebufferSizeCallback(window, prevFramebufferSize);
        glfwSetWindowSizeCallback(window, prevWindowSize);
        glfwSetWindowContentScaleCallback(window, prevWindowContentScale);
        glfwSetDropCallback(window, prevDrop);
        bindings.erase(window);
    }
};

std::unique_ptr<Platform> Platform::Attach(GLFWwindow* window, ui::Context& context) {
    if (!window || Impl::bindings.contains(window)) return {};
    for (const auto& entry : Impl::bindings)
        if (&entry.second->context == &context) return {};
    return std::unique_ptr<Platform>(new Platform(window, context));
}

Platform::Platform(GLFWwindow* window, ui::Context& context)
    : impl_(new Impl{window, context, context.PlatformServices()}) {
    impl_->Install();
    context.SetPlatformServices(this);
    SyncViewport();
}

Platform::~Platform() {
    auto& s = *impl_;
    s.Uninstall();
    if (s.context.PlatformServices() == this) {
        s.context.OnFocusLost();
        s.context.SetPlatformServices(s.previous);
    }
    for (auto* cursor : s.cursors)
        if (cursor) glfwDestroyCursor(cursor);
}

void Platform::SyncViewport() { impl_->Resize(); }

void Platform::SetCursor(Cursor cursor) {
    constexpr int shapes[] = {GLFW_ARROW_CURSOR, GLFW_IBEAM_CURSOR, GLFW_POINTING_HAND_CURSOR,
                              GLFW_RESIZE_EW_CURSOR, GLFW_RESIZE_NS_CURSOR, GLFW_RESIZE_NWSE_CURSOR,
                              GLFW_RESIZE_NESW_CURSOR, GLFW_RESIZE_ALL_CURSOR, GLFW_NOT_ALLOWED_CURSOR,
                              GLFW_ARROW_CURSOR};
    auto& handle = impl_->cursors[size_t(cursor)];
    if (!handle) handle = glfwCreateStandardCursor(shapes[size_t(cursor)]);
    glfwSetCursor(impl_->window, handle);
}

std::string Platform::GetClipboardText() {
    const char* text = glfwGetClipboardString(impl_->window);
    return text ? text : "";
}

void Platform::SetClipboardText(std::string_view text) {
    glfwSetClipboardString(impl_->window, std::string(text).c_str());
}

double Platform::TimeSeconds() { return glfwGetTime(); }

} // namespace ideX::glfw
