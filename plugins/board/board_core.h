#ifndef N2T_BOARD_CORE_H
#define N2T_BOARD_CORE_H

#include "n2t_draw.h"
#include <stdbool.h>

typedef struct {
    /* Each commit replays this entire list for current and newly attached viewers. */
    n2t_draw_builder canvas;
    size_t max_lines, lines;
    uint32_t width, height;
    float scale;
    struct n2t_board_stroke *strokes;
    bool dirty;
} n2t_board;

int n2t_board_init(n2t_board *board, size_t max_payload);
void n2t_board_free(n2t_board *board);
int n2t_board_clear(n2t_board *board);
void n2t_board_resize(n2t_board *board, uint32_t width, uint32_t height, float scale);
void n2t_board_end_stroke(n2t_board *board);
void n2t_board_cancel_pointer(n2t_board *board, uint32_t client_id);
int n2t_board_pointer_from(n2t_board *board, uint32_t client_id, const n2t_pointer_event *event);
int n2t_board_pointer(n2t_board *board, const n2t_pointer_event *event);

#endif
