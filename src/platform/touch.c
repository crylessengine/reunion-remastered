// Finger gestures turned into mouse and key events, for iOS (SDL's own
// touch-to-mouse emulation is off there). One finger is the left button: a
// tap clicks, holding or dragging holds it down. A two-finger tap is a right
// click, a three-finger tap opens or closes the port menu (F1) and a
// four-finger tap toggles the on-screen keyboard.
//
// The scheduled button releases exist because the game polls the button state
// once per 70 Hz frame: a press and release returned in the same frame would
// be lost.
#include "platform/touch.h"

#include <SDL3/SDL.h>

#include "platform/video.h"

#ifdef SDL_PLATFORM_IOS

enum : int {
    PRESS_DELAY = 70,  // ms a finger rests before the left button goes down
    CLICK_HOLD = 50,   // ms a tap's button stays down
    TAP_MAX = 500,     // ms a multi-finger tap may take
    DRAG_START = 12,   // window points before a drag presses the button
    QUEUE_SIZE = 16,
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
static uint64_t down_time, press_time;
static float px, py;          // the pointer's position, window coordinates
static float down_x, down_y;  // where the first finger went down
static uint64_t release_at;   // ms of a scheduled button release; 0: none
static uint8_t release_button;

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

// F1, the port menu's key (input.c).
static void push_key(bool down)
{
    SDL_Event e = {0};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.timestamp = SDL_GetTicksNS();
    e.key.windowID = SDL_GetWindowID(vid_window());
    e.key.key = SDLK_F1;
    e.key.scancode = SDL_SCANCODE_F1;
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
        phase = PHASE_PENDING;
        push_motion();
        break;
    }
    case SDL_EVENT_FINGER_MOTION: {
        if (phase == PHASE_IDLE || phase == PHASE_MULTI)
            return;
        int w, h;
        SDL_GetWindowSize(vid_window(), &w, &h);
        px = e->tfinger.x * w;
        py = e->tfinger.y * h;
        float dx = px - down_x, dy = py - down_y;
        if (phase == PHASE_PENDING && dx * dx + dy * dy > (float)DRAG_START * DRAG_START) {
            push_button(SDL_BUTTON_LEFT, true);
            phase = PHASE_LEFT_HELD;
            press_time = now;
            break;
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
                push_key(true);
                push_key(false);
            } else if (max_fingers >= 4) {
                if (SDL_TextInputActive(vid_window()))
                    SDL_StopTextInput(vid_window());
                else
                    SDL_StartTextInput(vid_window());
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

static bool poll_gesture(SDL_Event *e)
{
    for (;;) {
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
        if (!SDL_PollEvent(e))
            return false;
        if (e->type == SDL_EVENT_FINGER_DOWN || e->type == SDL_EVENT_FINGER_MOTION
            || e->type == SDL_EVENT_FINGER_UP || e->type == SDL_EVENT_FINGER_CANCELED)
            finger_event(e);
        else
            return true;
    }
}

#endif

void touch_init(void)
{
#ifdef SDL_PLATFORM_IOS
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    enabled = true;
#endif
}

bool touch_poll_event(SDL_Event *e)
{
#ifdef SDL_PLATFORM_IOS
    if (enabled)
        return poll_gesture(e);
#endif
    return SDL_PollEvent(e);
}

void touch_mouse_state(float *x, float *y)
{
#ifdef SDL_PLATFORM_IOS
    if (enabled) {
        *x = px;
        *y = py;
        return;
    }
#endif
    SDL_GetMouseState(x, y);
}