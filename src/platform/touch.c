// Finger gestures turned into mouse and key events, for the iPad and the PS
// Vita (SDL's own touch-to-mouse emulation is off there). One finger is the left button: a
// tap clicks, holding or dragging holds it down. A two-finger tap is a right
// click, a three-finger tap opens or closes the port menu (F1) and a
// four-finger tap toggles the on-screen keyboard.
//
// The scheduled button releases exist because the game polls the button state
// once per 70 Hz frame: a press and release returned in the same frame would
// be lost.
//
// The app leaving the screen presses F11 (the autosave), gives the game a
// moment to write it and then holds the loop until the app is back.
#include "platform/touch.h"

#include <SDL3/SDL.h>

#include "platform/ios/ios.h"
#include "platform/pad.h"
#include "platform/video.h"

enum : int {
    PRESS_DELAY = 70,  // ms a finger rests before the left button goes down
    CLICK_HOLD = 50,   // ms a tap's button stays down
    TAP_MAX = 500,     // ms a multi-finger tap may take
#ifdef SDL_PLATFORM_VITA
    DRAG_START = 20,   // window points before a drag presses the button
#else
    DRAG_START = 12,
#endif
    QUEUE_SIZE = 16,
    SAVE_POLLS = 30,   // polls the game gets for its autosave
};

typedef enum : int {
    PHASE_IDLE,
    PHASE_PENDING,   // the first finger is down, the button not yet pressed
    PHASE_LEFT_HELD,  // the left button is down
    PHASE_MULTI,     // a second finger went down before the press
} Phase;

static bool enabled;
static SDL_Event queue[QUEUE_SIZE];
static int queue_head, queue_count;
static Phase phase;
static int fingers, max_fingers;
static SDL_FingerID first_finger;
static uint64_t down_time, press_time;
static float px, py;          // the pointer's position, window coordinates
static float down_x, down_y;  // where the first finger went down
static uint64_t release_at;   // ms of a scheduled button release; 0: none
static uint8_t release_button;
static int leaving;  // polls left until the loop is held; 0: on the screen
// Set by app_event: SDL shows the app's leaving and coming back to event
// watchers only, they never come out of SDL_PollEvent.
static SDL_AtomicInt went_away, came_back;

static void push(const SDL_Event *e)
{
    if (queue_count < QUEUE_SIZE)
        queue[(queue_head + queue_count++) % QUEUE_SIZE] = *e;
}

// A mouse button event at the pointer's position.
static void push_button(uint8_t button, bool down)
{
    SDL_Event e = {0};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.timestamp = SDL_GetTicksNS();
    e.button.windowID = SDL_GetWindowID(vid_window());
    e.button.which = SDL_TOUCH_MOUSEID;
    e.button.button = button;
    e.button.down = down;
    e.button.clicks = 1;
    e.button.x = px;
    e.button.y = py;
    push(&e);
}

static void push_motion(void)
{
    SDL_Event e = {0};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.timestamp = SDL_GetTicksNS();
    e.motion.windowID = SDL_GetWindowID(vid_window());
    e.motion.which = SDL_TOUCH_MOUSEID;
    e.motion.x = px;
    e.motion.y = py;
    e.motion.xrel = 0;
    e.motion.yrel = 0;
    e.motion.state = phase == PHASE_LEFT_HELD ? SDL_BUTTON_LMASK : 0;
    push(&e);
}

// F1, the port menu's key, and F11, the autosave's (input.c).
static void push_key(SDL_Keycode key, SDL_Scancode scancode, bool down)
{
    SDL_Event e = {0};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.timestamp = SDL_GetTicksNS();
    e.key.windowID = SDL_GetWindowID(vid_window());
    e.key.key = key;
    e.key.scancode = scancode;
    e.key.down = down;
    e.key.repeat = false;
    e.key.mod = SDL_KMOD_NONE;
    push(&e);
}

static void schedule_release(uint64_t at, uint8_t button)
{
    release_at = at;
    release_button = button;
}

// A scheduled release whose time has come goes out now.
static void take_release(uint64_t now)
{
    if (release_at && now >= release_at) {
        push_button(release_button, false);
        release_at = 0;
    }
}

// The finger events: mouse and key events instead, never returned.
static void finger_event(const SDL_Event *e)
{
    uint64_t now = SDL_GetTicks();
    switch (e->type) {
    case SDL_EVENT_FINGER_DOWN: {
        fingers++;
        if (fingers > max_fingers)
            max_fingers = fingers;
        if (fingers > 1) {
            // An extra finger never moves the pointer.
            if (phase == PHASE_PENDING)
                phase = PHASE_MULTI;
            return;
        }
        // The first finger: a scheduled release goes out now, then the
        // gesture starts.
        if (release_at) {
            push_button(release_button, false);
            release_at = 0;
        }
        int w, h;
        SDL_GetWindowSize(vid_window(), &w, &h);
        px = e->tfinger.x * w;
        py = e->tfinger.y * h;
        down_x = px;
        down_y = py;
        down_time = now;
        max_fingers = 1;
        first_finger = e->tfinger.fingerID;
        phase = PHASE_PENDING;
        push_motion();
        break;
    }
    case SDL_EVENT_FINGER_MOTION: {
        if (phase == PHASE_IDLE || phase == PHASE_MULTI || e->tfinger.fingerID != first_finger)
            return;
        int w, h;
        SDL_GetWindowSize(vid_window(), &w, &h);
        px = e->tfinger.x * w;
        py = e->tfinger.y * h;
        float dx = px - down_x, dy = py - down_y;
        if (phase == PHASE_PENDING && dx * dx + dy * dy > (float)DRAG_START * DRAG_START) {
            // Pressed where the finger went down, then moved to where it is.
            float to_x = px, to_y = py;
            px = down_x;
            py = down_y;
            push_button(SDL_BUTTON_LEFT, true);
            px = to_x;
            py = to_y;
            phase = PHASE_LEFT_HELD;
            press_time = now;
        }
        push_motion();
        break;
    }
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
        if (fingers > 0)
            fingers--;
        if (fingers > 0)
            return;  // the gesture ends with the last finger
        if (e->type == SDL_EVENT_FINGER_CANCELED) {
            if (release_at) {
                push_button(release_button, false);
                release_at = 0;
            }
            if (phase == PHASE_LEFT_HELD)
                push_button(SDL_BUTTON_LEFT, false);
        } else if (phase == PHASE_PENDING) {
            // A quick tap: the button down now, its up scheduled.
            push_button(SDL_BUTTON_LEFT, true);
            schedule_release(now + CLICK_HOLD, SDL_BUTTON_LEFT);
        } else if (phase == PHASE_LEFT_HELD) {
            if (now - press_time >= CLICK_HOLD)
                push_button(SDL_BUTTON_LEFT, false);
            else
                schedule_release(press_time + CLICK_HOLD, SDL_BUTTON_LEFT);
        } else if (phase == PHASE_MULTI && now - down_time <= TAP_MAX) {
            if (max_fingers == 2) {
                push_button(SDL_BUTTON_RIGHT, true);
                schedule_release(now + CLICK_HOLD, SDL_BUTTON_RIGHT);
            } else if (max_fingers == 3) {
                push_key(SDLK_F1, SDL_SCANCODE_F1, true);
                push_key(SDLK_F1, SDL_SCANCODE_F1, false);
            } else if (max_fingers >= 4) {
                if (SDL_TextInputActive(vid_window())) {
                    SDL_StopTextInput(vid_window());
#ifdef SDL_PLATFORM_IOS
                    ios_keyboard_hide();
#endif
                } else {
                    SDL_StartTextInput(vid_window());
#ifdef SDL_PLATFORM_IOS
                    if (ios_hardware_keyboard())
                        ios_keyboard_show(vid_window(), false);
#endif
                }
            }
        }
        phase = PHASE_IDLE;
        max_fingers = 0;
        break;
    }
    default:
        break;
    }
}

// The system took the fingers away: no button stays down.
static void drop_gesture(void)
{
    if (release_at)
        push_button(release_button, false);
    else if (phase == PHASE_LEFT_HELD)
        push_button(SDL_BUTTON_LEFT, false);
    release_at = 0;
    phase = PHASE_IDLE;
    fingers = max_fingers = 0;
}

static bool SDLCALL app_event(void *data, SDL_Event *e)
{
    (void)data;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND)
        SDL_SetAtomicInt(&went_away, 1);
    else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND)
        SDL_SetAtomicInt(&came_back, 1);
    return true;
}

static void wait_for_foreground(void)
{
    SDL_Event e;
    while (!SDL_GetAtomicInt(&came_back)) {
        if (SDL_WaitEventTimeout(&e, 250) && e.type == SDL_EVENT_QUIT) {
            SDL_PushEvent(&e);
            break;
        }
    }
}

// The app left the screen or came back.
static void take_app_events(void)
{
    if (SDL_SetAtomicInt(&went_away, 0) && !leaving) {
        leaving = SAVE_POLLS;
        drop_gesture();
        push_key(SDLK_F11, SDL_SCANCODE_F11, true);
        push_key(SDLK_F11, SDL_SCANCODE_F11, false);
    }
    if (SDL_SetAtomicInt(&came_back, 0))
        leaving = 0;
}

// The Vita's keyboard lies over the game, which still sees the fingers and
// buttons that type on it.
static bool keyboard_covers(void)
{
#ifdef SDL_PLATFORM_VITA
    return SDL_ScreenKeyboardShown(vid_window());
#else
    return false;
#endif
}

static bool from_pad(SDL_Event *e)
{
    if (!pad_next(e))
        return false;
    if (e->type == SDL_EVENT_MOUSE_MOTION) {
        px = e->motion.x;
        py = e->motion.y;
    }
    return true;
}

static bool poll_gesture(SDL_Event *e)
{
    static bool covered;
    if (keyboard_covers() != covered) {
        covered = !covered;
        if (covered) {
            drop_gesture();
            pad_release();
        }
    }
    for (;;) {
        take_app_events();
        uint64_t now = SDL_GetTicks();
        if (phase == PHASE_PENDING && now - down_time >= (uint64_t)PRESS_DELAY) {
            push_button(SDL_BUTTON_LEFT, true);
            phase = PHASE_LEFT_HELD;
            press_time = now;
        }
        take_release(now);
        if (queue_count) {
            *e = queue[queue_head];
            queue_head = (queue_head + 1) % QUEUE_SIZE;
            queue_count--;
            return true;
        }
        if (from_pad(e))
            return true;
        if (!SDL_PollEvent(e)) {
            if (SDL_GetAtomicInt(&went_away) || SDL_GetAtomicInt(&came_back))
                continue;  // just now
            // The loop has read everything: one more round of the game.
            if (leaving && --leaving == 0)
                wait_for_foreground();
            if (!covered)
                pad_tick();
            return from_pad(e);
        }
        const bool finger = e->type == SDL_EVENT_FINGER_DOWN || e->type == SDL_EVENT_FINGER_MOTION
            || e->type == SDL_EVENT_FINGER_UP || e->type == SDL_EVENT_FINGER_CANCELED;
        if (covered && (finger || e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN))
            continue;
        if (finger)
            finger_event(e);
        else if (!pad_event(e) && e->type != SDL_EVENT_WILL_ENTER_BACKGROUND
                 && e->type != SDL_EVENT_DID_ENTER_FOREGROUND)
            return true;
    }
}

void touch_init(void)
{
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    enabled = true;
    SDL_AddEventWatch(app_event, nullptr);
}

bool touch_poll_event(SDL_Event *e)
{
    if (enabled)
        return poll_gesture(e);
    return SDL_PollEvent(e);
}

void touch_mouse_state(float *x, float *y)
{
    if (enabled) {
        *x = px;
        *y = py;
        return;
    }
    SDL_GetMouseState(x, y);
}