#include <lib/screenshot.h>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <map>
#include <mutex>
#include <sstream>

namespace win32 {
struct ScreenshotRequest::State {
    SDL_WindowID window;
    std::atomic<bool> requested{false};
    explicit State(SDL_WindowID id) : window(id) {
        if (!SDL_AddEventWatch(watch,this))
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"Screenshot shortcut unavailable: %s",SDL_GetError());
    }
    ~State() { SDL_RemoveEventWatch(watch,this); }
    static bool SDLCALL watch(void* data, SDL_Event* event) {
        auto& state=*static_cast<State*>(data);
        // Event watches also see keys when DirectInput consumes game input.
        // Only set a flag here: watches can run off the main thread.
        if (event->type==SDL_EVENT_KEY_DOWN && event->key.windowID==state.window &&
            event->key.scancode==SDL_SCANCODE_TAB && !event->key.repeat &&
            !(event->key.mod & (SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI)))
            state.requested.store(true);
        return true;
    }
};

ScreenshotRequest::ScreenshotRequest(SDL_WindowID window)
{
    static std::mutex mutex;
    static std::map<SDL_WindowID,std::weak_ptr<State>> states;
    std::lock_guard<std::mutex> lock(mutex);
    for (auto it=states.begin();it!=states.end();)
        if (it->second.expired()) it=states.erase(it); else ++it;
    m_state=states[window].lock();
    if (!m_state) states[window]=m_state=std::make_shared<State>(window);
}

bool ScreenshotRequest::take() { return m_state->requested.exchange(false); }

bool saveScreenshot(SDL_Surface* surface)
{
    namespace fs=std::filesystem;
    fs::path directory;
    if (const char* overridePath=SDL_getenv("NFS2SEA_SCREENSHOT_DIRECTORY")) {
        directory=overridePath; // Also permits isolated regression tests.
    } else {
        const char* pictures=SDL_GetUserFolder(SDL_FOLDER_PICTURES);
        if (!pictures) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"Screenshot failed: %s",SDL_GetError());
            return false;
        }
        directory=fs::path(pictures)/"NFS II SE";
    }
    std::error_code error;
    fs::create_directories(directory,error);
    if (error) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"Screenshot folder unavailable: %s",error.message().c_str());
        return false;
    }
    const auto now=std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local,&now);
#else
    localtime_r(&now,&local);
#endif
    std::ostringstream prefix;
    prefix<<"NFS II SE "<<std::put_time(&local,"%Y-%m-%d %H.%M.%S");
    // Exclusive creation protects earlier captures, including another running
    // game instance taking a screenshot in the same second.
    for (unsigned index=1;index<=10000;++index) {
        const fs::path path=directory/(prefix.str()+"-"+std::to_string(index)+".png");
        SDL_IOStream* stream=SDL_IOFromFile(path.string().c_str(),"wbx");
        if (!stream) {
            if (fs::exists(path,error) && !error) continue;
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"Screenshot failed: %s",SDL_GetError());
            return false;
        }
        if (!SDL_SavePNG_IO(surface,stream,true)) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"Screenshot failed: %s",SDL_GetError());
            fs::remove(path,error);
            return false;
        }
        SDL_Log("Screenshot saved: %s",path.string().c_str());
        return true;
    }
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"Screenshot failed: too many captures with the same timestamp");
    return false;
}
}
