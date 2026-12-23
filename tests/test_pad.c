// platform/pad.c: a gamepad's buttons and sticks as mouse and key events.
#include <SDL3/SDL.h>
#include <stdio.h>

#include "platform/input.h"
#include "platform/pad.h"
#include "platform/video.h"

static int failures;
#define CHECK(c) ((c) ? (void)0 : (void)(failures++, printf("%s:%d: %s\n", __FILE__, __LINE__, #c)))

static void button(SDL_GamepadButton b, bool down)
{
    SDL_Event e = {0};
    e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    e.gbutton.button = (Uint8)b;
    e.gbutton.down = down;
    CHECK(pad_event(&e));
}

static void stick(SDL_GamepadAxis a, Sint16 value)
{
    SDL_Event e = {0};
    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    e.gaxis.axis = (Uint8)a;
    e.gaxis.value = value;
    CHECK(pad_event(&e));
}

// The next event is this key's.
static bool key(SDL_Keycode k, bool down)
{
    SDL_Event e;
    return pad_next(&e) && e.type == (down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP) && e.key.key == k;
}

static bool nothing(void)
{
    SDL_Event e;
    return !pad_next(&e);
}

static bool tap(SDL_GamepadButton b, SDL_Keycode k)
{
    button(b, true);
    button(b, false);
    return key(k, true) && key(k, false) && nothing();
}

static void overlay(SDL_Renderer *r)
{
    (void)r;
}

int main(void)
{
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    if (!SDL_Init(SDL_INIT_VIDEO) || !vid_init("test"))
        return 77;
    SDL_Event e;

    // In the game: Cross is the left button, where the game's pointer is.
    input_set_mouse(100, 50, 0, 0);
    button(SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK(pad_next(&e) && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT);
    float x, y;
    SDL_RenderCoordinatesFromWindow(vid_renderer(), e.button.x, e.button.y, &x, &y);
    CHECK((int)x == 100 && (int)(y / 1.2f) == 50);
    // It is let go of as that, though a window has opened.
    vid_set_overlay(overlay);
    button(SDL_GAMEPAD_BUTTON_SOUTH, false);
    CHECK(pad_next(&e) && e.type == SDL_EVENT_MOUSE_BUTTON_UP && nothing());
    // In a window: keys.
    CHECK(tap(SDL_GAMEPAD_BUTTON_SOUTH, SDLK_SPACE));
    CHECK(tap(SDL_GAMEPAD_BUTTON_EAST, SDLK_ESCAPE));
    CHECK(tap(SDL_GAMEPAD_BUTTON_NORTH, SDLK_RETURN));
    CHECK(tap(SDL_GAMEPAD_BUTTON_START, SDLK_F1));
    stick(SDL_GAMEPAD_AXIS_LEFTX, 32767);
    pad_tick();
    SDL_Delay(30);
    pad_tick();
    CHECK(nothing());
    vid_set_overlay(nullptr);

    // The stick moves the pointer, both buttons open the port menu.
    SDL_Delay(30);
    pad_tick();
    CHECK(pad_next(&e) && e.type == SDL_EVENT_MOUSE_MOTION);
    SDL_RenderCoordinatesFromWindow(vid_renderer(), e.motion.x, e.motion.y, &x, &y);
    CHECK(x > 102 && x < 120 && (int)(y / 1.2f) == 50);
    pad_tick();
    CHECK(nothing());  // not again at once
    stick(SDL_GAMEPAD_AXIS_LEFTX, 3000);  // at rest it is not quite 0
    SDL_Delay(20);
    pad_tick();
    CHECK(nothing());
    CHECK(tap(SDL_GAMEPAD_BUTTON_START, SDLK_F1) && tap(SDL_GAMEPAD_BUTTON_BACK, SDLK_F1));
    // In a cut-scene they skip it.
    input_set_tap_keys(true);
    CHECK(tap(SDL_GAMEPAD_BUTTON_START, SDLK_ESCAPE) && tap(SDL_GAMEPAD_BUTTON_BACK, SDLK_ESCAPE));
    input_set_tap_keys(false);

    // A held arrow repeats; L is Shift+Tab.
    button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, true);
    CHECK(key(SDLK_DOWN, true));
    pad_tick();
    CHECK(nothing());
    SDL_Delay(450);
    pad_tick();
    CHECK(pad_next(&e) && e.key.key == SDLK_DOWN && e.key.repeat);
    pad_release();
    CHECK(key(SDLK_DOWN, false) && nothing());
    button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
    CHECK(pad_next(&e) && e.key.key == SDLK_TAB && (e.key.mod & SDL_KMOD_SHIFT));

    vid_shutdown();
    SDL_Quit();
    puts(failures ? "FAILED" : "ok");
    return failures != 0;
}
