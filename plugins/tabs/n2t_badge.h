#ifndef N2T_BADGE_H
#define N2T_BADGE_H

#include "n2t_grid.h"
#include "n2t_utf8.h"

/* TEXT_RUN uses viewer metrics, which may place glyphs outside the producer clip. */
static inline int n2t_label_draw(n2t_draw_builder *d, n2t_grid g, int x, int y, int width,
                                 const char *label, uint32_t color, bool marker)
{
    if (width <= 0 || !*label) return 0;
    size_t len = n2t_utf8_fit(label, strlen(label), width);
    if (!len) return 0;
    if (len > N2T_MAX_PAYLOAD_LEN) return -EMSGSIZE;
    n2t_draw_clip_push clip = {x, y, width * g.cw, g.ch};
    int rc = n2t_draw_builder_clip_push(d, &clip);
    n2t_buf cells;
    n2t_buf_init(&cells, N2T_MAX_PAYLOAD_LEN);
    n2t_cell cell = {.fg = color};
    n2t_draw_cell_grid_delta grid = {.x = x, .y = y, .cell_h = g.ch};
    while (!rc && len) {
        int cols;
        size_t bytes = n2t_utf8_next(label, len, &cols);
        cell.grapheme = (n2t_string){label, bytes};
        /* Never let a clipped WSS become WS. Ordinary text keeps its last visible glyph. */
        if (marker && bytes == len && label[len] && label[len] != ' ') {
            cell.grapheme = (n2t_string){"…", strlen("…")};
            cols = 1;
        }
        /* The renderer fits each glyph to one grid cell, including wide graphemes. */
        int cw = cols * g.cw;
        if (cells.len && (grid.cell_w != cw || cell.col == UINT16_MAX)) {
            grid.cells = (n2t_bytes){cells.data, cells.len};
            rc = n2t_draw_builder_cell_grid_delta(d, &grid);
            if (rc) break;
            grid.x = x;
            cell.col = 0;
            n2t_buf_clear(&cells);
        }
        grid.cell_w = cw > UINT16_MAX ? UINT16_MAX : cw;
        rc = n2t_buf_reserve(&cells, 18 + cell.grapheme.len);
        if (rc) break;
        int n = n2t_encode_cell(cells.data + cells.len, cells.cap - cells.len, &cell);
        if (n < 0) {
            rc = n;
            break;
        }
        cells.len += n;
        cell.col++;
        x += cw;
        label += bytes;
        len -= bytes;
    }
    grid.cells = (n2t_bytes){cells.data, cells.len};
    if (!rc) rc = n2t_draw_builder_cell_grid_delta(d, &grid);
    n2t_buf_free(&cells);
    if (!rc) rc = n2t_draw_builder_clip_pop(d, &(n2t_draw_clip_pop){0});
    return rc;
}

#endif
