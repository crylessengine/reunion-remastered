// Port addition: panels and windows over the game's picture in its own look:
// its font, and frames copied from its status line. The objectives
// (game/hints.h) and the council (game/council.h) are drawn with it. They go
// onto a canvas of their own that the renderer lays over the frame; the
// game's frame buffer and data are only read.
#pragma once

#include <SDL3/SDL.h>
#include <stdint.h>

enum : int {
    HUD_CHAR = 6,       // a letter's width
    HUD_LINE = 9,       // from line to line
    HUD_BAR_H = 15,     // a title bar's height
    HUD_FRAME = 3,      // a box's frame
    HUD_LINE_MAX = 80,  // letters in a wrapped line
};

typedef struct Color {
    uint8_t r, g, b;
} Color;
// The colours of the game's text, and a few beside them.
static const Color BLUE = {60, 138, 227}, YELLOW = {200, 186, 0}, RED = {231, 69, 24},
                   TEAL = {158, 207, 207}, GREEN = {72, 178, 96}, WHITE = {243, 243, 243},
                   GREY = {104, 118, 130}, TRACK = {24, 56, 60}, BLACK = {0, 0, 0};

extern uint8_t Hud_Light;     // what is drawn is this bright, 0 to 255
extern uint64_t Hud_ClockMs;  // the time, for what blinks

// The picture's own brightness: 0 while it is faded out.
uint8_t Hud_PictureLight(void);

// The canvas, in the game's 320x200 pixels: empties it, draws on it, and
// lays it over the frame, which is darkened by `dim` first.
void Hud_Clear(void);
void Hud_Fill(int x, int y, int w, int h, Color c);
void Hud_Text(int x, int y, const char *s, Color c);
void Hud_TextRight(int x, int y, const char *s, Color c);
void Hud_TextCentered(int x, int y, const char *s, Color c);
int Hud_Lines(const char *s, size_t cols);  // wrapped at `cols` letters
int Hud_Wrapped(int x, int y, const char *s, size_t cols, Color c);  // the y after it
void Hud_TitleBar(int x, int y, int w, const char *title);
void Hud_Box(int x, int y, int w, int h);
void Hud_Arrow(int x, int y, bool left, Color c);
void Hud_Tick(int x, int y, Color c);
void Hud_Present(SDL_Renderer *r, uint8_t dim);
// The canvas's first w columns, over the side column (platform/video.h).
void Hud_PresentSide(SDL_Renderer *r, int w);

// A window while the game stands still: opens it, shows a frame of it (in a
// loop, with the events), and closes it.
void Hud_OpenWindow(void (*draw_it)(SDL_Renderer *));
void Hud_ShowWindow(void);
void Hud_CloseWindow(void);
// Its events: false when it has to close. The left button's press goes to
// *x, *y in the game's pixels (else -1), a key to *key (else 0).
bool Hud_WindowEvent(const SDL_Event *e, float *x, float *y, SDL_Keycode *key);
