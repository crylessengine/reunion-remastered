// What only iOS has (ios.m).
#pragma once

#include <SDL3/SDL_dialog.h>

// SDL has no file dialogs on iOS: shows the system's document picker, for a
// ZIP or ISO or a folder, and answers as SDL_ShowOpenFileDialog does.
void ios_choose_import(SDL_Window *window, bool folder, SDL_DialogFileCallback done);
// The file or folder picked last is no longer needed.
void ios_import_finished(void);
