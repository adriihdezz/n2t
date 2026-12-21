#ifndef TEST_BADGE_H
#define TEST_BADGE_H

#include "n2t_utf8.h"
#include <assert.h>

/* Reconstruct a clipped label and check each grapheme's actual drawing area. */
static n2t_draw_text_run badge_run(n2t_draw_iter *it, n2t_draw_cell_grid_delta grid,
                                   n2t_grid g, char *label)
{
    n2t_draw_text_run run = {.x = grid.x, .y = grid.y, .text.data = label};
    int x = grid.x;
    for (;;) {
        assert(grid.x == x && grid.y == run.y && grid.cell_h == g.ch);
        n2t_bytes bytes = grid.cells;
        int col = 0;
        while (bytes.len) {
            n2t_cell cell;
            int n = n2t_decode_cell(&cell, bytes.data, bytes.len);
            assert(n > 0 && !cell.row && cell.col == col && !cell.bg && !cell.style);
            bytes.data += n;
            bytes.len -= n;
            int width;
            assert(n2t_utf8_next(cell.grapheme.data, cell.grapheme.len, &width) == cell.grapheme.len);
            assert(grid.cell_w == width * g.cw);
            if (!run.text.len) run.color = cell.fg;
            assert(cell.fg == run.color && run.text.len + cell.grapheme.len < sizeof(((n2t_origin *)0)->label));
            memcpy(label + run.text.len, cell.grapheme.data, cell.grapheme.len);
            run.text.len += cell.grapheme.len;
            x += grid.cell_w;
            col++;
        }
        n2t_draw_iter next = *it;
        n2t_draw_command cmd;
        assert(n2t_draw_iter_next(&next, &cmd) > 0);
        if (cmd.header.opcode == N2T_DRAW_CLIP_POP) return run;
        assert(cmd.header.opcode == N2T_DRAW_CELL_GRID_DELTA);
        *it = next;
        grid = cmd.body.cell_grid_delta;
    }
}

#endif
