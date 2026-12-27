#ifndef N2T_GUI_INPUT_H
#define N2T_GUI_INPUT_H

#include <stdbool.h>
#include <SDL3/SDL.h>
#include "n2t_proto.h"
#include "n2t_origin.h"

#define N2T_MOD_SHIFT N2T_MODIFIER_SHIFT
#define N2T_MOD_CTRL  N2T_MODIFIER_CTRL
#define N2T_MOD_ALT   N2T_MODIFIER_ALT
#define N2T_MOD_SUPER N2T_MODIFIER_SUPER

typedef struct n2t_gui_mapped_event {
    uint16_t opcode; /* Zero for local signals. */
    bool quit, clipboard_sync, paste, outside_canvas, left_drag;
    union {
        n2t_clipboard_set clipboard;
        n2t_key_event key;
        n2t_text_input text;
        n2t_text_editing editing;
        n2t_pointer_event pointer;
        n2t_scroll_event scroll;
        n2t_resize_event resize;
        n2t_focus_event focus;
    };
    /* SDL details absent from the corresponding protocol messages. */
    Uint64 timestamp;
    SDL_Keycode keysym;
    SDL_Scancode scancode;
    float scroll_x, scroll_y;
    uint16_t scroll_pointer_mods; /* Physical keys only, even during pinch. */
} n2t_gui_mapped_event;

typedef struct {
    uint64_t generation, requested;
    unsigned outstanding;
    bool host_changed;
    char *pushed;
} n2t_gui_clipboard;

bool n2t_gui_clipboard_reply(n2t_gui_clipboard *clip, bool focused);
bool n2t_gui_take_paste(n2t_gui_clipboard *clip, uint64_t gesture, const char *text,
                        uint32_t limit, bool desktop, n2t_gui_mapped_event *out);

uint16_t n2t_gui_map_mods(SDL_Keymod sdl_mods);

static inline SDL_Keycode n2t_gui_stop_key(SDL_KeyboardEvent key)
{
    if (key.repeat) return SDLK_UNKNOWN;
    if (key.key == SDLK_ESCAPE) return SDLK_ESCAPE;
    SDL_Keycode code = SDL_tolower(key.key);
    SDL_Keymod allowed = SDL_KMOD_CAPS | SDL_KMOD_NUM | SDL_KMOD_SCROLL;
    if (code == SDLK_Y || code == SDLK_N) allowed |= SDL_KMOD_SHIFT;
    return key.mod & ~allowed ? SDLK_UNKNOWN : code;
}

/* True for a mapped message or local signal. Text borrows ev->text.text.
 * Mouse events lack keyboard modifiers and enter/leave lack coordinates.
 * Pinch phases carry scroll flags and fallback Ctrl. The caller supplies
 * pointer position and physical modifiers before transmission.
 * Pass a zero-initialized scale per Wayland viewer, NULL on other drivers. */
bool n2t_gui_translate_event(const SDL_Event *ev, float content_scale,
                             float *wayland_pinch, n2t_gui_mapped_event *out);

enum { N2T_GUI_ORIGIN_HEIGHT = 4 };

static inline int n2t_gui_origin_height(const n2t_origin *origin)
{
    if (!origin || (origin->kind == N2T_ORIGIN_LOCAL && !origin->read_only)) return 0;
    return N2T_GUI_ORIGIN_HEIGHT;
}

static inline SDL_Rect n2t_gui_content(int w, int h, const n2t_origin *origin)
{
    int top = n2t_gui_origin_height(origin);
    return (SDL_Rect){0, top, w, SDL_max(0, h - top)};
}

/* Fit into the content area in output pixels. Map input back before routing. */
static inline SDL_Rect n2t_gui_fit_canvas(int w, int h, int canvas_w, int canvas_h)
{
    if (w <= 0 || h <= 0 || canvas_w <= 0 || canvas_h <= 0) return (SDL_Rect){0};
    int width = w, height = h;
    if ((int64_t)w * canvas_h > (int64_t)h * canvas_w)
        width = SDL_max(1, (int64_t)h * canvas_w / canvas_h);
    else
        height = SDL_max(1, (int64_t)w * canvas_h / canvas_w);
    return (SDL_Rect){(w - width) / 2, (h - height) / 2, width, height};
}

bool n2t_gui_canvas_event(n2t_gui_mapped_event *event, SDL_Rect rect, int canvas_w, int canvas_h);

/* Zero canvas dimensions select an unscaled desktop. */
bool n2t_gui_viewer_event(n2t_gui_mapped_event *event, SDL_Rect content, int canvas_w, int canvas_h);

bool n2t_gui_mouse_hidden(bool hidden, const SDL_Event *event, bool enabled);

#endif
