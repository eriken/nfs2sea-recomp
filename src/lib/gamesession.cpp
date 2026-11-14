#include <lib/gamesession.h>
#include <lib/winapp.h>
#include <lib/file.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <vector>

namespace win32 {
namespace {
// Front.c's race configuration, excluding the network/device handles that are
// deliberately reset at startup. The last range holds the opponent roster.
struct Range { uint32_t address; size_t size; };
constexpr Range settings[] = {{0x510b74, 0x56}, {0x510d12, 4}, {0x510d6a, 0xb2}};
// Track selection and its cached record, plus both players' models/colors.
// Keep these across a first-time mode change instead of the native defaults.
constexpr Range selections[] = {{0x510b80, 1}, {0x510b84, 4}, {0x510b8f, 0x11}, {0x510baa, 0x11}};
constexpr uint32_t tournamentPointer = 0x4d54d4, tournament = 0x5108a8;
constexpr uint32_t knockoutPointer = 0x4d54d8, knockout = 0x510e32;
constexpr size_t tournamentSize = 0x2c8;
constexpr size_t settingsSize = 0x56 + 4 + 0xb2;
constexpr size_t payloadSize = settingsSize + 1 + 8 + tournamentSize + 1 + 0x12 + 9;
constexpr std::array<uint8_t, 8> magic = {'N','F','S','2','S','E','S',1};
using Payload = std::array<uint8_t, payloadSize>;

uint32_t checksum(const Payload& data) {
    uint32_t hash = 2166136261u;
    for (auto byte : data) hash = (hash ^ byte) * 16777619u;
    return hash;
}
void append32(std::vector<uint8_t>& data, uint32_t value) {
    for (unsigned i = 0; i != 4; ++i) data.push_back(uint8_t(value >> (8 * i)));
}
uint32_t read32(const uint8_t* data) {
    uint32_t value = 0;
    for (unsigned i = 0; i != 4; ++i) value |= uint32_t(data[i]) << (8 * i);
    return value;
}
std::filesystem::path modePath(const std::filesystem::path& session, unsigned mode) {
    constexpr const char* names[] = {"session-single-race.dat", "session-tournament.dat", "session-knockout.dat"};
    return session.parent_path() / names[mode];
}
void writeRecord(const std::filesystem::path& path, const std::vector<uint8_t>& record) {
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(record.data()), record.size());
        stream.close();
        if (!stream) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Could not save race session: %s", path.filename().string().c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Could not replace race session: %s", error.message().c_str());
}
void copyFrom(WinApplication* app, uint8_t*& out, uint32_t address, size_t size) {
    std::memcpy(out, &app->getMemory<uint8_t>(address), size);
    out += size;
}
void copyTo(WinApplication* app, const uint8_t*& in, uint32_t address, size_t size) {
    std::memcpy(&app->getMemory<uint8_t>(address), in, size);
    in += size;
}
}

void GameSession::enterMainMenu(WinApplication* app) {
    if (m_ready) return;
    m_ready = true;
    m_path = std::filesystem::path(File::getDataDirectory()) / "session-state.dat";
    // Multiplayer uses only its live setup and standings, never an offline bank.
    if (app->getMemory<uint8_t>(0x510b79) == 0) restore(app, m_path);
    selectTournamentTrack(app);
}

bool GameSession::restore(WinApplication* app, const std::filesystem::path& path, int expectedMode) {
    std::ifstream stream(path, std::ios::binary);
    // Read a bounded, versioned record. A partial/foreign save changes nothing.
    std::array<uint8_t, magic.size() + 4 + payloadSize> record{};
    if (!stream.read(reinterpret_cast<char*>(record.data()), record.size()) ||
        stream.peek() != std::char_traits<char>::eof() ||
        !std::equal(magic.begin(), magic.end(), record.begin())) return false;
    Payload payload;
    std::memcpy(payload.data(), record.data() + magic.size() + 4, payload.size());
    if (checksum(payload) != read32(record.data() + magic.size())) return false;
    // Connection type must be local, and only the three racing modes apply.
    if (payload[5] != 0 || payload[6] > 2) return false;
    if (expectedMode >= 0 && payload[6] != expectedMode) return false;
    const auto tournamentFlag = payload[settingsSize];
    const auto knockoutFlag = payload[settingsSize + 1 + 8 + tournamentSize];
    if (tournamentFlag > 1 || knockoutFlag > 2 ||
        (tournamentFlag && payload[6] != 1) || (knockoutFlag && payload[6] != 2)) return false;
    const uint8_t* in = payload.data();
    for (auto range : settings) copyTo(app, in, range.address, range.size);
    ++in;
    copyTo(app, in, 0x5108a0, 8);
    copyTo(app, in, tournament, tournamentSize);
    ++in;
    copyTo(app, in, knockout, 0x12);
    copyTo(app, in, 0x510e44, 9);
    // Reconstruct known static game addresses; never read pointers from disk.
    app->getMemory<uint32_t>(tournamentPointer) = tournamentFlag ? tournament : 0;
    app->getMemory<uint32_t>(knockoutPointer) = knockoutFlag ? knockout : 0;
    // Front.c advances a knockout only after leaving its results dispatcher.
    // A save taken there must perform that same transition once on restoration.
    if (knockoutFlag == 2) {
        if (app->getMemory<uint16_t>(knockout) != 0) {
            ++app->getMemory<uint8_t>(0x510b80);
        } else {
            app->getMemory<uint32_t>(knockoutPointer) = 0;
            app->getMemory<uint8_t>(0x510b7a) = expectedMode == 2 ? 2 : 0;
            app->getMemory<uint8_t>(0x510b80) = 0;
        }
    }
    SDL_Log("Restored last race setup and event progress");
    return true;
}

void GameSession::save(WinApplication* app, bool advanceKnockout) {
    if (!m_ready || m_modeEditing || app->getMemory<uint8_t>(0x510b79) != 0 ||
        app->getMemory<uint8_t>(0x510b7a) > 2) return;
    selectTournamentTrack(app);
    Payload payload{};
    auto out = payload.data();
    for (auto range : settings) copyFrom(app, out, range.address, range.size);
    const unsigned mode = app->getMemory<uint8_t>(0x510b7a);
    const bool hasTournament = mode == 1 &&
        app->getMemory<uint32_t>(tournamentPointer) == tournament &&
        app->getMemory<uint16_t>(tournament + 0x2c0) <= 6;
    *out++ = hasTournament;
    if (hasTournament) {
        copyFrom(app, out, 0x5108a0, 8);
        copyFrom(app, out, tournament, tournamentSize);
        // The embedded native configuration includes a process-local network
        // handle. Native .tou files contain it too; ours always removes it.
        const auto offset = settingsSize + 1 + 8 + 4;
        payload[offset + 9] = 0;
        std::memset(payload.data() + offset + 0x1a8, 0, 4);
    } else out += 8 + tournamentSize;
    const bool hasKnockout = mode == 2 &&
        app->getMemory<uint32_t>(knockoutPointer) == knockout;
    *out++ = hasKnockout ? (advanceKnockout ? 2 : 1) : 0;
    if (hasKnockout) {
        copyFrom(app, out, knockout, 0x12);
        copyFrom(app, out, 0x510e44, 9);
    }
    std::vector<uint8_t> record(magic.begin(), magic.end());
    append32(record, checksum(payload));
    record.insert(record.end(), payload.begin(), payload.end());
    // Saving another mode must never replace a suspended event's record.
    writeRecord(modePath(m_path, mode), record);
    writeRecord(m_path, record);
}

bool GameSession::preserveModeChange(WinApplication* app, uint32_t option) {
    if (!m_ready || app->getMemory<uint8_t>(0x510b79) != 0 ||
        app->getMemory<uint32_t>(option + 12) != 0x510b7a) return false;
    // Called before the original guard's abandon-tournament dialog and reset.
    // Repeated left/right edits are drafts; retain the original committed mode.
    if (!m_modeEditing) {
        auto out = m_modeSelections.data();
        for (auto range : selections) copyFrom(app, out, range.address, range.size);
        save(app);
    }
    m_modeEditing = true;
    return true;
}

void GameSession::afterMenu(WinApplication* app) {
    if (!m_modeEditing) return;
    m_modeEditing = false;
    const unsigned mode = app->getMemory<uint8_t>(0x510b7a);
    if (app->getMemory<uint8_t>(0x510b79) != 0 || mode > 2) return;
    // The dispatcher has already applied Done or rolled back Cancel. Restore
    // only that committed mode, before it takes its next submenu backup.
    app->getMemory<uint32_t>(tournamentPointer) = 0;
    app->getMemory<uint32_t>(knockoutPointer) = 0;
    // Native mode edits can reset the car and track before Done is applied.
    // Retain the pre-edit choices unless a valid destination save replaces them.
    const auto* selection = m_modeSelections.data();
    for (auto range : selections) copyTo(app, selection, range.address, range.size);
    restore(app, modePath(m_path, mode), int(mode));
    save(app);
}

void GameSession::selectTournamentTrack(WinApplication* app) {
    if (m_modeEditing || app->getMemory<uint8_t>(0x510b7a) != 1) return;
    unsigned next = 0;
    if (app->getMemory<uint32_t>(tournamentPointer) == tournament) {
        // The native display order (407150) and results mask (413660) have
        // different indices. Scan unfinished tracks in the existing order,
        // including saves made when tracks could be chosen out of order.
        constexpr uint8_t completedBits[] = {0x01, 0x02, 0x10, 0x04, 0x08, 0x20, 0x40};
        const auto completed = app->getMemory<uint8_t>(tournament + 0x2c4);
        while (next < 7 && (completed & completedBits[next])) ++next;
        // Leave the final results/completion transition to the original game.
        if (next == 7) return;
    }
    if (app->getMemory<uint8_t>(0x510b80) != next) {
        app->getMemory<uint8_t>(0x510b80) = uint8_t(next);
        app->getMemory<uint32_t>(0x510b84) = 0; // Rebuilt by the native race setup.
    }
}

void GameSession::updateTournamentMenu(WinApplication* app) {
    if (app->getMemory<uint8_t>(0x510b7a) != 1) return;
    // Same hidden-item flag used by Knockout, without changing its rules.
    app->getMemory<uint8_t>(0x4d1d2c) |= 1;
    selectTournamentTrack(app);
}

GameSessionMenuUpdate::~GameSessionMenuUpdate() {
    m_app->gameSession().updateTournamentMenu(m_app);
}

GameSessionMenu::GameSessionMenu(WinApplication* app, uint32_t menu)
    : m_app(app), m_save(menu == 0x4d1db0 || menu == 0x4d1c7c) {
    if (menu == 0x4d1db0) app->gameSession().enterMainMenu(app);
}
GameSessionMenu::~GameSessionMenu() {
    if (m_save) m_app->gameSession().save(m_app);
}
}
