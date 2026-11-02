#pragma once
#include <SDL3/SDL.h>
#include <future>
#include <utility>
#include <atomic>
#include <thread>

namespace win32 {
template<class F> auto onMainThread(F&& fn) -> decltype(fn())
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) {
        using R = decltype(fn());
        std::packaged_task<R()> task(std::forward<F>(fn));
        auto result = task.get_future();
        if (!SDL_RunOnMainThread([](void* p) {
            (*static_cast<std::packaged_task<R()>*>(p))();
        }, &task, true)) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Main thread dispatch failed: %s", SDL_GetError());
            std::abort();
        }
        return result.get();
    }
#endif
    return fn();
}
// Keep dispatch alive until the worker callable AND its local destructors finish.
template<class F> void runWithMainThreadPump(F&& fn)
{
    std::atomic<bool> finished{false};
    std::thread worker([&] {
        fn();
        finished.store(true);
    });
    while (!finished.load()) {
        SDL_PumpEvents();
        SDL_Delay(1);
    }
    worker.join();
}
inline bool waitGuestEvent(SDL_Event* event)
{
#ifdef __APPLE__
    for (;;) {
        int count = SDL_PeepEvents(event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST);
        if (count > 0) return true;
        if (count < 0) return false;
        SDL_Delay(1);
    }
#else
    return SDL_WaitEvent(event);
#endif
}
}
