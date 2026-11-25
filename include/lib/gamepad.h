#ifndef LIB_GAMEPAD_H_
#define LIB_GAMEPAD_H_

#include <lib/winapp.h>
#include <lib/menuaxis.h>
#include <SDL3/SDL.h>


namespace win32
{

enum InputType
{
    InputType_Keyboard,
    InputType_Mouse,
    InputType_Gamepad
};

class Input : public GenericResource
{
public:
    virtual x86::reg32 getButtonCount() const;
    virtual x86::reg32 getAxesCount() const;
    static void poll(bool suppressMenuKeys = false);
};

class Keyboard : public Input
{
};

class Mouse : public Input
{
public:
    struct Record {
        uint32_t offset, data, timestamp, sequence;
    };
    struct Cursor {
        int x, y, minX, minY, maxX, maxY;
    };

    Mouse();
    ~Mouse() override;
    size_t read(Record* records, size_t capacity, bool peek, Cursor cursor);

    static void markMenuFrame();
    static void present(SDL_Window* window, int drawableWidth, int drawableHeight,
                        unsigned menuWidth, unsigned menuHeight);
};

struct GamepadState
{
    x86::reg64  buttons;
    x86::reg64  triggerButtons;
    x86::sreg16 axes[10];
    x86::reg8   hats[10];
};

class Gamepad : public Input
{
public:
    static constexpr int directInputButtonCount = 16;

    Gamepad(x86::reg32 gamepadIndex);
    ~Gamepad();

    virtual x86::reg32 getButtonCount() const;
    virtual x86::reg32 getAxesCount() const;

    static x86::reg32 getCount();

    GamepadState getState();
    static bool isMenuConfirmPressed(x86::reg32 gamepadIndex);
    static void updateKeys();
    static bool menuInputPressed();
private:
    void refreshJoystick();
    void configureGamepadBindings();
    void closeJoystick();
    bool getMenuConfirm() const;

    x86::reg32 m_index;
    SDL_Joystick* m_joystick = nullptr;
    SDL_Gamepad* m_gamepad = nullptr;
    x86::reg64 m_triggerButtons[2]{};
    int m_buttonCount = 0;
    SDL_GUID m_guid{};
    bool m_hasGuid = false;
    bool m_legacyBackAvailable = true;
    MenuAxis m_menuAxes[2];
    int m_menuDirections[2]{};
    bool m_menuConfirmPressed = false;
};

}

#endif
