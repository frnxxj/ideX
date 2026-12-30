#pragma once

#include "ideX/core/Input.h"

#include <memory>

struct GLFWwindow;

namespace ideX::ui { class Context; }

namespace ideX::glfw {

// One binding per window and Context. Attach on the GLFW main thread after creating the
// window. Destroy the binding before either object and before glfwTerminate(). Existing
// callbacks are chained. The host owns the event pump, rendering and window user pointer.
class Platform final : public IPlatformServices, NonCopyable {
public:
    static std::unique_ptr<Platform> Attach(GLFWwindow* window, ui::Context& context);
    ~Platform() override;

    void SyncViewport();
    void SetCursor(Cursor cursor) override;
    std::string GetClipboardText() override;
    void SetClipboardText(std::string_view text) override;
    double TimeSeconds() override;

private:
    struct Impl;
    explicit Platform(GLFWwindow* window, ui::Context& context);
    std::unique_ptr<Impl> impl_;
};

} // namespace ideX::glfw
