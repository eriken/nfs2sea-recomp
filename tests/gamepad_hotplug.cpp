#include <lib/gamepad.h>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

static void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "%s (%s)\n", message, SDL_GetError());
        std::exit(1);
    }
}

static SDL_JoystickID attachPad(int axes, int buttons)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = axes;
    desc.nbuttons = buttons;
    desc.name = "Hotplug test pad";
    const auto id = SDL_AttachVirtualJoystick(&desc);
    require(id != 0, "Could not attach the virtual pad");
    return id;
}

static void setControls(SDL_JoystickID id, Sint16 axis)
{
    SDL_Joystick* joystick = SDL_OpenJoystick(id);
    require(joystick != nullptr, "Could not open the virtual pad");
    require(SDL_SetJoystickVirtualAxis(joystick, 0, axis), "Could not set the steering axis");
    require(SDL_SetJoystickVirtualButton(joystick, 63, true), "Could not press the button");
    SDL_UpdateJoysticks();
    SDL_CloseJoystick(joystick);
}

static bool hasMenuAxis(Sint16 value)
{
    SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_JOYSTICK_AXIS_MOTION,
                          SDL_EVENT_JOYSTICK_AXIS_MOTION) == 1)
    {
        if (event.jaxis.which == 0 && event.jaxis.axis == 0 && event.jaxis.value == value)
            return true;
    }
    return false;
}

static bool hasMenuKey(Uint32 type, SDL_Keycode key)
{
    SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, type, type) == 1)
    {
        if (event.key.key == key)
            return true;
    }
    return false;
}

int main()
{
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_IOKIT, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_MFI, "0");
    require(SDL_Init(SDL_INIT_GAMEPAD), "Could not initialize SDL gamepads");
    if (SDL_HasJoystick())
    {
        SDL_Quit();
        return 77;
    }

    {
        // The startup enumeration must report a slot so the game loads its
        // saved controller mappings even with no physical controller present.
        require(win32::Gamepad::getCount() == 1, "Missing startup controller slot");
        win32::Gamepad pad(0);
        require(pad.getButtonCount() >= 16 && pad.getAxesCount() >= 6, "Missing offline slot capabilities");
        require(pad.getState().buttons == 0 && pad.getState().axes[0] == 0, "Offline slot was not neutral");

        auto id = attachPad(12, 65);
        pad.getState(); // Opens the SDL device behind the existing game slot.
        setControls(id, 31000);
        const auto pressed = pad.getState();
        require(pressed.axes[0] == 31000 && pressed.buttons == (Uint64{1} << 63),
                "The existing slot did not read the late controller");

        win32::Input::poll(); // Keyboard/mouse polls must not suppress menu input.
        win32::Gamepad::updateKeys();
        require(hasMenuAxis(31000), "The late controller did not generate menu input");

        require(SDL_DetachVirtualJoystick(id), "Could not detach the virtual pad");
        const auto disconnected = pad.getState();
        require(disconnected.buttons == 0 && disconnected.axes[0] == 0, "Disconnected input was not cleared");
        win32::Gamepad::updateKeys();
        require(hasMenuAxis(0), "Disconnect did not release the menu direction");

        const auto reconnected = attachPad(12, 65);
        require(reconnected != id, "Expected a new SDL instance ID");
        pad.getState();
        setControls(reconnected, -31000);
        require(pad.getState().axes[0] == -31000, "The existing slot did not read the reconnected controller");
        require(SDL_DetachVirtualJoystick(reconnected), "Could not detach the reconnected pad");
    }
    {
        win32::Gamepad pad(0);
        const auto id = attachPad(6, 12);
        require(pad.getState().triggerButtons == 0, "Released triggers appeared pressed");
        require(pad.getButtonCount() == 14, "The triggers did not get their own button numbers");
        SDL_Joystick* joystick = SDL_OpenJoystick(id);
        require(joystick != nullptr, "Could not open the virtual pad");
        require(SDL_SetJoystickVirtualButton(joystick, 0, true), "Could not press the face button");
        require(SDL_SetJoystickVirtualAxis(joystick, 4, SDL_JOYSTICK_AXIS_MAX), "Could not press the left trigger");
        SDL_UpdateJoysticks();
        auto state = pad.getState();
        require(state.buttons == 1 && state.triggerButtons == (Uint64{1} << 12),
                "The face button and left trigger did not retain distinct numbers");
        require(SDL_SetJoystickVirtualAxis(joystick, 4, SDL_JOYSTICK_AXIS_MIN), "Could not release the left trigger");
        require(SDL_SetJoystickVirtualAxis(joystick, 5, SDL_JOYSTICK_AXIS_MAX), "Could not press the right trigger");
        SDL_UpdateJoysticks();
        require(pad.getState().triggerButtons == (Uint64{1} << 13), "The right trigger did not get its own number");
        require(SDL_DetachVirtualJoystick(id), "Could not detach the virtual pad");
        SDL_CloseJoystick(joystick);
        require(pad.getState().triggerButtons == 0, "Disconnected triggers were not cleared");
    }
    {
        win32::Gamepad pad(0);
        const auto id = attachPad(6, 8);
        require(SDL_SetGamepadMapping(id, "00000000000000000000000000000000,Menu test,a:b1,b:b0,back:b4,start:b7,"),
                "Could not swap the physical A and B button numbers");
        SDL_Joystick* joystick = SDL_OpenJoystick(id);
        require(joystick != nullptr, "Could not open the virtual pad");
        require(SDL_SetJoystickVirtualButton(joystick, 0, true), "Could not press B");
        require(SDL_SetJoystickVirtualButton(joystick, 7, true), "Could not press Start");
        for (int i = 0; i < 4; ++i)
            win32::Gamepad::updateKeys();
        require(!win32::Gamepad::isMenuConfirmPressed(0), "B or Start confirmed the polled menu");
        require(!SDL_HasEvent(SDL_EVENT_KEY_DOWN), "B or Start generated a menu key press");
        require((pad.getState().buttons & 1) != 0, "B disappeared from gameplay input");
        require(!win32::Gamepad::menuInputPressed(), "B or Start bypassed the menu repeat delay");

        // A must bypass the native menu timer even while synthetic Enter is
        // suppressed by DirectInput polling, and without a rendered frame.
        for (int tap = 0; tap < 5; ++tap)
        {
            win32::Input::poll(true);
            require(SDL_SetJoystickVirtualButton(joystick, 1, true), "Could not tap mapped A");
            SDL_UpdateJoysticks();
            require(win32::Gamepad::menuInputPressed(), "Fresh A tap did not bypass menu repeat delay");
            require(win32::Gamepad::isMenuConfirmPressed(0), "Native menu missed mapped A");
            require(!win32::Gamepad::menuInputPressed(), "Held A bypassed the repeat delay twice");
            require(SDL_SetJoystickVirtualButton(joystick, 1, false), "Could not release mapped A");
            SDL_UpdateJoysticks();
            require(!win32::Gamepad::menuInputPressed(), "A release triggered a fresh menu press");
            require(!win32::Gamepad::isMenuConfirmPressed(0), "Native confirmation stayed pressed after release");
        }
        // Let the existing synthetic-Enter checks run after suppression ends.
        for (int frame = 0; frame < 3; ++frame)
            win32::Gamepad::updateKeys();
        require(SDL_SetJoystickVirtualButton(joystick, 1, true), "Could not press A");
        win32::Gamepad::updateKeys();
        require(win32::Gamepad::isMenuConfirmPressed(0), "Mapped A did not confirm the polled menu");
        require(hasMenuKey(SDL_EVENT_KEY_DOWN, SDLK_RETURN), "Mapped A did not send Enter");
        require(SDL_SetJoystickVirtualButton(joystick, 6, true), "Could not press the legacy Back button");
        win32::Gamepad::updateKeys();
        require(hasMenuKey(SDL_EVENT_KEY_DOWN, SDLK_ESCAPE), "The legacy Back shortcut did not send Escape");
        require(SDL_DetachVirtualJoystick(id), "Could not detach the virtual pad");
        SDL_CloseJoystick(joystick);
        win32::Gamepad::updateKeys();
        require(hasMenuKey(SDL_EVENT_KEY_UP, SDLK_RETURN), "Disconnect did not release Enter");
    }
    {
        win32::Gamepad pad(0);
        const auto id = attachPad(6, 8);
        pad.getState();
        SDL_Joystick* joystick = SDL_OpenJoystick(id);
        require(joystick != nullptr, "Could not open the rapid-tap pad");
        require(!win32::Gamepad::menuInputPressed(), "Neutral pad triggered a fresh press");
        // Native menus render between input checks. A horizontal hold must not
        // also inject an arrow key and then count as a fresh native press.
        for (const Sint16 direction : {Sint16{24000}, Sint16{-24000}})
        {
            require(SDL_SetJoystickVirtualAxis(joystick, 0, direction), "Could not push horizontally");
            SDL_UpdateJoysticks();
            require(win32::Gamepad::menuInputPressed(), "Horizontal tap was lost before rendering");
            for (int frame = 0; frame < 8; ++frame)
            {
                win32::Gamepad::updateKeys();
                require(!hasMenuAxis(direction), "Native menu also generated a synthetic horizontal arrow");
                require(!win32::Gamepad::menuInputPressed(), "Rendered horizontal hold counted as a second tap");
            }
            require(pad.getState().axes[0] == direction, "Menu suppression changed gameplay steering");
            require(SDL_SetJoystickVirtualAxis(joystick, 0, 0), "Could not centre horizontally");
            SDL_UpdateJoysticks();
            require(!win32::Gamepad::menuInputPressed(), "Horizontal release triggered a press");
        }
        for (int tap = 0; tap < 5; ++tap)
        {
            require(SDL_SetJoystickVirtualAxis(joystick, 1, 24000), "Could not push down");
            SDL_UpdateJoysticks();
            // No rendered frames or 30/40-tick delays between these taps.
            require(win32::Gamepad::menuInputPressed(), "Rapid down tap failed to bypass menu repeat delay");
            require(!win32::Gamepad::menuInputPressed(), "Held down bypassed the repeat delay twice");
            require(pad.getState().axes[1] == 24000, "Menu sampling changed gameplay steering input");
            require(SDL_SetJoystickVirtualAxis(joystick, 1, 0), "Could not centre the stick");
            SDL_UpdateJoysticks();
            require(!win32::Gamepad::menuInputPressed(), "Release triggered a new menu press");
        }
        require(SDL_SetJoystickVirtualAxis(joystick, 1, -24000), "Could not push up");
        SDL_UpdateJoysticks();
        require(win32::Gamepad::menuInputPressed(), "Up tap was lost");
        require(SDL_SetJoystickVirtualAxis(joystick, 1, 24000), "Could not reverse down");
        SDL_UpdateJoysticks();
        require(win32::Gamepad::menuInputPressed(), "Direct reversal was lost");
        require(SDL_SetJoystickVirtualAxis(joystick, 1, 15000), "Could not ease the stick");
        SDL_UpdateJoysticks();
        require(!win32::Gamepad::menuInputPressed(), "Threshold fluctuation counted as a fresh tap");
        require(SDL_DetachVirtualJoystick(id), "Could not detach the rapid-tap pad");
        require(!win32::Gamepad::menuInputPressed(), "Disconnect triggered a fresh press");
        SDL_CloseJoystick(joystick);
    }
    SDL_Quit();
}
