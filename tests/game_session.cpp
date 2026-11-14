#include <lib/gamesession.h>
#include <lib/winapp.h>
#include <lib/file.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

struct Fixture : win32::WinApplication {
    Fixture() : WinApplication("session-test", 0x400000, {{nullptr, 0x400000, 0x180000}}) {}
    void set(unsigned address, unsigned value) { getMemory<uint8_t>(address) = uint8_t(value); }
    unsigned get(unsigned address) { return getMemory<uint8_t>(address); }
};
#define CHECK(condition) do { if (!(condition)) { std::cerr << "Session check failed at line " << __LINE__ << '\n'; return false; } } while (false)

static bool checkSessions(const std::filesystem::path& root) {
    win32::File::setDataDirectory(root.string().c_str());
    const auto file = root / "session-state.dat";
    for (unsigned mode : {0u, 1u, 2u}) {
        std::filesystem::remove(file);
        {
            Fixture app;
            app.gameSession().save(&app);
            CHECK(!std::filesystem::exists(file)); // Startup cannot overwrite a save.
            app.gameSession().enterMainMenu(&app);
            app.set(0x510b7a, mode);
            app.set(0x510b80, 3); // Current track/round.
            app.set(0x510b8f, 8); // Chosen car.
            app.set(0x510b90, 4); // Car color.
            app.set(0x510d12, 7); // Opponent count.
            app.set(0x510d13, 2); // Opponent car type.
            app.set(0x510d6a, 6); // Opponent roster.
            if (mode == 1) {
                app.getMemory<uint32_t>(0x4d54d4) = 0x5108a8;
                app.getMemory<uint16_t>(0x510b68) = 3; // Tournament round.
                app.getMemory<uint16_t>(0x510b58) = 21; // Championship points.
                app.set(0x5108a0, 5); // Standings order.
                app.getMemory<uint32_t>(0x510a54) = 0xdeadbeef; // Embedded handle.
            }
            if (mode == 2) {
                app.getMemory<uint32_t>(0x4d54d8) = 0x510e32;
                app.getMemory<uint16_t>(0x510e34) = 1;
                app.set(0x510e44, 6);
            }
            { win32::GameSessionMenu menu(&app, 0x4d1db0); }
            CHECK(std::filesystem::file_size(file) > 700);
        }
        {
            Fixture app; // A fresh game process, with different runtime handles.
            app.getMemory<uint32_t>(0x510d18) = 0x12345678;
            app.getMemory<uint16_t>(0x510d06) = 0x1357;
            app.set(0x510bcc, 99);
            app.gameSession().enterMainMenu(&app);
            CHECK(app.get(0x510b7a) == mode && app.get(0x510b80) == 3);
            CHECK(app.get(0x510b8f) == 8 && app.get(0x510b90) == 4);
            CHECK(app.get(0x510d12) == 7 && app.get(0x510d13) == 2 && app.get(0x510d6a) == 6);
            CHECK(app.getMemory<uint32_t>(0x510d18) == 0x12345678);
            CHECK(app.getMemory<uint16_t>(0x510d06) == 0x1357 && app.get(0x510bcc) == 99);
            CHECK(app.getMemory<uint32_t>(0x4d54d4) == (mode == 1 ? 0x5108a8u : 0u));
            CHECK(app.getMemory<uint32_t>(0x4d54d8) == (mode == 2 ? 0x510e32u : 0u));
            if (mode == 1) {
                CHECK(app.getMemory<uint16_t>(0x510b68) == 3 && app.getMemory<uint16_t>(0x510b58) == 21);
                CHECK(app.get(0x5108a0) == 5 && app.getMemory<uint32_t>(0x510a54) == 0);
            }
            if (mode == 2) CHECK(app.getMemory<uint16_t>(0x510e34) == 1 && app.get(0x510e44) == 6);
            app.set(0x510b8f, 2);
            app.gameSession().enterMainMenu(&app);
            CHECK(app.get(0x510b8f) == 2); // Opening menus again must not reload.
            app.getMemory<uint32_t>(0x4d54d4) = 0;
            app.getMemory<uint32_t>(0x4d54d8) = 0;
            app.gameSession().save(&app); // Explicitly abandoned event stays abandoned.
        }
        {
            Fixture app;
            app.gameSession().enterMainMenu(&app);
            CHECK(app.get(0x510b7a) == mode && app.get(0x510b8f) == 2);
            CHECK(app.getMemory<uint32_t>(0x4d54d4) == 0 && app.getMemory<uint32_t>(0x4d54d8) == 0);
            app.set(0x510b79, 2); // Multiplayer must not overwrite the offline save.
            app.set(0x510b8f, 10);
            app.gameSession().save(&app);
        }
        { Fixture app; app.gameSession().enterMainMenu(&app); CHECK(app.get(0x510b8f) == 2); }
    }
    // A results save advances the knockout exactly once; a pre-race save does
    // not. Eliminating the local player ends the event via the native rule.
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        app.set(0x510b79, 0);
        app.set(0x510b7a, 2);
        app.set(0x510b80, 3);
        app.getMemory<uint32_t>(0x4d54d8) = 0x510e32;
        app.getMemory<uint16_t>(0x510e32) = 1;
        app.gameSession().save(&app, true);
    }
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        CHECK(app.get(0x510b80) == 4 && app.get(0x510b7a) == 2);
        app.gameSession().save(&app);
    }
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        CHECK(app.get(0x510b80) == 4);
        app.getMemory<uint16_t>(0x510e32) = 0;
        app.gameSession().save(&app, true);
    }
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        CHECK(app.get(0x510b7a) == 0 && app.getMemory<uint32_t>(0x4d54d8) == 0);
    }
    std::ifstream stream(file, std::ios::binary);
    std::vector<char> valid((std::istreambuf_iterator<char>(stream)), {});
    for (unsigned damage : {0u, 1u, 2u, 3u}) {
        auto record = valid;
        if (damage == 0) record.resize(30);
        if (damage == 1) record.back() ^= 1;
        if (damage == 2) record[7] = 99;
        if (damage == 3) record.push_back(0);
        { std::ofstream output(file, std::ios::binary | std::ios::trunc); output.write(record.data(), record.size()); }
        Fixture app;
        app.set(0x510b8f, 11);
        app.gameSession().enterMainMenu(&app);
        CHECK(app.get(0x510b8f) == 11 && app.getMemory<uint32_t>(0x4d54d4) == 0);
    }
    return true;
}

static bool switchMode(Fixture& app, unsigned mode) {
    app.getMemory<uint32_t>(0x56000c) = 0x510b7a;
    CHECK(app.gameSession().preserveModeChange(&app, 0x560000));
    app.set(0x510b7a, mode);
    // Native callbacks may clear the event while applying a selection.
    app.getMemory<uint32_t>(0x4d54d4) = 0;
    app.getMemory<uint32_t>(0x4d54d8) = 0;
    app.gameSession().afterMenu(&app);
    return true;
}

static bool checkModeSwitches(const std::filesystem::path& root) {
    std::filesystem::create_directory(root);
    win32::File::setDataDirectory(root.string().c_str());
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        app.set(0x510b8f, 2); // Single Race has its own chosen car/opponents.
        app.set(0x510d13, 4);
        app.gameSession().save(&app);
        CHECK(switchMode(app, 1));
        app.set(0x510b8f, 8);
        app.set(0x510d13, 1);
        app.getMemory<uint32_t>(0x4d54d4) = 0x5108a8;
        app.getMemory<uint16_t>(0x510b68) = 3;
        app.getMemory<uint16_t>(0x510b58) = 21;
        app.set(0x5108a0, 5);
        CHECK(switchMode(app, 0));
        CHECK(app.get(0x510b8f) == 2 && app.get(0x510d13) == 4);
        CHECK(app.getMemory<uint32_t>(0x4d54d4) == 0);
    }
    {
        Fixture app; // Relaunch in Single Race, then return to the tournament.
        app.gameSession().enterMainMenu(&app);
        CHECK(app.get(0x510b7a) == 0 && app.get(0x510b8f) == 2);
        CHECK(switchMode(app, 1));
        CHECK(app.get(0x510b8f) == 8 && app.get(0x510d13) == 1);
        CHECK(app.getMemory<uint32_t>(0x4d54d4) == 0x5108a8);
        CHECK(app.getMemory<uint16_t>(0x510b68) == 3 && app.getMemory<uint16_t>(0x510b58) == 21);
        CHECK(app.get(0x5108a0) == 5);
        CHECK(switchMode(app, 2));
        CHECK(app.getMemory<uint32_t>(0x4d54d4) == 0);
        app.set(0x510b8f, 4);
        app.set(0x510b80, 2);
        app.getMemory<uint32_t>(0x4d54d8) = 0x510e32;
        app.getMemory<uint16_t>(0x510e32) = 1;
        app.getMemory<uint16_t>(0x510e34) = 0;
        app.getMemory<uint16_t>(0x510e36) = 1;
        CHECK(switchMode(app, 0));
        CHECK(app.get(0x510b8f) == 2 && app.getMemory<uint32_t>(0x4d54d8) == 0);
    }
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        CHECK(switchMode(app, 2));
        CHECK(app.get(0x510b8f) == 4 && app.get(0x510b80) == 2);
        CHECK(app.getMemory<uint32_t>(0x4d54d8) == 0x510e32);
        CHECK(app.getMemory<uint16_t>(0x510e34) == 0 && app.getMemory<uint16_t>(0x510e36) == 1);
        CHECK(switchMode(app, 1));
        CHECK(app.getMemory<uint16_t>(0x510b58) == 21 && app.get(0x510b8f) == 8);
        // Cycling modes in a draft, then cancelling, retains the committed event.
        app.getMemory<uint32_t>(0x56000c) = 0x510b7a;
        CHECK(app.gameSession().preserveModeChange(&app, 0x560000));
        app.set(0x510b7a, 0);
        CHECK(app.gameSession().preserveModeChange(&app, 0x560000));
        app.set(0x510b7a, 1); // Native Cancel rolls back the configuration first.
        app.gameSession().afterMenu(&app);
        CHECK(app.getMemory<uint16_t>(0x510b58) == 21 && app.get(0x510b8f) == 8);
        // An explicit reset within Tournament is still respected.
        app.getMemory<uint32_t>(0x4d54d4) = 0;
        app.gameSession().afterMenu(&app);
        app.gameSession().save(&app);
        CHECK(switchMode(app, 0));
        CHECK(switchMode(app, 1));
        CHECK(app.getMemory<uint32_t>(0x4d54d4) == 0);
    }
    return true;
}

static bool checkModeSelectionDefaults(const std::filesystem::path& root) {
    std::filesystem::create_directory(root);
    win32::File::setDataDirectory(root.string().c_str());
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        app.set(0x510b7a, 0);
        app.set(0x510b80, 3);
        app.getMemory<uint32_t>(0x510b84) = 12345;
        app.set(0x510b8f, 8);
        app.set(0x510b98, 4);
        app.set(0x510baa, 6);
        app.set(0x510bb1, 2);
        app.getMemory<uint32_t>(0x56000c) = 0x510b7a;
        CHECK(app.gameSession().preserveModeChange(&app, 0x560000));
        // Reproduce the native mode handler installing its default selections.
        app.set(0x510b7a, 1);
        app.set(0x510b80, 0);
        app.getMemory<uint32_t>(0x510b84) = 0;
        app.set(0x510b8f, 0);
        app.set(0x510b98, 0);
        app.set(0x510baa, 0);
        app.set(0x510bb1, 0);
        app.gameSession().afterMenu(&app);
        CHECK(app.get(0x510b7a) == 1 && app.get(0x510b80) == 3);
        CHECK(app.getMemory<uint32_t>(0x510b84) == 12345);
        CHECK(app.get(0x510b8f) == 8 && app.get(0x510b98) == 4);
        CHECK(app.get(0x510baa) == 6 && app.get(0x510bb1) == 2);
        // Different destination selections must still be restored from disk.
        app.set(0x510b80, 5);
        app.set(0x510b8f, 9);
        app.gameSession().save(&app);
        CHECK(switchMode(app, 0));
        CHECK(app.get(0x510b80) == 3 && app.get(0x510b8f) == 8);
        CHECK(switchMode(app, 1));
        CHECK(app.get(0x510b80) == 5 && app.get(0x510b8f) == 9);
        // Invalid/missing destination records cannot trigger a default reset.
        { std::ofstream broken(root / "session-knockout.dat"); broken << "partial"; }
        CHECK(app.gameSession().preserveModeChange(&app, 0x560000));
        app.set(0x510b7a, 2);
        app.set(0x510b80, 0);
        app.set(0x510b8f, 0);
        app.gameSession().afterMenu(&app);
        CHECK(app.get(0x510b80) == 5 && app.get(0x510b8f) == 9);
    }
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        CHECK(app.get(0x510b7a) == 2 && app.get(0x510b80) == 5 && app.get(0x510b8f) == 9);
    }
    return true;
}

int main() {
    const auto root = std::filesystem::temp_directory_path() / ("nfs2sea-session-" + std::to_string(SDL_GetPerformanceCounter()));
    std::filesystem::create_directory(root);
    const bool passed = checkSessions(root) && checkModeSwitches(root / "modes") && checkModeSelectionDefaults(root / "selections");
    std::filesystem::remove_all(root);
    return passed ? 0 : 1;
}
