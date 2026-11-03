#include <SDL3/SDL_main.h>
#include <lib/file.h>
#include <nfs2sea.h>
#include <string>
#include <lib/mainthread.h>
#include <filesystem>
#include <cstdio>

static std::string getExeDirectory(const char* argv0)
{
#ifdef __APPLE__
    if (const char* base = SDL_GetBasePath()) {
        auto data = (std::filesystem::path(base) / "../../../GameData").lexically_normal();
        if (std::filesystem::is_directory(data)) return data.string();
    }
#endif
    std::string path(argv0);
    for (auto& c : path)
        if (c == '\\') c = '/';
    auto pos = path.rfind('/');
    if (pos != std::string::npos)
        return path.substr(0, pos + 1);
    return "./";
}

int main(int argc, char* argv[])
{
    std::string logPath = getExeDirectory(argv[0]) + "/startup.log";
    if (argc == 1) std::freopen(logPath.c_str(), "w", stderr);
    if (argc >= 3)
    {
        win32::File::setDataDirectory(argv[1]);
        win32::File::setCdDirectory(argv[2]);
    }
    else if (argc == 2)
    {
        win32::File::setDataDirectory(argv[1]);
        win32::File::setCdDirectory(argv[1]);
    }
    else
    {
        std::string exeDir = getExeDirectory(argv[0]);
        win32::File::setDataDirectory(exeDir.c_str());
        win32::File::setCdDirectory(exeDir.c_str());
    }
#ifdef __APPLE__
    // Use desktop-sized borderless fullscreen rather than a separate Cocoa
    // Space, so normal app activation restores the same visible game window.
    SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_WINDOW_ALLOW_TOPMOST, "0");
#endif
    if (!SDL_Init(SDL_INIT_EVENTS|SDL_INIT_VIDEO|SDL_INIT_AUDIO|SDL_INIT_JOYSTICK)) {
        SDL_Log("SDL initialization failed: %s", SDL_GetError());
        return 1;
    }
#ifdef __APPLE__
    win32::runWithMainThreadPump([&] {
        nfs2sea::Application app(argv[0]);
        app.execute();
    });
#else
    {
        nfs2sea::Application app(argv[0]);
        app.execute();
    }
#endif
    SDL_Quit();
    return 0;
}
