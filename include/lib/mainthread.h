#pragma once
#include <SDL3/SDL.h>
#include <future>
#include <utility>
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>

namespace win32 {
inline std::mutex s_dispatchMutex;
inline std::condition_variable s_dispatchWake;
inline bool s_dispatchPending = false;
template<class F> auto onMainThread(F&& fn) -> decltype(fn())
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) {
        using R = decltype(fn());
        std::packaged_task<R()> task(std::forward<F>(fn));
        auto result = task.get_future();
        if (!SDL_RunOnMainThread([](void* p) {
            (*static_cast<std::packaged_task<R()>*>(p))();
        }, &task, false)) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Main thread dispatch failed: %s", SDL_GetError());
            std::abort();
        }
        {
            std::lock_guard<std::mutex> lock(s_dispatchMutex);
            s_dispatchPending = true;
        }
        s_dispatchWake.notify_one();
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
        {
            std::lock_guard<std::mutex> lock(s_dispatchMutex);
            finished.store(true);
        }
        s_dispatchWake.notify_one();
    });
    while (!finished.load()) {
        {
            std::unique_lock<std::mutex> lock(s_dispatchMutex);
            s_dispatchWake.wait_for(lock, std::chrono::milliseconds(1), [&] {
                return s_dispatchPending || finished.load();
            });
            s_dispatchPending = false;
        }
        SDL_PumpEvents();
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
