#include "ideX/platform/glfw/GlfwPlatform.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/TextBox.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <cmath>
#include <cstdio>

#define VERIFY(expr) do { if (!(expr)) { std::fprintf(stderr, "failed: %s\n", #expr); return false; } } while (0)

namespace {
int chained = 0;
void HostChar(GLFWwindow*, unsigned int) { ++chained; }

bool Test(GLFWwindow* w) {
    using namespace ideX;
    ui::Context ctx;
    glfwSetWindowUserPointer(w, &ctx);
    glfwSetCharCallback(w, HostChar);
    auto platform = glfw::Platform::Attach(w, ctx);
    VERIFY(platform && ctx.PlatformServices() == platform.get());
    VERIFY(!glfw::Platform::Attach(w, ctx));
    VERIFY(glfwGetWindowUserPointer(w) == &ctx);
    int fw, fh;
    glfwGetFramebufferSize(w, &fw, &fh);
    VERIFY(std::abs(ctx.ViewportSize().x * ctx.PixelScale() - float(fw)) < 0.1f);
    VERIFY(std::abs(ctx.ViewportSize().y * ctx.PixelScale() - float(fh)) < 0.1f);
    auto* box = ctx.Root()->Add<ui::TextBox>();
    ctx.Update(0);
    box->Focus();

    // Exercise the installed callbacks without relying on desktop focus or injecting OS input.
    auto type = glfwSetCharCallback(w, nullptr);
    auto key = glfwSetKeyCallback(w, nullptr);
    auto move = glfwSetCursorPosCallback(w, nullptr);
    auto button = glfwSetMouseButtonCallback(w, nullptr);
    auto focus = glfwSetWindowFocusCallback(w, nullptr);
    VERIFY(type && key && move && button && focus);
    glfwSetCharCallback(w, type);
    glfwSetKeyCallback(w, key);
    glfwSetCursorPosCallback(w, move);
    glfwSetMouseButtonCallback(w, button);
    glfwSetWindowFocusCallback(w, focus);
    type(w, 0x0416);
    VERIFY(box->Text() == "\xD0\x96" && chained == 1);
    key(w, GLFW_KEY_A, 0, GLFW_PRESS, GLFW_MOD_CONTROL);
    VERIFY(box->HasSelection());
    key(w, GLFW_KEY_BACKSPACE, 0, GLFW_PRESS, 0);
    VERIFY(box->Text().empty());
    int width, height;
    glfwGetWindowSize(w, &width, &height);
    move(w, width * 0.25, height * 0.25);
    VERIFY(std::abs(ctx.MousePos().x - ctx.ViewportSize().x / 4) < 0.1f);
    button(w, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    VERIFY(ctx.IsMouseDown());
    focus(w, 0);
    VERIFY(!ctx.IsMouseDown() && !ctx.MouseCapture());
    ctx.Update(0.016f);
    VERIFY(!ctx.Render().Empty());
    if (glfwGetPlatform() == GLFW_PLATFORM_NULL) {
        std::string file;
        ctx.Root()->onDragOver = [](const ui::DragEvent& e) {
            return e.external && e.data.HasFiles() ? DropEffect::Copy : DropEffect::None;
        };
        ctx.Root()->onDrop = [&](const ui::DragEvent& e) { file = e.data.files.front(); };
        auto drop = glfwSetDropCallback(w, nullptr);
        VERIFY(drop);
        glfwSetDropCallback(w, drop);
        const char* path = "example.txt";
        // Only move the simulated cursor on the null platform.
        glfwShowWindow(w);
        glfwFocusWindow(w);
        glfwSetWindowSize(w, 640, 320);
        glfwSetCursorPos(w, 100, 100);
        glfwPollEvents();
        VERIFY(ctx.ViewportSize().x == 640 && ctx.ViewportSize().y == 320);
        ctx.Update(0);
        drop(w, 1, &path);
        VERIFY(file == path && !ctx.IsDragging());
    }
    platform.reset();
    VERIFY(ctx.PlatformServices() == nullptr);
    VERIFY(glfwSetCharCallback(w, nullptr) == HostChar);
    VERIFY(glfwSetKeyCallback(w, nullptr) == nullptr);
    VERIFY(glfwGetWindowUserPointer(w) == &ctx);
    glfwSetWindowUserPointer(w, nullptr);
    return true;
}
} // namespace

int main(int argc, char**) {
    if (argc > 1) glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow* w = glfwCreateWindow(400, 200, "ideX GLFW", nullptr, nullptr);
    const bool ok = w && Test(w);
    if (w) glfwDestroyWindow(w);
    glfwTerminate();
    return ok ? 0 : 1;
}
