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
                app.set(0x510b6c, 0x13); // First three tracks completed.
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
        app.set(0x510b6c, 0x13);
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
        CHECK(app.get(0x510b7a) == 1 && app.get(0x510b80) == 0);
        CHECK(app.getMemory<uint32_t>(0x510b84) == 0);
        CHECK(app.get(0x510b8f) == 8 && app.get(0x510b98) == 4);
        CHECK(app.get(0x510baa) == 6 && app.get(0x510bb1) == 2);
        // Different destination selections must still be restored from disk.
        app.set(0x510b80, 5);
        app.getMemory<uint32_t>(0x4d54d4) = 0x5108a8;
        app.getMemory<uint16_t>(0x510b68) = 5;
        app.set(0x510b6c, 0x1f);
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

static bool checkTournamentOrder(const std::filesystem::path& root) {
    std::filesystem::create_directory(root);
    win32::File::setDataDirectory(root.string().c_str());
    constexpr unsigned bits[] = {1, 2, 16, 4, 8, 32, 64};
    for (unsigned mask = 0; mask < 127; ++mask) {
        unsigned next = 0;
        while (mask & bits[next]) ++next;
        {
            Fixture app;
            app.gameSession().enterMainMenu(&app);
            app.set(0x510b7a, 1);
            app.set(0x510b80, 6);
            app.getMemory<uint32_t>(0x510b84) = 12345;
            app.getMemory<uint32_t>(0x4d54d4) = 0x5108a8;
            app.set(0x510b6c, mask);
            app.set(0x4d1d2c, 0x20); // Native refresh leaves Location visible.
            { win32::GameSessionMenuUpdate update(&app); }
            CHECK(app.get(0x510b80) == next && app.get(0x4d1d2c) == 0x21);
            CHECK(app.getMemory<uint32_t>(0x510b84) == (next == 6 ? 12345u : 0u));
            app.set(0x510b8f, 8);
            app.gameSession().save(&app);
        }
        Fixture resumed;
        resumed.gameSession().enterMainMenu(&resumed);
        CHECK(resumed.get(0x510b80) == next && resumed.get(0x510b6c) == mask);
        CHECK(resumed.get(0x510b8f) == 8);
    }
    for (unsigned mode : {0u, 2u}) {
        Fixture app;
        app.set(0x510b7a, mode); app.set(0x510b80, 5);
        app.set(0x4d1d2c, mode == 2 ? 1 : 0);
        { win32::GameSessionMenuUpdate update(&app); }
        CHECK(app.get(0x510b80) == 5 && app.get(0x4d1d2c) == (mode == 2 ? 1u : 0u));
    }
    Fixture app;
    app.set(0x510b7a, 1);app.set(0x510b80, 5);
    app.getMemory<uint32_t>(0x4d54d4) = 0x5108a8;
    app.set(0x510b6c, 127);
    app.gameSession().updateTournamentMenu(&app);
    CHECK(app.get(0x510b80) == 5); // Native final-results transition is preserved.
    return true;
}

static bool checkMultiplayerTournaments(const std::filesystem::path& root) {
    std::filesystem::create_directory(root);
    win32::File::setDataDirectory(root.string().c_str());
    {
        Fixture app;
        app.gameSession().enterMainMenu(&app);
        app.set(0x510b7a, 1);app.set(0x510b8f, 8);app.set(0x510d13, 6);
        app.getMemory<uint32_t>(0x4d54d4) = 0x5108a8;
        app.set(0x510b6c, 0x13);app.getMemory<uint16_t>(0x510b68) = 3;
        app.getMemory<uint16_t>(0x510b58) = 21;
        app.gameSession().save(&app);
    }
    auto read = [](const std::filesystem::path& path) {
        std::ifstream stream(path, std::ios::binary);
        return std::vector<char>((std::istreambuf_iterator<char>(stream)), {});
    };
    const auto active = read(root / "session-state.dat");
    const auto bank = read(root / "session-tournament.dat");
    // All native multiplayer connection types obey the Tournament location
    // policy, but neither load nor overwrite the separately saved offline run.
    for (unsigned connection : {1u, 2u, 3u, 4u}) {
        {
            Fixture app;
            app.set(0x510b79, connection);app.set(0x510b7a, 1);
            app.set(0x510b8f, 4);app.set(0x510d13, 2);app.set(0x510b80, 5);
            app.getMemory<uint32_t>(0x4d54d4) = 0x5108a8;
            app.set(0x510b6c, 0x05);app.getMemory<uint16_t>(0x510b68) = 2;
            app.getMemory<uint16_t>(0x510b58) = 10;
            app.gameSession().enterMainMenu(&app);
            CHECK(app.get(0x510b79) == connection && app.get(0x510b80) == 1);
            CHECK(app.get(0x510b8f) == 4 && app.get(0x510d13) == 2);
            CHECK(app.getMemory<uint16_t>(0x510b58) == 10);
            app.set(0x4d1d2c, 0x20);
            { win32::GameSessionMenuUpdate update(&app); }
            CHECK(app.get(0x4d1d2c) == 0x21 && app.get(0x510b80) == 1);
            app.set(0x510b6c, 0x07); // Finish the next track during this live event.
            { win32::GameSessionMenuUpdate update(&app); }
            CHECK(app.get(0x510b80) == 2);
            app.getMemory<uint32_t>(0x56000c) = 0x510b7a;
            CHECK(!app.gameSession().preserveModeChange(&app, 0x560000));
            { win32::GameSessionMenu menu(&app, 0x4d1db0); }
            app.gameSession().save(&app, true);
        }
        CHECK(read(root / "session-state.dat") == active);
        CHECK(read(root / "session-tournament.dat") == bank);
        {
            Fixture offline;
            offline.gameSession().enterMainMenu(&offline);
            CHECK(offline.get(0x510b79) == 0 && offline.get(0x510b80) == 3);
            CHECK(offline.get(0x510b8f) == 8 && offline.get(0x510d13) == 6);
            CHECK(offline.getMemory<uint16_t>(0x510b58) == 21);
        }
    }
    const auto fresh = root / "fresh";
    std::filesystem::create_directory(fresh);
    win32::File::setDataDirectory(fresh.string().c_str());
    {
        Fixture app;
        app.set(0x510b79, 1);app.set(0x510b7a, 1);app.set(0x510b80, 5);
        { win32::GameSessionMenu menu(&app, 0x4d1db0); }
        CHECK(app.get(0x510b80) == 0); // A new multiplayer event starts at track one.
        app.gameSession().save(&app);
    }
    CHECK(std::filesystem::is_empty(fresh));
    return true;
}

int main() {
    const auto root = std::filesystem::temp_directory_path() / ("nfs2sea-session-" + std::to_string(SDL_GetPerformanceCounter()));
    std::filesystem::create_directory(root);
    const bool passed = checkSessions(root) && checkModeSwitches(root / "modes") && checkModeSelectionDefaults(root / "selections") && checkTournamentOrder(root / "order") && checkMultiplayerTournaments(root / "multiplayer");
    std::filesystem::remove_all(root);
    return passed ? 0 : 1;
}
