// What only iOS has (ios.m).
#pragma once

#include <SDL3/SDL_dialog.h>

// SDL has no file dialogs on iOS: shows the system's document picker, for a
// ZIP or ISO or a folder, and answers as SDL_ShowOpenFileDialog does.
void ios_choose_import(SDL_Window *window, bool folder, SDL_DialogFileCallback done);
// The file or folder picked last is no longer needed.
void ios_import_finished(void);

// Whether iOS keeps its on-screen keyboard away because it knows of a
// hardware one (a keyboard case, but also a Mac sharing its keyboard).
bool ios_hardware_keyboard(void);
// The game's own keyboard, for then: letters, digits, space, delete and
// return, sent as SDL events. At the top of the screen or the bottom.
void ios_keyboard_show(SDL_Window *window, bool top);
void ios_keyboard_hide(void);
bool ios_keyboard_shown(void);
