#include "board_core.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>

enum {
    PRIMARY_BUTTON = 1,
    MAX_LINES = 8192,
    LINE_BYTES = N2T_DRAW_HEADER_SIZE + 6 * 4
};

typedef struct n2t_board_stroke {
    uint32_t client_id;
    float x, y;
    struct n2t_board_stroke *next;
} stroke;

static stroke **find_stroke(n2t_board *board, uint32_t client_id)
{
    stroke **link = &board->strokes;
    while (*link && (*link)->client_id != client_id)
        link = &(*link)->next;
    return link;
}

static void remove_stroke(stroke **link)
{
    stroke *old = *link;
    if (old) {
        *link = old->next;
        free(old);
    }
}

static bool inside(const n2t_board *board, float x, float y)
{
    return isfinite(x) && isfinite(y) && x >= 0 && (double)x < board->width &&
           y >= 0 && (double)y < board->height;
}

int n2t_board_init(n2t_board *board, size_t max_payload)
{
    *board = (n2t_board){0};
    int rc = n2t_draw_builder_init(&board->canvas);
    if (!rc) rc = n2t_board_clear(board);
    n2t_bytes payload;
    if (!rc) rc = n2t_draw_builder_finish(&board->canvas, &payload);
    if (!rc) {
        if (max_payload < payload.len + LINE_BYTES)
            rc = -EMSGSIZE;
        else {
            size_t lines = (max_payload - payload.len) / LINE_BYTES;
            board->max_lines = lines < MAX_LINES ? lines : MAX_LINES;
        }
    }
    if (rc) n2t_board_free(board);
    return rc;
}

void n2t_board_free(n2t_board *board)
{
    n2t_board_end_stroke(board);
    n2t_draw_builder_free(&board->canvas);
}

int n2t_board_clear(n2t_board *board)
{
    const n2t_draw_clear paper = {.color = 0xf8fafcff};
    n2t_draw_builder_reset(&board->canvas);
    int rc = n2t_draw_builder_clear(&board->canvas, &paper);
    if (rc) return rc;
    board->lines = 0;
    board->dirty = true;
    n2t_board_end_stroke(board);
    return 0;
}

void n2t_board_resize(n2t_board *board, uint32_t width, uint32_t height, float scale)
{
    if (board->width == width && board->height == height && board->scale == scale)
        return;
    board->width = width;
    board->height = height;
    board->scale = scale;
    stroke **link = &board->strokes;
    while (*link) {
        stroke *pen = *link;
        if (!pen->client_id || !inside(board, pen->x, pen->y))
            remove_stroke(link);
        else
            link = &pen->next;
    }
    /* A server resize can discard a draw list queued just before its commit. */
    board->dirty = true;
}

void n2t_board_end_stroke(n2t_board *board)
{
    while (board->strokes)
        remove_stroke(&board->strokes);
}

void n2t_board_cancel_pointer(n2t_board *board, uint32_t client_id)
{
    remove_stroke(find_stroke(board, client_id));
}

static int ink(n2t_board *board, float x1, float y1, float x2, float y2)
{
    /* The GUI renders a zero-length thick line as a dot. */
    const n2t_draw_line line = {
        .x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2, .width = 4, .color = 0x20344aff
    };
    int rc = n2t_draw_builder_line(&board->canvas, &line);
    if (rc) return rc;
    ++board->lines;
    board->dirty = true;
    return 0;
}

int n2t_board_pointer_from(n2t_board *board, uint32_t client_id, const n2t_pointer_event *event)
{
    bool press = event->action == N2T_POINTER_ACTION_PRESS;
    bool release = event->action == N2T_POINTER_ACTION_RELEASE;
    if ((press || release) && event->button != PRIMARY_BUTTON)
        return 0;
    if (!press && !release && event->action != N2T_POINTER_ACTION_MOVE &&
        event->action != N2T_POINTER_ACTION_LEAVE)
        return 0;

    stroke **link = find_stroke(board, client_id);
    float x = event->x, y = event->y;
    if (event->action == N2T_POINTER_ACTION_LEAVE || !inside(board, x, y) ||
        board->lines == board->max_lines) {
        remove_stroke(link);
        return 0;
    }

    /* MOVE carries no button state. Only a primary PRESS starts a stroke. */
    stroke *pen = *link;
    if (press) {
        if (!pen) {
            pen = calloc(1, sizeof *pen);
            if (!pen) return -ENOMEM;
            pen->client_id = client_id;
            *link = pen;
        }
        pen->x = x;
        pen->y = y;
    }
    if (!pen) return 0;

    int rc = 0;
    if (press || x != pen->x || y != pen->y)
        rc = ink(board, pen->x, pen->y, x, y);
    if (release || rc)
        remove_stroke(link);
    else {
        pen->x = x;
        pen->y = y;
    }
    return rc;
}

int n2t_board_pointer(n2t_board *board, const n2t_pointer_event *event)
{
    return n2t_board_pointer_from(board, 0, event);
}
