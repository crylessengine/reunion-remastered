// Finger events as mouse and key events (platform/touch.h). iOS alone turns
// the gestures on, but they work the same with any video driver.
#include <SDL3/SDL.h>
#include <stdio.h>

#include "platform/touch.h"
#include "platform/video.h"

static int failures;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++; \
        } \
    } while (0)

enum : int { MAX_EVENTS = 32 };

static SDL_Event got[MAX_EVENTS];
static uint64_t at[MAX_EVENTS];
static int count;

// Reads events for `ms`, as the game's loops do, and keeps the mouse's and
// the keyboard's.
static void run(int ms)
{
    uint64_t end = SDL_GetTicks() + (uint64_t)ms;
    do {
        SDL_Event e;
        while (touch_poll_event(&e)) {
            CHECK(e.type < SDL_EVENT_FINGER_DOWN || e.type > SDL_EVENT_FINGER_CANCELED);
            bool ours = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP
                        || (e.type >= SDL_EVENT_MOUSE_MOTION && e.type <= SDL_EVENT_MOUSE_BUTTON_UP);
            if (ours && count < MAX_EVENTS) {
                got[count] = e;
                at[count++] = SDL_GetTicks();
            }
        }
        SDL_Delay(2);
    } while (SDL_GetTicks() < end);
}

static void finger(SDL_EventType type, int id, float x, float y)
{
    SDL_Event e = {.tfinger = {.type = type, .fingerID = (SDL_FingerID)id, .x = x, .y = y}};
    SDL_PushEvent(&e);
}

static void down(int id, float x) { finger(SDL_EVENT_FINGER_DOWN, id, x, 0.5f); }
static void up(int id) { finger(SDL_EVENT_FINGER_UP, id, 0, 0); }

static bool button(int i, uint8_t b, bool pressed)
{
    return i < count && got[i].type == (pressed ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP)
           && got[i].button.button == b && got[i].button.which == SDL_TOUCH_MOUSEID;
}

static bool key(int i, SDL_Keycode k, bool pressed)
{
    return i < count && got[i].type == (pressed ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP)
           && got[i].key.key == k;
}

int main(void)
{
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    if (!SDL_Init(SDL_INIT_VIDEO) || !vid_init("test"))
        return 1;
    touch_init();
    int w, h;
    SDL_GetWindowSize(vid_window(), &w, &h);
    run(20);

    // A quick tap: held long enough for a retrace to see.
    count = 0;
    down(1, 0.25f);
    up(1);
    run(150);
    CHECK(count == 3 && got[0].type == SDL_EVENT_MOUSE_MOTION);
    CHECK(button(1, SDL_BUTTON_LEFT, true) && button(2, SDL_BUTTON_LEFT, false));
    CHECK(SDL_fabsf(got[1].button.x - 0.25f * (float)w) < 1);
    CHECK(count == 3 && at[2] - at[1] >= 40);

    // Held: down by itself, up with the finger; a late second finger
    // neither clicks nor moves the pointer.
    count = 0;
    down(1, 0.25f);
    run(150);
    CHECK(count == 2 && button(1, SDL_BUTTON_LEFT, true));
    down(2, 0.75f);
    finger(SDL_EVENT_FINGER_MOTION, 2, 0.9f, 0.5f);
    run(30);
    CHECK(count == 2);
    up(2);
    up(1);
    run(30);
    CHECK(count == 3 && button(2, SDL_BUTTON_LEFT, false));

    // Two fingers: a right click and no left one.
    count = 0;
    down(1, 0.25f);
    run(20);
    down(2, 0.5f);
    run(100);
    up(1);
    up(2);
    run(120);
    CHECK(count == 3 && button(1, SDL_BUTTON_RIGHT, true) && button(2, SDL_BUTTON_RIGHT, false));

    // Three: the port menu.
    count = 0;
    down(1, 0.25f);
    down(2, 0.5f);
    down(3, 0.75f);
    run(30);
    up(1);
    up(2);
    up(3);
    run(100);
    CHECK(count == 3 && key(1, SDLK_F1, true) && key(2, SDLK_F1, false));

    // The app leaves while a finger holds the button: it is let go, F11
    // saves, and the loop goes on when the app is back at once.
    count = 0;
    down(1, 0.25f);
    run(120);
    SDL_Event e = {.type = SDL_EVENT_WILL_ENTER_BACKGROUND};
    SDL_PushEvent(&e);
    run(20);
    CHECK(count == 5 && button(2, SDL_BUTTON_LEFT, false) && key(3, SDLK_F11, true)
          && key(4, SDLK_F11, false));
    e.type = SDL_EVENT_DID_ENTER_FOREGROUND;
    SDL_PushEvent(&e);
    run(150);
    CHECK(count == 5);

    // The next gesture is a new one.
    count = 0;
    down(1, 0.5f);
    up(1);
    run(150);
    CHECK(count == 3 && button(1, SDL_BUTTON_LEFT, true) && button(2, SDL_BUTTON_LEFT, false));

    vid_shutdown();
    SDL_Quit();
    if (!failures)
        printf("ok\n");
    return failures != 0;
}
