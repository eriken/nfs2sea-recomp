#include <lib/mainthread.h>
#include <cstdlib>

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
    SDL_Quit();
}
