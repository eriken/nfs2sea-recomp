#include <lib/gamepad.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <vector>


namespace win32
{

static x86::reg32 s_kbPoll = 0;
static GamepadState s_state;
static bool s_menuConfirm;
static bool s_menuBack;
static std::vector<Gamepad*> s_gamepads;
static constexpr int s_legacyBackButton = 6;
static constexpr std::array s_triggerAxes{SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};

namespace
{
// The game polls devices from its worker and synthesizes menu input on the
// SDL thread. Keep the device list and SDL handles stable across either read.
struct JoystickLock
{
    JoystickLock() { SDL_LockJoysticks(); }
    ~JoystickLock() { SDL_UnlockJoysticks(); }
};

void updateMenuKey(bool pressed, bool& previous, SDL_Keycode key, SDL_Scancode scancode)
{
    if (pressed == previous)
        return;
    previous = pressed;
    SDL_Event event{};
    event.type = pressed ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.key = key;
    event.key.scancode = scancode;
    event.key.down = pressed;
    SDL_PushEvent(&event);
}
}

void Input::poll(bool suppressMenuKeys)
{
    SDL_UpdateJoysticks();
    JoystickLock lock;
    if (suppressMenuKeys)
        s_kbPoll = 3;
}

void Gamepad::updateKeys()
{
    SDL_UpdateJoysticks();
    JoystickLock lock;

    GamepadState state{};
    bool confirm = false;
    bool back = false;
    if (s_kbPoll > 0)
        --s_kbPoll;
    else if (!s_gamepads.empty())
    {
        Gamepad* pad = s_gamepads.front();
        state = pad->getState();
        confirm = pad->getMenuConfirm();
        back = pad->m_legacyBackAvailable && (state.buttons & (x86::reg64{1} << s_legacyBackButton));
    }

    for (x86::reg32 axis = 0; axis < std::size(state.axes); ++axis)
    {
        if (state.axes[axis] != s_state.axes[axis])
        {
            SDL_Event event{};
            event.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
            event.jaxis.axis = axis;
            event.jaxis.value = state.axes[axis];
            SDL_PushEvent(&event);
        }
    }
    updateMenuKey(confirm, s_menuConfirm, SDLK_RETURN, SDL_SCANCODE_RETURN);
    updateMenuKey(back, s_menuBack, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
    s_state = state;
}

// Called at the start of every native menu iteration, before rendering can
// synthesize keyboard events for the same controller movement. Fresh presses
// bypass the native timer; held input keeps the game's repeat.
bool Gamepad::menuInputPressed()
{
    // Native menus read the pad directly. Keep rendered frames from also
    // injecting arrows/Enter, including menus that never call DirectInput::Poll.
    Input::poll(true);
    JoystickLock lock;
    bool pressed = false;
    for (Gamepad* pad : s_gamepads)
    {
        const auto state = pad->getState();
        const bool confirm = pad->getMenuConfirm();
        if (confirm && !pad->m_menuConfirmPressed)
            pressed = true;
        pad->m_menuConfirmPressed = confirm;
        for (unsigned axis = 0; axis < 2; ++axis)
        {
            const int direction = pad->m_menuAxes[axis].update(state.axes[axis]);
            if (direction && direction != pad->m_menuDirections[axis])
                pressed = true;
            pad->m_menuDirections[axis] = direction;
        }
    }
    return pressed;
}

bool Gamepad::isMenuConfirmPressed(x86::reg32 gamepadIndex)
{
    JoystickLock lock;
    for (Gamepad* pad : s_gamepads)
    {
        if (pad->m_index == gamepadIndex)
        {
            pad->refreshJoystick();
            return pad->getMenuConfirm();
        }
    }
    return false;
}

bool Gamepad::getMenuConfirm() const
{
    if (m_gamepad)
        return SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_SOUTH);
    return m_joystick && SDL_GetJoystickButton(m_joystick, 0);
}

x86::reg32 Input::getButtonCount() const
{
    return 0;
}

x86::reg32 Input::getAxesCount() const
{
    return 0;
}

Gamepad::Gamepad(x86::reg32 gamepadIndex)
    :   m_index(gamepadIndex)
{
    JoystickLock lock;
    SDL_SetJoystickEventsEnabled(false);
    SDL_SetGamepadEventsEnabled(false);
    s_gamepads.push_back(this);
    refreshJoystick();
}

Gamepad::~Gamepad()
{
    JoystickLock lock;
    s_gamepads.erase(std::find(s_gamepads.begin(), s_gamepads.end(), this));
    closeJoystick();
}

x86::reg32 Gamepad::getCount()
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    SDL_free(ids);
    // NFS enumerates once and resets saved controls if it finds no joysticks.
    // Keep its first device available even when the physical pad is offline.
    return std::clamp(count, 1, 16);
}

x86::reg32 Gamepad::getButtonCount() const
{
    JoystickLock lock;
    return m_joystick ? m_buttonCount : directInputButtonCount;
}

x86::reg32 Gamepad::getAxesCount() const
{
    JoystickLock lock;
    return m_joystick ? std::max(0, SDL_GetNumJoystickAxes(m_joystick)) : 6;
}

void Gamepad::refreshJoystick()
{
    if (m_joystick)
    {
        if (SDL_JoystickConnected(m_joystick))
            return;
        closeJoystick();
    }

    int count = 0;
    SDL_JoystickID* ids = SDL_GetJoysticks(&count);
    for (int i = 0; ids && i < count; ++i)
    {
        const SDL_JoystickID id = ids[i];
        const SDL_GUID guid = SDL_GetJoystickGUIDForID(id);
        // SDL assigns a new instance ID on reconnect. Match the previous
        // model and leave devices already claimed by another slot alone.
        if (m_hasGuid ? std::memcmp(&m_guid, &guid, sizeof(guid)) != 0
                      : m_index != static_cast<x86::reg32>(i))
            continue;
        if (std::any_of(s_gamepads.begin(), s_gamepads.end(), [id](const Gamepad* pad) {
            return pad->m_joystick && SDL_GetJoystickID(pad->m_joystick) == id;
        }))
            continue;

        m_joystick = SDL_OpenJoystick(id);
        if (m_joystick)
        {
            m_guid = guid;
            m_hasGuid = true;
            if (SDL_IsGamepad(id))
                m_gamepad = SDL_OpenGamepad(id);
            configureGamepadBindings();
            break;
        }
    }
    SDL_free(ids);
}

void Gamepad::configureGamepadBindings()
{
    m_buttonCount = std::clamp(SDL_GetNumJoystickButtons(m_joystick), 0, directInputButtonCount);
    if (!m_gamepad)
        return;

    int count = 0;
    SDL_GamepadBinding** bindings = SDL_GetGamepadBindings(m_gamepad, &count);
    if (!bindings)
        return;

    // Keep the legacy Escape shortcut unless this pad uses that button for A.
    m_legacyBackAvailable = std::none_of(bindings, bindings + count, [](const SDL_GamepadBinding* binding) {
        return binding->input_type == SDL_GAMEPAD_BINDTYPE_BUTTON &&
               binding->input.button == s_legacyBackButton &&
               binding->output_type == SDL_GAMEPAD_BINDTYPE_BUTTON &&
               binding->output.button == SDL_GAMEPAD_BUTTON_SOUTH;
    });

    // Give axis-backed triggers button numbers after the native buttons.
    // Preserve the raw axes and the numbers used by existing bindings.
    for (size_t trigger = 0; trigger < s_triggerAxes.size() && m_buttonCount < directInputButtonCount; ++trigger)
    {
        for (int i = 0; i < count; ++i)
        {
            const SDL_GamepadBinding& binding = *bindings[i];
            if (binding.input_type == SDL_GAMEPAD_BINDTYPE_AXIS &&
                binding.output_type == SDL_GAMEPAD_BINDTYPE_AXIS &&
                binding.output.axis.axis == s_triggerAxes[trigger])
            {
                m_triggerButtons[trigger] = x86::reg64{1} << m_buttonCount++;
                break;
            }
        }
    }
    SDL_free(bindings);
}

void Gamepad::closeJoystick()
{
    if (m_gamepad)
        SDL_CloseGamepad(m_gamepad);
    if (m_joystick)
        SDL_CloseJoystick(m_joystick);
    m_gamepad = nullptr;
    m_joystick = nullptr;
    m_triggerButtons[0] = m_triggerButtons[1] = 0;
    m_legacyBackAvailable = true;
}

GamepadState Gamepad::getState()
{
    JoystickLock lock;
    refreshJoystick();

    GamepadState result{};
    if (!m_joystick)
        return result;

    const int buttons = std::clamp(SDL_GetNumJoystickButtons(m_joystick), 0, 64);
    for (int button = 0; button < buttons; ++button)
    {
        if (SDL_GetJoystickButton(m_joystick, button))
            result.buttons |= x86::reg64{1} << button;
    }
    const auto axes = std::min<x86::reg32>(getAxesCount(), std::size(result.axes));
    for (x86::reg32 axis = 0; axis < axes; ++axis)
        result.axes[axis] = SDL_GetJoystickAxis(m_joystick, axis);
    for (size_t trigger = 0; trigger < s_triggerAxes.size(); ++trigger)
    {
        if (m_triggerButtons[trigger] && SDL_GetGamepadAxis(m_gamepad, s_triggerAxes[trigger]) > SDL_JOYSTICK_AXIS_MAX / 2)
            result.triggerButtons |= m_triggerButtons[trigger];
    }
    return result;
}


}
