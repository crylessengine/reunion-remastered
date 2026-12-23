// Buttons and sticks as mouse and key events (the PS Vita), next to the touch
// gestures (platform/touch.h), which hand the pad's events here and return
// what it makes of them. So every screen reads the pad like a mouse and a
// keyboard.
//
//                 in the game                  in a window or the port menu
//   sticks        move the pointer (right: slowly)
//   Cross         left button                  Space: choose
//   Circle        right button                 Escape: leave
//   Square        Back                         -
//   Triangle      the clock, held: hours run   Return: approve
//   D-pad         arrow keys: from target to target (game/keyplay.h)
//   L, R          previous, next target        previous, next page
//   Start, Select skip a cut-scene, else the port menu
//
// While a line is typed, Square deletes a letter.
#pragma once

#include <SDL3/SDL_events.h>

void pad_init(void);
// Is the event the pad's? Then it is dealt with.
bool pad_event(const SDL_Event *e);
// Once per round of the event loop: moves the pointer, repeats held keys.
void pad_tick(void);
// The next event the pad made; false: none.
bool pad_next(SDL_Event *e);
// Lets go of every button (the on-screen keyboard opened).
void pad_release(void);
