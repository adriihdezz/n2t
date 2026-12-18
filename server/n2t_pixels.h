#ifndef N2T_PIXELS_H
#define N2T_PIXELS_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

struct n2t_surface;

/* Take ownership of a surface-sized allocation with h full RGBA8 or
 * BGRA8 rows written at y. Requires valid bounds and no pending raster. */
void n2t_pixels_stage_rows(struct n2t_surface *s, uint8_t *pixels, uint16_t format,
                           uint32_t y, uint32_t h);

/* The single-threaded scene owns one reference. Only committed pixels
 * can be shared with replays. Keep the scene's packed RGBA pointer. */
typedef struct n2t_pixels {
    size_t refs;
    size_t blocked_refs; /* Scratch count during a raster pressure scan. */
    uint8_t rgba[];
} n2t_pixels;

static inline uint8_t *n2t_pixels_alloc(size_t bytes)
{
    if (bytes > SIZE_MAX - sizeof(n2t_pixels))
        return NULL;
    n2t_pixels *p = calloc(1, sizeof *p + bytes);
    if (!p)
        return NULL;
    p->refs = 1;
    return p->rgba;
}

static inline n2t_pixels *n2t_pixels_owner(uint8_t *rgba)
{
    return (n2t_pixels *)(rgba - offsetof(n2t_pixels, rgba));
}

static inline uint8_t *n2t_pixels_retain(uint8_t *rgba)
{
    ++n2t_pixels_owner(rgba)->refs;
    return rgba;
}

static inline void n2t_pixels_release(uint8_t *rgba)
{
    if (rgba) {
        n2t_pixels *p = n2t_pixels_owner(rgba);
        if (!--p->refs)
            free(p);
    }
}

#endif
