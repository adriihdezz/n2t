#include "vt_images.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_PLACEMENTS = 4096, MAX_BYTES = 16 * 1024 * 1024 };

typedef struct {
    GhosttyImageLayer layer;
    int32_t z, col, row;
    uint32_t id, ox, oy, w, h, sx, sy, sw, sh;
} placement;

static int draw_order(const void *a, const void *b)
{
    const placement *p = a, *q = b;
    if (p->layer != q->layer) return p->layer < q->layer ? -1 : 1;
    if (p->z != q->z) return p->z < q->z ? -1 : 1;
    return (p->id > q->id) - (p->id < q->id);
}

typedef struct { int64_t left, top, x0, y0, x1, y1; } bounds;

static bounds clip(const placement *p, uint32_t width, uint32_t height, uint32_t cw, uint32_t ch)
{
    int64_t left = (int64_t)p->col * cw + p->ox, top = (int64_t)p->row * ch + p->oy;
    int64_t x0 = left > 0 ? left : 0, y0 = top > 0 ? top : 0;
    int64_t x1 = left + p->w, y1 = top + p->h;
    if (x1 > width) x1 = width;
    if (y1 > height) y1 = height;
    return (bounds){left, top, x0, y0, x1, y1};
}

static int draw(GhosttyKittyGraphics graphics, const placement *p, uint32_t width,
                uint32_t height, uint32_t cw, uint32_t ch, uint32_t stride, uint8_t *pixels,
                n2t_vt_image_cell *layers, uint32_t bg)
{
    GhosttyKittyGraphicsImage image = ghostty_kitty_graphics_image(graphics, p->id);
    if (!image) return 0;
    uint32_t w, h;
    GhosttyKittyImageFormat format;
    GhosttyString data;
    GhosttyKittyGraphicsImageData keys[] = {
        GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_WIDTH, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_HEIGHT,
        GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_FORMAT, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_PIXELS,
    };
    void *values[] = {&w, &h, &format, &data};
    if (ghostty_kitty_graphics_image_get_multi(image, 4, keys, values, NULL) != GHOSTTY_SUCCESS)
        return -EIO;
    if (format != GHOSTTY_KITTY_IMAGE_FORMAT_RGB && format != GHOSTTY_KITTY_IMAGE_FORMAT_RGBA)
        return 0;
    size_t bpp = format == GHOSTTY_KITTY_IMAGE_FORMAT_RGB ? 3 : 4;
    if (!data.ptr || (uint64_t)w * h > data.len / bpp ||
        p->sx >= w || p->sw > w - p->sx || p->sy >= h || p->sh > h - p->sy)
        return 0;

    uint32_t cols = width / cw, rows = height / ch;
    bool visible = false;
    bounds b = clip(p, width, height, cw, ch);
    for (int64_t y = b.y0; y < b.y1; y++) {
        size_t sy = p->sy + (uint64_t)(y - b.top) * p->sh / p->h;
        for (int64_t x = b.x0; x < b.x1; x++) {
            size_t sx = p->sx + (uint64_t)(x - b.left) * p->sw / p->w;
            const uint8_t *src = data.ptr + (sy * w + sx) * bpp;
            unsigned alpha = bpp == 4 ? src[3] : 255;
            if (!alpha) continue;
            visible = true;
            uint8_t *dst = pixels + (y * stride + x) * 4;
            if (x / cw < cols && y / ch < rows) {
                n2t_vt_image_cell *cell = &layers[(y / ch) * cols + x / cw];
                if (!cell->covered && cell->bg != bg) {
                    uint32_t c = cell->bg;
                    uint8_t color[] = {c >> 24, c >> 16, c >> 8, 255};
                    uint8_t *base = pixels + (y / ch * ch * stride + x / cw * cw) * 4;
                    for (uint32_t j = 0; j < ch; j++)
                        for (uint32_t i = 0; i < cw; i++)
                            memcpy(base + (j * stride + i) * 4, color, 4);
                }
                cell->covered = true;
                if (p->layer == GHOSTTY_IMAGE_LAYER_BELOW_BACKGROUND && cell->painted) continue;
                if (p->layer == GHOSTTY_IMAGE_LAYER_ABOVE_TEXT && alpha == 255) {
                    cell->hidden = true;
                    dst[3] = 0; /* Mark opaque coverage until all placements are drawn. */
                }
            }
            for (int c = 0; c < 3; c++)
                dst[c] = (src[c] * alpha + dst[c] * (255 - alpha) + 127) / 255;
        }
    }
    return visible;
}

int n2t_vt_images(n2t_vt *vt, GhosttyTerminal term, GhosttyRenderState state, uint32_t width,
                  uint32_t height, uint32_t cw, uint32_t ch, uint16_t pad_x, uint16_t pad_y,
                  uint32_t bg, uint8_t **pixels, n2t_vt_image_cell **layers)
{
    if (!pixels || !layers || (void *)pixels == layers) return -EINVAL;
    *pixels = NULL;
    *layers = NULL;
    if (!vt || !term || !state || !cw || !ch) return -EINVAL;
    if (width < cw + 2u * pad_x || height < ch + 2u * pad_y ||
        (uint64_t)width * height > MAX_BYTES / 4) return 0;
    uint32_t stride = width, pixel_count = width * height;
    width -= 2 * pad_x;
    height -= 2 * pad_y;

    GhosttyRenderStateImageIterator it = NULL;
    if (ghostty_render_state_image_iterator_new(NULL, &it) != GHOSTTY_SUCCESS) return -ENOMEM;
    placement *list = NULL;
    size_t count = 0;
    bool visible = false;
    int err = -EIO;
    if (ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &it)
        != GHOSTTY_SUCCESS) goto done;
    for (size_t i = 0; i < MAX_PLACEMENTS && ghostty_render_state_image_iterator_next(it); i++) {
        GhosttyImageProtocol protocol;
        if (ghostty_render_state_image_get(it, GHOSTTY_RENDER_STATE_IMAGE_DATA_PROTOCOL,
                                           &protocol) != GHOSTTY_SUCCESS) goto done;
        if (protocol != GHOSTTY_IMAGE_PROTOCOL_KITTY) continue;
        if (!list) {
            list = malloc(MAX_PLACEMENTS * sizeof(*list));
            if (!list) { err = -ENOMEM; goto done; }
        }
        placement *p = &list[count++];
        GhosttyRenderStateImageData keys[] = {
            GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_ID, GHOSTTY_RENDER_STATE_IMAGE_DATA_LAYER,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_Z, GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_COL,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_ROW,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_X,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_Y,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_WIDTH,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_HEIGHT,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_X, GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_Y,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_WIDTH,
            GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_HEIGHT,
        };
        void *values[] = {&p->id, &p->layer, &p->z, &p->col, &p->row, &p->ox, &p->oy,
                          &p->w, &p->h, &p->sx, &p->sy, &p->sw, &p->sh};
        if (ghostty_render_state_image_get_multi(it, sizeof(keys) / sizeof(*keys), keys,
                                                 values, NULL) != GHOSTTY_SUCCESS) goto done;
    }
    if (!count) { err = 0; goto done; }
    GhosttyKittyGraphics graphics = NULL;
    if (ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics)
        != GHOSTTY_SUCCESS || !graphics) goto done;
    qsort(list, count, sizeof(*list), draw_order);
    *pixels = malloc(pixel_count * 4);
    *layers = calloc((width / cw) * (height / ch), sizeof(**layers));
    if (!*pixels || !*layers) { err = -ENOMEM; goto done; }
    err = n2t_vt_image_backgrounds(vt, *layers, false);
    if (err) goto done;
    uint8_t color[] = {bg >> 24, bg >> 16, bg >> 8, 255};
    for (size_t i = 0; i < pixel_count; i++) memcpy(*pixels + i * 4, color, 4);
    uint8_t *origin = *pixels + (pad_y * stride + pad_x) * 4;

    size_t budget = 4 * (MAX_BYTES / 4); /* Four full-size viewport passes. */
    /* Reserve from the top down, then blend the retained placements bottom up. */
    size_t first = count;
    for (size_t i = count; i && budget; ) {
        const placement *p = &list[--i];
        bounds b = clip(p, width, height, cw, ch);
        if (b.x1 <= b.x0 || b.y1 <= b.y0 || !p->sw || !p->sh) continue;
        size_t area = (b.x1 - b.x0) * (b.y1 - b.y0);
        if (area > budget) continue;
        budget -= area;
        list[--first] = *p;
    }
    err = 0;
    for (size_t i = first; i < count; i++) {
        int result = draw(graphics, &list[i], width, height, cw, ch, stride, origin, *layers, bg);
        if (result < 0) { err = result; break; }
        if (result) visible = true;
    }
    /* shortcut: the raster precedes glyphs, so partial coverage needs a future overlay plane. */
    if (list[count - 1].layer == GHOSTTY_IMAGE_LAYER_ABOVE_TEXT) {
        uint32_t cols = width / cw, rows = height / ch;
        for (uint32_t y = 0; y < rows * ch; y++) {
            for (uint32_t x = 0; x < cols * cw; x++) {
                uint8_t *alpha = origin + (y * stride + x) * 4 + 3;
                if (*alpha) (*layers)[(y / ch) * cols + x / cw].hidden = false;
                *alpha = 255;
            }
        }
    }
done:
    if (err || !visible) {
        free(*pixels);
        free(*layers);
        *pixels = NULL;
        *layers = NULL;
    }
    free(list);
    ghostty_render_state_image_iterator_free(it);
    return err;
}
