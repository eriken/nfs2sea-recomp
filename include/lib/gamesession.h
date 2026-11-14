#ifndef LIB_GAMESESSION_H_
#define LIB_GAMESESSION_H_

#include <array>
#include <cstdint>
#include <filesystem>

namespace win32 {
class WinApplication;

// Only used by the supported executable's frontend hooks, on the game thread.
class GameSession {
public:
    void enterMainMenu(WinApplication* app);
    void save(WinApplication* app, bool advanceKnockout = false);
    bool preserveModeChange(WinApplication* app, uint32_t option);
    void afterMenu(WinApplication* app);
private:
    bool restore(WinApplication* app, const std::filesystem::path& path, int expectedMode = -1);
    bool m_ready = false;
    bool m_modeEditing = false;
    std::array<uint8_t, 39> m_modeSelections{};
    std::filesystem::path m_path;
};

class GameSessionMenu {
public:
    GameSessionMenu(WinApplication* app, uint32_t menu);
    ~GameSessionMenu();
private:
    WinApplication* m_app;
    bool m_save;
};
}
#endif
