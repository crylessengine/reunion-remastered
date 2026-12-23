#include "game/hud.h"

#include "game/dseg.h"
#include "game/gfx.h"
#include "platform/input.h"
#include "platform/video.h"

enum : int {
    LINE = HUD_LINE,
    CHAR = HUD_CHAR,
    BAR_H = HUD_BAR_H,
    FRAME = HUD_FRAME,
    BAR_Y = 33,    // where the status line is on the screen
    BAR_END = 12,  // the pillars at its ends
};

// The next line of s, at most `cols` characters, broken at a space.
static const char *next_line(const char *s, char *line, size_t cols)
{
    size_t n = SDL_strlen(s);
    if (n > cols) {
        n = cols;
        while (n > 0 && s[n] != ' ')
            n--;
        if (n == 0)
            n = cols;
    }
    SDL_memcpy(line, s, n);
    line[n] = '\0';
    s += n;
    while (*s == ' ')
        s++;
    return s;
}

int Hud_Lines(const char *s, size_t cols)
{
    char line[HUD_LINE_MAX + 1];
    int n = 0;
    for (; *s; n++)
        s = next_line(s, line, cols);
    return n;
}

// --- The canvas ----------------------------------------------------------------------

// Drawn over the frame like the frame itself is. Alpha 0: the game shows.
static uint32_t canvas[VID_HEIGHT][VID_WIDTH];
uint8_t Hud_Light;
uint64_t Hud_ClockMs;

void Hud_Clear(void)
{
    SDL_memset(canvas, 0, sizeof canvas);
}

uint8_t Hud_PictureLight(void)
{
    int brightest = 0;
    for (int i = 0; i < 256; i++)
        for (int k = 0; k < 3; k++)
            brightest = SDL_max(brightest, vid_palette[i][k] & 63);
    return (uint8_t)(SDL_min(brightest, 60) * 255 / 60);
}

static void put(int x, int y, uint32_t argb)
{
    if (x >= 0 && x < VID_WIDTH && y >= 0 && y < VID_HEIGHT)
        canvas[y][x] = argb;
}

static uint32_t argb(Color c)
{
    return 0xFF000000u | (uint32_t)(c.r * Hud_Light / 255) << 16 | (uint32_t)(c.g * Hud_Light / 255) << 8
           | (uint32_t)(c.b * Hud_Light / 255);
}

// The game's own pixel at (x, y), as the screen shows it.
static uint32_t of_screen(int x, int y)
{
    const uint8_t *c = vid_palette[vid_screen[y][x]];
    uint32_t v = 0xFF;
    for (int k = 0; k < 3; k++)
        v = v << 8 | (uint32_t)((c[k] & 63) * 255 / 63);
    return v;
}

void Hud_Fill(int x, int y, int w, int h, Color c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            put(i, j, argb(c));
}

// The game's font; a glyph's pixels are 0, 1 (the letter) and 2 (its shade).
void Hud_Text(int x, int y, const char *s, Color c)
{
    const Color shade = {(uint8_t)(c.r * 5 / 8), (uint8_t)(c.g * 3 / 4), (uint8_t)(c.b * 13 / 16)};
    for (; *s; s++, x += CHAR) {
        const uint8_t *g = ds.Gfx_Charset + gfx_glyph_offset(gfx_text_glyph((uint8_t)*s));
        for (int j = 0; *s != ' ' && j < 8; j++)
            for (int i = 0; i < CHAR; i++) {
                uint8_t v = g[j * 320 + i];
                if (v)
                    put(x + i, y + j, argb(v == 1 ? c : shade));
            }
    }
}

void Hud_TextRight(int x, int y, const char *s, Color c)
{
    Hud_Text(x - (int)SDL_strlen(s) * CHAR, y, s, c);
}

void Hud_TextCentered(int x, int y, const char *s, Color c)
{
    Hud_Text(x - (int)SDL_strlen(s) * CHAR / 2, y, s, c);
}

// Wrapped text; the y after it.
int Hud_Wrapped(int x, int y, const char *s, size_t cols, Color c)
{
    while (*s) {
        char line[HUD_LINE_MAX + 1];
        s = next_line(s, line, cols);
        Hud_Text(x, y, line, c);
        y += LINE;
    }
    return y;
}

// The status line's frame, `w` wide, with a title.
void Hud_TitleBar(int x, int y, int w, const char *title)
{
    for (int j = 0; j < BAR_H; j++)
        for (int i = 0; i < w; i++) {
            int from = i < BAR_END ? i : i >= w - BAR_END ? VID_WIDTH - (w - i) : BAR_END + 8;
            bool inside = i >= BAR_END && i < w - BAR_END && j >= FRAME && j < BAR_H - FRAME;
            put(x + i, y + j, inside ? argb(BLACK) : of_screen(from, BAR_Y + j));
        }
    Hud_Text(x + BAR_END + 4, y + 4, title, BLUE);
}

// A black box in a frame like the status line's.
void Hud_Box(int x, int y, int w, int h)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int in = SDL_min(SDL_min(i, w - 1 - i), SDL_min(j, h - 1 - j));
            bool low = in == j || in == i;  // lit from above
            int line = low ? in : BAR_H - 1 - in;
            put(x + i, y + j, in >= FRAME ? argb(BLACK) : of_screen(BAR_END + 8, BAR_Y + line));
        }
}

void Hud_Arrow(int x, int y, bool left, Color c)
{
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 2; k++) {
            int dx = left ? i + k : 4 - i - k;
            put(x + dx, y + 3 - i, argb(c));
            put(x + dx, y + 3 + i, argb(c));
        }
}

void Hud_Tick(int x, int y, Color c)
{
    static const int8_t up[7] = {2, 1, 0, 1, 2, 3, 4};  // above the lowest point
    for (int i = 0; i < 7; i++) {
        put(x + i, y + 5 - up[i], argb(c));
        put(x + i, y + 6 - up[i], argb(c));
    }
}

// One texture for good; a new renderer (tests) has destroyed its last.
typedef struct Sheet {
    SDL_Texture *texture;
    SDL_Renderer *owner;
} Sheet;

static bool fill_sheet(Sheet *s, SDL_Renderer *r)
{
    if (!s->texture || s->owner != r) {
        s->owner = r;
        s->texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                       VID_WIDTH, VID_HEIGHT);
        SDL_SetTextureBlendMode(s->texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(s->texture, SDL_SCALEMODE_PIXELART);
    }
    return s->texture && SDL_UpdateTexture(s->texture, nullptr, canvas, sizeof canvas[0]);
}

void Hud_Present(SDL_Renderer *r, uint8_t dim)
{
    static Sheet sheet;
    int w, h;
    SDL_RendererLogicalPresentation lp;
    SDL_Rect view;
    const bool viewport = SDL_RenderViewportSet(r);
    SDL_GetRenderViewport(r, &view);
    SDL_GetRenderLogicalPresentation(r, &w, &h, &lp);
    vid_view_picture(VID_WIDTH);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    if (dim) {
        SDL_SetRenderDrawColor(r, 0, 0, 0, dim);
        SDL_RenderFillRect(r, nullptr);
    }
    if (fill_sheet(&sheet, r))
        SDL_RenderTexture(r, sheet.texture, nullptr, nullptr);
    SDL_SetRenderLogicalPresentation(r, w, h, lp);
    SDL_SetRenderViewport(r, viewport ? &view : nullptr);
}

void Hud_PresentSide(SDL_Renderer *r, int w)
{
    static Sheet sheet;
    SDL_FRect to = vid_side_rect();
    const SDL_FRect from = {0, 0, (float)w, VID_HEIGHT};
    // Whole pixels for the letters if that leaves no gap.
    const float whole = SDL_floorf(to.w / (float)w) * (float)w;
    if (to.w - whole < to.w / 32)
        to.w = whole;
    vid_view_screen();
    if (fill_sheet(&sheet, r))
        SDL_RenderTexture(r, sheet.texture, &from, &to);
    vid_view_picture(vid_mode() == VID_MODE_12H ? VID12_WIDTH : VID_WIDTH);
}

// Events of an open window: false when it closes. The left button's press goes
// to *x, *y in the game's pixels (else -1), a key to *key.
bool Hud_WindowEvent(const SDL_Event *e, float *x, float *y, SDL_Keycode *key)
{
    *x = *y = -1;
    *key = 0;
    switch (e->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: {
        SDL_Event again = *e;  // for the game
        SDL_PushEvent(&again);
        return false;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        SDL_RenderCoordinatesFromWindow(vid_renderer(), e->button.x, e->button.y, x, y);
        *y /= 1.2f;
        break;
    case SDL_EVENT_KEY_DOWN:
        if (!e->key.repeat)
            *key = e->key.key;
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        vid_window_event(e);
        break;
    default:
        break;
    }
    return true;
}

void Hud_OpenWindow(void (*draw_it)(SDL_Renderer *))
{
    Hud_ClockMs = SDL_GetTicks();
    SDL_ShowCursor();
    vid_set_overlay(draw_it);
}

void Hud_ShowWindow(void)
{
    Hud_ClockMs = SDL_GetTicks();
    vid_present();
    SDL_Delay(15);
}

void Hud_CloseWindow(void)
{
    vid_set_overlay(nullptr);
    SDL_HideCursor();
    input_release();  // leaves no click or key for the game
    vid_present();
}
