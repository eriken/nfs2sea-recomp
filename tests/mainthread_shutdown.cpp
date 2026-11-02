#include <lib/mainthread.h>
#include <cstdlib>
#include <cstdio>

int main()
{
    if (!SDL_Init(SDL_INIT_EVENTS)) return 1;
    for (int iteration = 0; iteration < 20; ++iteration) {
        bool destroyed = false;
        win32::runWithMainThreadPump([&] {
            struct Resource {
                bool& destroyed;
                ~Resource() {
                    win32::onMainThread([&] {
                        if (!SDL_IsMainThread()) std::abort();
                        destroyed = true;
                    });
                }
            } resource{destroyed};
        });
        if (!destroyed) return 2;
    }
    unsigned completed = 0;
    const auto started = SDL_GetTicksNS();
    win32::runWithMainThreadPump([&] {
        for (unsigned i=0; i<400; ++i) {
            win32::onMainThread([&] {
                if (!SDL_IsMainThread() || completed != i) std::abort();
                ++completed;
            });
        }
    });
    if (completed != 400) return 3;
    std::printf("400 sequential main-thread callbacks: %.2f ms\n", double(SDL_GetTicksNS()-started)/1e6);
    SDL_Quit();
}
