#ifndef N2T_PICKER_CORE_H
#define N2T_PICKER_CORE_H

#include "n2t_draw.h"
#include <stdbool.h>

typedef struct n2t_picker n2t_picker;
typedef enum {
    PICKER_LINES, PICKER_ALL, PICKER_RUNNING, PICKER_FOLDERS, PICKER_OVERVIEW
} n2t_picker_mode;
n2t_picker_mode n2t_picker_parse_mode(const char *name);
typedef enum {
    N2T_PICKER_NONE,
    N2T_PICKER_REDRAW,
    N2T_PICKER_ACCEPT,
    N2T_PICKER_ACCEPT_ALT,
    N2T_PICKER_CANCEL
} n2t_picker_action;

typedef struct {
    size_t index; /* original insertion index */
    const char *label, *subtitle;
    uint32_t start, end; /* fstr match span in bytes, end exclusive */
    int64_t score;
} n2t_picker_match;

/* Return borrowed multiline UTF-8 valid through render. */
typedef const char *(*n2t_picker_preview_cb)(void *ctx, const n2t_picker_match *item);

n2t_picker *n2t_picker_create(const char *prompt);
void n2t_picker_destroy(n2t_picker *p);
/* Populate before editing. Strings are copied. Returns zero or negative errno. */
int n2t_picker_add(n2t_picker *p, const char *label, const char *subtitle);
void n2t_picker_set_preview(n2t_picker *p, n2t_picker_preview_cb cb, void *ctx);
void n2t_picker_resize(n2t_picker *p, uint32_t width, uint32_t height, uint16_t cell_w,
                       uint16_t cell_h);
const char *n2t_picker_query(const n2t_picker *p);
size_t n2t_picker_count(const n2t_picker *p);
size_t n2t_picker_selection(const n2t_picker *p);
size_t n2t_picker_offset(const n2t_picker *p);
/* Borrowed until next mutation. NULL for an invalid rank or empty selection. */
const n2t_picker_match *n2t_picker_at(const n2t_picker *p, size_t rank);
const n2t_picker_match *n2t_picker_selected(const n2t_picker *p);

n2t_picker_action n2t_picker_handle_key(n2t_picker *p, const n2t_key_event *key);
bool n2t_picker_searching(const n2t_picker *p);
/* Insert an already edited query without interpreting navigation commands. */
n2t_picker_action n2t_picker_insert_text(n2t_picker *p, n2t_string text);
/* Slash starts search. Invalid UTF-8 and queries over 1024 bytes are ignored. */
n2t_picker_action n2t_picker_handle_text(n2t_picker *p, n2t_string text);
n2t_picker_action n2t_picker_handle_pointer(n2t_picker *p, const n2t_pointer_event *pointer);
n2t_picker_action n2t_picker_handle_scroll(n2t_picker *p, const n2t_scroll_event *scroll);
/* Append a complete frame to an initialized builder. */
int n2t_picker_render(const n2t_picker *p, n2t_draw_builder *b);

#endif
