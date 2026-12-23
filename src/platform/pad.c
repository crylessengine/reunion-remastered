#include "platform/pad.h"

#include <SDL3/SDL.h>

#include "platform/input.h"
#include "platform/video.h"

enum : int {
    QUEUE_SIZE = 32,
    DEAD_ZONE = 7000,     // of 32767
    REPEAT_FIRST = 400,   // ms
    REPEAT_NEXT = 110,
    MOVE_EVERY = 10,      // ms; the event loop reads until there is nothing more
};
static constexpr float SPEED = 260;  // game pixels a second, the stick full over
static constexpr float SLOW = 0.3f;  // the right stick's share of that

// A held button lets go of what it pressed, whatever is on the screen by then.
typedef struct Held {
    SDL_Keycode key;  // or
    uint8_t mouse;    // this mouse button
    SDL_Keymod mod;
    uint64_t repeat_at;  // ms; 0: does not repeat
} Held;

static SDL_Event queue[QUEUE_SIZE];
static int queue_head, queue_count;
static Held held[SDL_GAMEPAD_BUTTON_COUNT];
static Sint16 axes[SDL_GAMEPAD_AXIS_COUNT];
static float x, y;  // the pointer, in the renderer's logical pixels (320x240)
static uint64_t moved_at;  // ms

static void push(const SDL_Event *e)
{
    if (queue_count < QUEUE_SIZE)
        queue[(queue_head + queue_count++) % QUEUE_SIZE] = *e;
}

static void push_key(SDL_Keycode key, SDL_Keymod mod, bool down, bool repeat)
{
    SDL_Event e = {0};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.timestamp = SDL_GetTicksNS();
    e.key.windowID = SDL_GetWindowID(vid_window());
    e.key.key = key;
    e.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
    e.key.mod = mod;
    e.key.down = down;
    e.key.repeat = repeat;
    push(&e);
}

static constexpr float LINE_H = (float)VID_WIDTH * 3 / 4 / VID_HEIGHT;

// The game's own pointer, if keys or a finger moved it meanwhile.
static void find_pointer(void)
{
    InputMouse m = input_mouse();
    if ((int)x != m.x || (int)(y / LINE_H) != m.y) {
        x = (float)m.x + 0.5f;
        y = ((float)m.y + 0.5f) * LINE_H;
    }
}

static void push_mouse(uint8_t button, bool down)
{
    SDL_Event e = {0};
    float wx = x, wy = y;
    if (vid_renderer())
        SDL_RenderCoordinatesToWindow(vid_renderer(), x, y, &wx, &wy);
    if (button) {
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.timestamp = SDL_GetTicksNS();
        e.button.windowID = SDL_GetWindowID(vid_window());
        e.button.which = SDL_TOUCH_MOUSEID;  // it does what a tap does
        e.button.button = button;
        e.button.down = down;
        e.button.clicks = 1;
        e.button.x = wx;
        e.button.y = wy;
    } else {
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.timestamp = SDL_GetTicksNS();
        e.motion.windowID = SDL_GetWindowID(vid_window());
        e.motion.which = SDL_TOUCH_MOUSEID;
        e.motion.x = wx;
        e.motion.y = wy;
    }
    push(&e);
}

static Held meaning(int button)
{
    const bool window = vid_has_overlay();
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return window ? (Held){.key = SDLK_SPACE} : (Held){.mouse = SDL_BUTTON_LEFT};
    case SDL_GAMEPAD_BUTTON_EAST:
        return window ? (Held){.key = SDLK_ESCAPE} : (Held){.mouse = SDL_BUTTON_RIGHT};
    case SDL_GAMEPAD_BUTTON_WEST:
        if (window)
            return (Held){0};
        return (Held){.key = input_editing() ? SDLK_BACKSPACE : SDLK_ESCAPE};
    case SDL_GAMEPAD_BUTTON_NORTH: return (Held){.key = window ? SDLK_RETURN : SDLK_H};
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return window ? (Held){.key = SDLK_PAGEUP} : (Held){.key = SDLK_TAB, .mod = SDL_KMOD_LSHIFT};
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return (Held){.key = window ? SDLK_PAGEDOWN : SDLK_TAB};
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return (Held){.key = SDLK_UP, .repeat_at = 1};
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return (Held){.key = SDLK_DOWN, .repeat_at = 1};
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return (Held){.key = SDLK_LEFT, .repeat_at = 1};
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return (Held){.key = SDLK_RIGHT, .repeat_at = 1};
    case SDL_GAMEPAD_BUTTON_START:
    case SDL_GAMEPAD_BUTTON_BACK:
        return (Held){.key = input_tap_keys() && !window ? SDLK_ESCAPE : SDLK_F1};
    default: return (Held){0};
    }
}

static void let_go(Held *h)
{
    if (h->mouse) {
        find_pointer();
        push_mouse(h->mouse, false);
    } else if (h->key) {
        push_key(h->key, SDL_KMOD_NONE, false, false);
    }
    *h = (Held){0};
}

static void button_event(int button, bool down)
{
    if (button < 0 || button >= SDL_GAMEPAD_BUTTON_COUNT)
        return;
    Held *h = &held[button];
    let_go(h);
    if (!down)
        return;
    *h = meaning(button);
    if (h->repeat_at)
        h->repeat_at = SDL_GetTicks() + REPEAT_FIRST;
    if (h->mouse) {
        find_pointer();
        push_mouse(h->mouse, true);
    } else if (h->key) {
        push_key(h->key, h->mod, true, false);
    }
}

void pad_init(void)
{
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
        SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "Gamepad: %s", SDL_GetError());
}

void pad_release(void)
{
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; i++)
        let_go(&held[i]);
    SDL_zeroa(axes);
}

bool pad_event(const SDL_Event *e)
{
    switch (e->type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        SDL_OpenGamepad(e->gdevice.which);
        return true;
    case SDL_EVENT_GAMEPAD_REMOVED:
        pad_release();
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        button_event(e->gbutton.button, e->gbutton.down);
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e->gaxis.axis < SDL_GAMEPAD_AXIS_COUNT)
            axes[e->gaxis.axis] = e->gaxis.value;
        return true;
    default:
        return e->type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e->type < SDL_EVENT_FINGER_DOWN;
    }
}

// Pixels a second along one axis: a little gives fine control.
static float speed(Sint16 value, float full)
{
    const int off = SDL_abs((int)value) - DEAD_ZONE;
    if (off <= 0)
        return 0;
    const float part = (float)off / (32767 - DEAD_ZONE);
    return (value < 0 ? -1.0f : 1.0f) * SDL_min(part, 1.0f) * part * full;
}

void pad_tick(void)
{
    const uint64_t now = SDL_GetTicks();
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; i++) {
        Held *h = &held[i];
        if (h->repeat_at && now >= h->repeat_at) {
            h->repeat_at = now + REPEAT_NEXT;
            push_key(h->key, h->mod, true, true);
        }
    }
    if (now - moved_at < MOVE_EVERY)
        return;
    const float dt = (float)SDL_min(now - moved_at, 50) / 1000;
    moved_at = now;
    const float dx = speed(axes[SDL_GAMEPAD_AXIS_LEFTX], SPEED) + speed(axes[SDL_GAMEPAD_AXIS_RIGHTX], SPEED * SLOW);
    const float dy = speed(axes[SDL_GAMEPAD_AXIS_LEFTY], SPEED) + speed(axes[SDL_GAMEPAD_AXIS_RIGHTY], SPEED * SLOW);
    if ((dx == 0 && dy == 0) || vid_has_overlay())
        return;
    find_pointer();
    x = SDL_clamp(x + dx * dt, 0.0f, (float)VID_WIDTH - 1);
    y = SDL_clamp(y + dy * dt, 0.0f, (float)VID_WIDTH * 3 / 4 - 1);
    push_mouse(0, false);
}

bool pad_next(SDL_Event *e)
{
    if (!queue_count)
        return false;
    *e = queue[queue_head];
    queue_head = (queue_head + 1) % QUEUE_SIZE;
    queue_count--;
    return true;
}
