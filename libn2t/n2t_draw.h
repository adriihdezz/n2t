#ifndef N2T_DRAW_H
#define N2T_DRAW_H

#include "n2t_proto.h"
#include "n2t_ring.h"

typedef struct n2t_draw_builder {
    n2t_buf buf;
    size_t depth;
} n2t_draw_builder;

typedef struct n2t_draw_iter {
    const uint8_t *next;
    size_t remaining, depth;
} n2t_draw_iter;

typedef struct n2t_draw_command {
    n2t_draw_header header;
    union {
        n2t_draw_fill_rect fill_rect;
        n2t_draw_rounded_rect rounded_rect;
        n2t_draw_line line;
        n2t_draw_cell_grid_delta cell_grid_delta;
        n2t_draw_text_run text_run;
        n2t_draw_blit_surface blit_surface;
        n2t_draw_clip_push clip_push;
        n2t_draw_clip_pop clip_pop;
        n2t_draw_clear clear;
    } body;
} n2t_draw_command;

/* Append functions take disjoint inputs and return zero or negative errno.
 * Finish returns a borrowed, length-prefixed DRAW_LIST payload valid until
 * the next mutation. Reset reuses allocated storage. */
int n2t_draw_builder_init(n2t_draw_builder *b);
void n2t_draw_builder_free(n2t_draw_builder *b);
void n2t_draw_builder_reset(n2t_draw_builder *b);
int n2t_draw_builder_finish(n2t_draw_builder *b, n2t_bytes *payload);
int n2t_draw_builder_fill_rect(n2t_draw_builder *b, const n2t_draw_fill_rect *cmd);
int n2t_draw_builder_rounded_rect(n2t_draw_builder *b, const n2t_draw_rounded_rect *cmd);
int n2t_draw_builder_line(n2t_draw_builder *b, const n2t_draw_line *cmd);
int n2t_draw_builder_cell_grid_delta(n2t_draw_builder *b, const n2t_draw_cell_grid_delta *cmd);
int n2t_draw_builder_text_run(n2t_draw_builder *b, const n2t_draw_text_run *cmd);
int n2t_draw_builder_blit_surface(n2t_draw_builder *b, const n2t_draw_blit_surface *cmd);
int n2t_draw_builder_clip_push(n2t_draw_builder *b, const n2t_draw_clip_push *cmd);
int n2t_draw_builder_clip_pop(n2t_draw_builder *b, const n2t_draw_clip_pop *cmd);
int n2t_draw_builder_clear(n2t_draw_builder *b, const n2t_draw_clear *cmd);

/* Init takes the full DRAW_LIST payload. Init_commands accepts the decoded
 * commands field. Keep input alive for the iterator and all returned slices.
 * Next returns 1 for a command, 0 at balanced end, or negative errno. */
int n2t_draw_iter_init(n2t_draw_iter *it, const void *payload, size_t len);
int n2t_draw_iter_init_commands(n2t_draw_iter *it, n2t_bytes commands);
int n2t_draw_iter_next(n2t_draw_iter *it, n2t_draw_command *cmd);

#endif
