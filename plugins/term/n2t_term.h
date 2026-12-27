#ifndef N2T_TERM_H
#define N2T_TERM_H
#include "n2t_activity.h"
#include "n2t_draw.h"
#include "../../gui/n2t_theme.h"
#include <stdbool.h>
#include <sys/types.h>

typedef struct n2t_term n2t_term;
typedef struct {
    const char *cwd, *shell;
    char *const *argv;
    uint16_t cols, rows, cell_w, cell_h;
    uint32_t scrollback, surface_id;
    uint32_t selection_fg, selection_bg; /* RGBA, zero keeps the theme overlay */
    bool no_copy_on_select; /* Zero-initialized options copy on release. */
    uint32_t width, height; /* Surface pixels, or zero to request explicit cols/rows. */
} n2t_term_opts;

/* One event loop per instance. Create returns NULL with errno. */
n2t_term *n2t_term_create(const n2t_term_opts *opts);
void n2t_term_set_theme(n2t_term *t, const n2t_theme *theme, const char *selection,
                        const char *colors);
bool n2t_term_parse_selection(const char *s, uint32_t *fg, uint32_t *bg);
void n2t_term_destroy(n2t_term *t);
int n2t_term_fd(const n2t_term *t);
pid_t n2t_term_pid(const n2t_term *t);
bool n2t_term_want_write(const n2t_term *t);
int n2t_term_capture(n2t_term *t, uint32_t lines, bool scrollback, n2t_buf *out);
bool n2t_term_status(n2t_term *t, n2t_term_exit *status);
bool n2t_term_alive(n2t_term *t);
bool n2t_term_sync_output(const n2t_term *t);
uint64_t n2t_term_frame_seq(const n2t_term *t);
#ifdef __linux__
bool n2t_term_tab_label(const n2t_term *t, char *out, size_t cap);
#endif
/* Strings are borrowed until next poll or lookup. */
const char *n2t_term_title(const n2t_term *t);
const char *n2t_term_cwd(n2t_term *t);
n2t_activity n2t_term_activity(const n2t_term *t);
bool n2t_term_acknowledge(n2t_term *t, n2t_event_publish event);

/* Poll for POLLIN plus POLLOUT when want_write. Returns 1 on EOF (consume
 * final output first), 0 on success or negative errno. Free osc52->data. */
int n2t_term_poll_pty(n2t_term *t, bool *dirty, bool *title_changed,
                      bool *cwd_changed, n2t_bytes *osc52);
bool n2t_term_needs_redraw(const n2t_term *t);
int n2t_term_handle_key(n2t_term *t, const n2t_key_event *key);
int n2t_term_handle_text(n2t_term *t, const char *utf8, size_t len);
int n2t_term_handle_pointer(n2t_term *t, const n2t_pointer_event *event);
/* Consume a pending copy without clearing the highlight. Bytes are borrowed
 * until the next selection change or destroy. */
n2t_bytes n2t_term_take_selection(n2t_term *t);
int n2t_term_handle_scroll(n2t_term *t, const n2t_scroll_event *event);
/* Keep the current grid if the requested size exceeds the frame budget. */
int n2t_term_handle_resize(n2t_term *t, uint32_t width, uint32_t height);
int n2t_term_handle_focus(n2t_term *t, bool focused);
int n2t_term_paste(n2t_term *t, const char *utf8, size_t len);
int n2t_term_render(n2t_term *t, n2t_draw_builder *b, bool full_redraw);
/* Append a complete retained frame when the view changes or force is set. */
int n2t_term_render_frame(n2t_term *t, n2t_draw_builder *b, bool force);
#endif
