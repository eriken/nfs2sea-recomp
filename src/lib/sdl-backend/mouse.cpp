#include <lib/gamepad.h>
#include <lib/videomode.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>

namespace win32 {
namespace {
constexpr int noButton = -1;
constexpr size_t maxEvents = 64;

struct Event {
    SDL_Point pixel;
    bool positioned;
    int button;
    bool pressed;
    uint32_t time;
};

std::mutex mutex;
std::deque<Event> events;
std::atomic<bool> menuCursorDrawn{false};
SDL_WindowID windowID = 0;
SDL_FRect menuArea{};
unsigned buttons = 0;
unsigned deliveredButtons = 0;
uint32_t sequence = 0;
bool menuActive = false;

void cancelInput(uint32_t time)
{
    events.clear();
    for (int i = 0; i < 4; ++i) {
        if (deliveredButtons & (1u << i))
            events.push_back({{}, false, i, false, time});
    }
    buttons = 0;
}

// Native menu hit testing is in 640x480 coordinates, even on Retina.
bool mapPosition(float x, float y, SDL_Point& point)
{
    if (!(x >= menuArea.x && x < menuArea.x + menuArea.w &&
          y >= menuArea.y && y < menuArea.y + menuArea.h))
        return false;
    point = {std::min(639, int((x - menuArea.x) * 640 / menuArea.w)),
             std::min(479, int((y - menuArea.y) * 480 / menuArea.h))};
    return true;
}

int buttonIndex(Uint8 button)
{
    switch (button) {
    case SDL_BUTTON_LEFT:   return 0;
    case SDL_BUTTON_RIGHT:  return 1;
    case SDL_BUTTON_MIDDLE: return 2;
    case SDL_BUTTON_X1:     return 3;
    default:               return noButton;
    }
}

bool SDLCALL watchMouse(void*, SDL_Event* event)
{
    switch (event->type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        break;
    default:
        return true;
    }

    const auto time = uint32_t(event->common.timestamp / SDL_NS_PER_MS);
    std::lock_guard<std::mutex> lock(mutex);
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST || event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        if (event->window.windowID == windowID) {
            cancelInput(time);
            if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST)
                menuActive = false;
        }
        return true;
    }
    if (!menuActive)
        return true;

    const bool motion = event->type == SDL_EVENT_MOUSE_MOTION;
    if ((motion ? event->motion.windowID : event->button.windowID) != windowID)
        return true;
    SDL_Point position{};
    const bool inside = mapPosition(motion ? event->motion.x : event->button.x,
                                    motion ? event->motion.y : event->button.y, position);

    if (motion) {
        if (!inside)
            return true;
        const Event sample{position, true, noButton, false, time};
        if (!events.empty() && events.back().button == noButton)
            events.back() = sample;
        else if (events.size() < maxEvents)
            events.push_back(sample);
        return true;
    }

    const int index = buttonIndex(event->button.button);
    if (index == noButton)
        return true;
    const unsigned mask = 1u << index;
    const bool pressed = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if ((pressed && (!inside || (buttons & mask))) || (!pressed && !(buttons & mask)))
        return true;
    if (events.size() >= maxEvents) {
        cancelInput(time);
        return true;
    }
    events.push_back({position, inside, index, pressed, time});
    if (pressed)
        buttons |= mask;
    else
        buttons &= ~mask;
    return true;
}
}

Mouse::Mouse()
{
    if (!SDL_AddEventWatch(watchMouse, this))
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Menu mouse unavailable: %s", SDL_GetError());
}

Mouse::~Mouse()
{
    SDL_RemoveEventWatch(watchMouse, this);
    std::lock_guard<std::mutex> lock(mutex);
    events.clear();
    buttons = 0;
    deliveredButtons = 0;
}

void Mouse::markMenuFrame()
{
    menuCursorDrawn.store(true);
}

void Mouse::present(SDL_Window* window, int drawableWidth, int drawableHeight,
                    unsigned menuWidth, unsigned menuHeight)
{
    const bool drawn = menuCursorDrawn.exchange(false);
    const bool focused = SDL_GetKeyboardFocus() == window;
    const bool active = drawn && focused && drawableWidth > 0 && drawableHeight > 0 && menuWidth && menuHeight;
    const SDL_WindowID id = SDL_GetWindowID(window);
    bool hide = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (menuActive && (!active || id != windowID))
            cancelInput(uint32_t(SDL_GetTicks()));
        menuActive = active;
        windowID = id;
        if (active) {
            int width = 0, height = 0;
            SDL_GetWindowSize(window, &width, &height);
            const auto area = fitVideoViewport(drawableWidth, drawableHeight, menuWidth, menuHeight);
            const float sx = float(width) / drawableWidth, sy = float(height) / drawableHeight;
            menuArea = {area.x * sx, (drawableHeight - area.y - area.height) * sy,
                        area.width * sx, area.height * sy};
            if (SDL_GetMouseFocus() == window) {
                float x, y;
                SDL_GetMouseState(&x, &y);
                SDL_Point point{};
                hide = mapPosition(x, y, point);
            }
        }
    }
#ifdef __APPLE__
    if (!drawn && focused && (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN))
        hide = true;
#endif
    if (hide && SDL_CursorVisible())
        SDL_HideCursor();
    else if (!hide && !SDL_CursorVisible())
        SDL_ShowCursor();
}

size_t Mouse::read(Record* records, size_t capacity, bool peek, Cursor cursor)
{
    std::lock_guard<std::mutex> lock(mutex);
    if (!records) {
        const size_t count = std::min(capacity, events.size());
        if (!peek && count == events.size())
            cancelInput(uint32_t(SDL_GetTicks()));
        else if (!peek)
            events.erase(events.begin(), events.begin() + count);
        return count;
    }

    size_t count = 0, consumed = 0;
    for (const auto& event : events) {
        if (count == capacity)
            break;
        const auto append = [&](uint32_t offset, uint32_t data) {
            records[count] = {offset, data, event.time, sequence + uint32_t(count)};
            ++count;
        };
        if (event.positioned && cursor.minX <= cursor.maxX && cursor.minY <= cursor.maxY) {
            const int x = std::clamp(event.pixel.x, cursor.minX, cursor.maxX);
            const int y = std::clamp(event.pixel.y, cursor.minY, cursor.maxY);
            if (x != cursor.x) {
                append(0, uint32_t(x) - uint32_t(cursor.x));
                cursor.x = x;
            }
            if (y != cursor.y) {
                if (count == capacity)
                    break;
                append(4, uint32_t(y) - uint32_t(cursor.y));
                cursor.y = y;
            }
        }
        if (event.button != noButton) {
            if (count == capacity)
                break;
            append(uint32_t(12 + event.button), event.pressed ? 0x80u : 0u);
            if (!peek) {
                const unsigned mask = 1u << event.button;
                if (event.pressed)
                    deliveredButtons |= mask;
                else
                    deliveredButtons &= ~mask;
            }
        }
        ++consumed;
        // The game hit-tests after consuming the batch. Keep a later move
        // from changing the position of a click already included here.
        if (event.pressed)
            break;
    }
    if (!peek) {
        events.erase(events.begin(), events.begin() + consumed);
        sequence += uint32_t(count);
    }
    return count;
}
}
