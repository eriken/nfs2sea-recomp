#pragma once
#include <SDL3/SDL.h>
#include <memory>

namespace win32 {
// Menu and Glide renderers sharing one window consume the same request.
class ScreenshotRequest {
public:
    explicit ScreenshotRequest(SDL_WindowID window);
    bool take();
private:
    struct State;
    std::shared_ptr<State> m_state;
};

bool saveScreenshot(SDL_Surface* surface);
}
