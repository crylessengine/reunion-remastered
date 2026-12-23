// Finger gestures as mouse and key events (iPad, PS Vita): SDL's own
// touch-to-mouse emulation is switched off there, and this module turns finger
// events into mouse and key events itself. The Vita's buttons join in here
// (platform/pad.h).
#pragma once

#include <SDL3/SDL_events.h>

// A device that is only a screen to touch: the game fills it, and a line is
// typed on an on-screen keyboard.
#if defined SDL_PLATFORM_IOS || defined SDL_PLATFORM_VITA
#define TOUCH_SCREEN
#endif

// Starts the touch gestures (iPad, Vita): turns off SDL's own touch-to-mouse events.
void touch_init(void);
// SDL_PollEvent, with finger events turned into mouse and key events while
// the gestures are on; otherwise just SDL_PollEvent.
bool touch_poll_event(SDL_Event *e);
// The pointer's last position in window coordinates: the last finger's while
// the gestures are on, else SDL_GetMouseState's.
void touch_mouse_state(float *x, float *y);