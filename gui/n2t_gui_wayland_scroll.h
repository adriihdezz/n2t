#ifndef N2T_GUI_WAYLAND_SCROLL_H
#define N2T_GUI_WAYLAND_SCROLL_H

#include "n2t_gui_input.h"

static inline uint16_t n2t_gui_wayland_scroll_flags(uint16_t *active, bool sourced, bool finger,
                                                   uint16_t stops, float dx, float dy)
{
    /* A stop may omit axis_source even while the other axis keeps moving. */
    if (!sourced) {
        stops &= *active;
        finger = stops != 0;
    }
    if (finger) {
        if (dx) *active |= N2T_SCROLL_STOP_X;
        if (dy) *active |= N2T_SCROLL_STOP_Y;
    }
    *active &= ~stops;
    return finger ? N2T_SCROLL_FINGER | stops : 0;
}

/* One viewer window. Install after window creation, quit before SDL teardown.
 * Try queued native frames before the normal SDL event translator. */
#ifndef __EMSCRIPTEN__
void n2t_gui_wayland_scroll_init(SDL_Window *window);
void n2t_gui_wayland_scroll_quit(void);
bool n2t_gui_wayland_scroll_event(const SDL_Event *event, float density,
                                  n2t_gui_mapped_event *out);
#else
#define n2t_gui_wayland_scroll_init(window) ((void)0)
#define n2t_gui_wayland_scroll_quit() ((void)0)
#define n2t_gui_wayland_scroll_event(event, density, out) false
#endif

#endif
