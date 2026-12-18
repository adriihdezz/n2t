#ifndef N2T_GRID_H
#define N2T_GRID_H

#include "n2t_draw.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Terminal cell dimensions in surface pixels. Resolve once at startup. */
typedef struct {
    int cw, ch;
} n2t_grid;

static inline n2t_grid n2t_grid_make(int cw, int ch)
{
    if (cw <= 0 || cw > UINT16_MAX || ch <= 0 || ch > UINT16_MAX)
        return (n2t_grid){10, 20};
    return (n2t_grid){cw, ch};
}

static inline int n2t_grid_dimension(const char *s)
{
    int n = 0;
    for (; s && *s; ++s) {
        if (*s < '0' || *s > '9') return 0;
        n = n * 10 + (*s - '0');
        if (n > UINT16_MAX) return 0;
    }
    return n;
}

static inline n2t_grid n2t_grid_env(void)
{
    int w = n2t_grid_dimension(getenv("N2T_TERM_CELL_W"));
    int h = n2t_grid_dimension(getenv("N2T_TERM_CELL_H"));
    if (w && h) return n2t_grid_make(w, h);
    int size = n2t_grid_dimension(getenv("N2T_TERM_FONT_SIZE"));
    if (!size) return n2t_grid_make(10, 20);
    /* Approximate the default 15x37 cell at 29 px when measurement is unavailable. */
    return n2t_grid_make((size * 15 + 14) / 29, (size * 37 + 14) / 29);
}

/* Count only complete cells. */
static inline int n2t_grid_cols(n2t_grid g, int width) { return width > 0 ? width / g.cw : 0; }
static inline int n2t_grid_rows(n2t_grid g, int height) { return height > 0 ? height / g.ch : 0; }
static inline int n2t_grid_x(n2t_grid g, int col) { return col * g.cw; }
static inline int n2t_grid_y(n2t_grid g, int row) { return row * g.ch; }

/* Pixel positions. Zero font and size select the renderer's terminal metrics. */
static inline int n2t_grid_span(n2t_draw_builder *b, float x, float y, const char *s, size_t len,
                                uint32_t color)
{
    if (len > UINT32_MAX) return -EOVERFLOW;
    n2t_draw_text_run run = {x, y, 0, 0, color, {s, (uint32_t)len}};
    return n2t_draw_builder_text_run(b, &run);
}

static inline int n2t_grid_text(n2t_draw_builder *b, float x, float y, const char *s, uint32_t color)
{
    return n2t_grid_span(b, x, y, s, strlen(s), color);
}

static inline int32_t n2t_grid_pixel(float x)
{
    if (x >= (float)INT32_MAX) return INT32_MAX;
    if (!(x > (float)INT32_MIN)) return INT32_MIN;
    return (int32_t)(x + (x < 0 ? -0.5f : 0.5f));
}

static inline int n2t_grid_fill(n2t_draw_builder *b, float x, float y, float w, float h,
                                uint32_t color)
{
    n2t_draw_fill_rect box = {n2t_grid_pixel(x), n2t_grid_pixel(y),
                              w > 0 ? (uint32_t)n2t_grid_pixel(w) : 0,
                              h > 0 ? (uint32_t)n2t_grid_pixel(h) : 0, color};
    return n2t_draw_builder_fill_rect(b, &box);
}

#endif
