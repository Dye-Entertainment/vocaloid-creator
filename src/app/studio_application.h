#pragma once
#include "app/app_state.h"
#include "core/application.h"
#include "window/native_window_handle.h"

#include <optional>

struct SDL_Window;

namespace myvoice
{
// EvoEngine application: owns the engine window/OpenGL context (window::Manager with the SDL
// backend, graphics::opengl::GraphicsAPI), Dear ImGui and the studio state, and runs the frame
// loop (native loop on desktop, emscripten_set_main_loop in the browser).
class StudioApplication final : public core::Application
{
  public:
    Bool Initialize(const core::WindowInfo &window_info) override;
    void Update() override;
    void Destroy() override;

    void Frame();

  private:
    void InitializeStorage();
    void DrawLayout();
    void DrawSidebar();
    void DrawContent();
    void SyncCanvasSize();

    AppContext app;
    std::optional<::window::NativeWindowHandle> window;
    SDL_Window *sdlWindow = nullptr;
    double lastFrameTime = 0.0;
    bool imguiReady = false;
};
} // namespace myvoice
