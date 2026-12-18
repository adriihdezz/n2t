#include "term_output.h"
#include "pty.h"
#include "n2t_keys.h"
#include "n2t_paste.h"
#include "vt_selection.h"
#include "vt_render.h"
#include <ghostty/vt.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

struct n2t_term {
    n2t_pty pty;
    int exit_fd;
    n2t_vt *vt;
    n2t_theme theme;
    uint16_t cols, rows, cell_w, cell_h, col, row;
    uint32_t width, height;
    uint64_t frame_seq;
    n2t_buf pending, selection, last_frame;
    bool dragging, selected, focused;
    n2t_input_source source, paste_source;
    enum { TYPING, PASTE_PENDING, PASTE_BLOCKED } input;
    uint32_t selection_fg, selection_bg;
    uint32_t anchor, endpoint;
    int reply_error;
    char *title, *cwd;
    char live_cwd[PATH_MAX];
    bool redraw;
};

int n2t_term_fd(const n2t_term *t) { return t->pty.master_fd; }
int n2t_term_exit_fd(const n2t_term *t) { return t->exit_fd; }
pid_t n2t_term_pid(const n2t_term *t) { return t->pty.pid; }
bool n2t_term_want_write(const n2t_term *t) { return t->pending.len != 0; }
bool n2t_term_input_paused(const n2t_term *t)
{
    /* Leave room for one maximum-size paste and for replies generated
     * while draining PTY output, even when the child stops reading. */
    return t->pending.len >= N2T_MAX_PAYLOAD_LEN / 2;
}

bool n2t_term_alive(n2t_term *t) { return n2t_pty_alive(&t->pty); }
bool n2t_term_sync_output(const n2t_term *t) { return n2t_vt_sync_output(t->vt); }
uint64_t n2t_term_frame_seq(const n2t_term *t) { return t->frame_seq; }
const char *n2t_term_title(const n2t_term *t) { return n2t_vt_title(t->vt); }

#ifdef __linux__
bool n2t_term_fg_program(const n2t_term *t, char *out, size_t cap)
{
    pid_t pgid = tcgetpgrp(n2t_term_fd(t));
    if (pgid <= 0 || cap < 2) return false;
    char path[64];
    snprintf(path, sizeof path, "/proc/%ld/comm", (long)pgid);
    FILE *f = fopen(path, "re");
    if (!f) return false;
    size_t n = fread(out, 1, cap - 1, f);
    fclose(f);
    if (n && out[n - 1] == '\n') --n;
    out[n] = 0;
    for (size_t i = 0; i < n; ++i)
        if ((unsigned char)out[i] < 32 || out[i] == 127) out[i] = ' ';
    return n && n2t_valid_text((n2t_string){out, n});
}
#endif

const char *n2t_term_cwd(n2t_term *t)
{
    const char *cwd = n2t_vt_cwd(t->vt);
    if (*cwd) return cwd;
#ifdef __linux__
    if (t->pty.pid > 0) {
        char path[64];
        snprintf(path, sizeof path, "/proc/%ld/cwd", (long)t->pty.pid);
        ssize_t n = readlink(path, t->live_cwd, sizeof t->live_cwd - 1);
        if (n >= 0) t->live_cwd[n] = 0;
    }
#endif
    return t->live_cwd;
}

static int flush_input(n2t_term *t)
{
    while (t->pending.len) {
        ssize_t n = n2t_pty_write(&t->pty, n2t_buf_peek(&t->pending), t->pending.len);
        if (n == -EAGAIN || n == -EWOULDBLOCK) return 0;
        if (n <= 0) return n ? (int)n : -EIO;
        n2t_buf_consume(&t->pending, n);
    }
    return 0;
}

static int reserve_input(n2t_term *t, size_t len, uint8_t **out)
{
    /* Give a reader that resumed during this batch a chance to make room. */
    if (len > t->pending.limit - t->pending.len) {
        int rc = flush_input(t);
        if (rc) return rc;
    }
    int rc = n2t_buf_reserve(&t->pending, len);
    if (!rc) *out = t->pending.data + t->pending.off + t->pending.len;
    return rc;
}

static int commit_input(n2t_term *t, size_t len)
{
    /* A nonempty queue already hit EAGAIN. Let the PTY poll retry it
     * instead of issuing another write for each event in this batch. */
    bool queued = t->pending.len != 0;
    t->pending.len += len;
    return queued ? 0 : flush_input(t);
}

static int send_input(n2t_term *t, const void *data, size_t len)
{
    if (!len) return 0;
    if (!data) return -EINVAL;
    uint8_t *out;
    int rc = reserve_input(t, len, &out);
    if (rc) return rc;
    memcpy(out, data, len);
    return commit_input(t, len);
}

static void reply(void *ctx, const uint8_t *bytes, size_t len)
{
    n2t_term *t = ctx;
    if (!t->reply_error) t->reply_error = send_input(t, bytes, len);
}

static bool valid_grid(uint32_t cols, uint32_t rows)
{
    enum {
        /* Ghostty's terminal/page.zig caps each grapheme at 64 suffix codepoints. */
        CELL_BYTES = 18 + (1 + 64) * 4,
        RECT_BYTES = 26,
        FRAME_BYTES = 4 + 10 + 22 + RECT_BYTES, /* List, clear, grid, cursor. */
    };
    /* A drag selection can add one rectangle per row. */
    return cols && rows && cols <= UINT16_MAX && rows <= UINT16_MAX &&
           FRAME_BYTES + (uint64_t)rows * (RECT_BYTES + (uint64_t)cols * CELL_BYTES)
               <= N2T_MAX_PAYLOAD_LEN;
}

n2t_term *n2t_term_create(const n2t_term_opts *o)
{
    if (!o || !valid_grid(o->cols, o->rows) || !o->cell_w || !o->cell_h) {
        errno = EINVAL;
        return NULL;
    }
    n2t_term *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->pty.master_fd = -1;
    t->exit_fd = -1;
    t->cols = o->cols;
    t->rows = o->rows;
    t->cell_w = o->cell_w;
    t->cell_h = o->cell_h;
    t->width = (uint32_t)t->cols * t->cell_w;
    t->height = (uint32_t)t->rows * t->cell_h;
    t->theme = n2t_theme_env();
    t->selection_fg = o->selection_fg;
    t->selection_bg = o->selection_bg;
    t->redraw = true;
    if (o->cwd) snprintf(t->live_cwd, sizeof t->live_cwd, "%s", o->cwd);
    n2t_buf_init(&t->selection, N2T_MAX_PAYLOAD_LEN);
    /* Fits a 384 x 108 ASCII grid without reserving a maximum-size payload. */
    n2t_buf_init(&t->last_frame, 1024 * 1024);
    n2t_buf_init(&t->pending, 2 * N2T_MAX_PAYLOAD_LEN);
    t->vt = n2t_vt_create(t->cols, t->rows, o->scrollback, NULL, &t->theme);
    int rc = t->vt ? n2t_pty_spawn_surface(o->cwd, o->shell, o->argv, t->cols,
                                           t->rows, o->surface_id, &t->pty) : -ENOMEM;
    if (rc) {
        n2t_term_destroy(t);
        errno = -rc;
        return NULL;
    }
#ifdef SYS_pidfd_open
    t->exit_fd = syscall(SYS_pidfd_open, t->pty.pid, 0);
#endif
    n2t_vt_set_reply_cb(t->vt, reply, t);
    return t;
}

bool n2t_term_parse_selection(const char *s, uint32_t *fg, uint32_t *bg)
{
    const char *hex = "0123456789abcdefABCDEF";
    *fg = *bg = 0;
    if (!s) return true;
    if (strlen(s) != 13 || s[6] != '/' || strspn(s, hex) != 6 || strspn(s + 7, hex) != 6)
        return false;
    *fg = (strtoul(s, NULL, 16) << 8) | 0xff;
    *bg = (strtoul(s + 7, NULL, 16) << 8) | 0xff;
    return true;
}

void n2t_term_set_theme(n2t_term *t, const n2t_theme *theme, const char *selection)
{
    t->theme = *theme;
    n2t_term_parse_selection(selection, &t->selection_fg, &t->selection_bg);
    /* Match vt_backend's ANSI mapping and recolor already displayed cells. */
    static const unsigned ansi[] = {3, 8, 11, 10, 13, 14, 12, 6};
    char osc[512];
    int n = snprintf(osc, sizeof osc, "\033]10;#%06x\a\033]11;#%06x\a\033]12;#%06x\a",
                     theme->fg >> 8, theme->bg >> 8, theme->cursor >> 8);
    for (int i = 0; i < 16; ++i)
        n += snprintf(osc + n, sizeof osc - n, "\033]4;%d;#%06x\a", i, theme->base[ansi[i % 8]] >> 8);
    n2t_vt_feed(t->vt, (const uint8_t *)osc, n);
    n2t_buf_clear(&t->last_frame);
    t->redraw = true;
}

void n2t_term_destroy(n2t_term *t)
{
    if (!t) return;
    if (t->exit_fd >= 0) close(t->exit_fd);
    n2t_pty_close(&t->pty);
    if (t->vt) n2t_vt_destroy(t->vt);
    n2t_buf_free(&t->pending);
    n2t_buf_free(&t->selection);
    n2t_buf_free(&t->last_frame);
    free(t->title);
    free(t->cwd);
    free(t);
}

static int update(char **old, const char *value, bool *changed)
{
    *changed = strcmp(*old ? *old : "", value) != 0;
    if (!*changed) return 0;
    char *copy = strdup(value);
    if (!copy) return -ENOMEM;
    free(*old);
    *old = copy;
    return 0;
}

void n2t_term_end_drag(n2t_term *t)
{
    if (!t->dragging) return;
    t->dragging = false;
    t->redraw |= n2t_vt_copy_end(t->vt) || t->anchor != t->endpoint;
}

int n2t_term_poll_pty(n2t_term *t, bool *dirty, bool *title, bool *cwd, n2t_bytes *clip)
{
    if (!t || !dirty || !title || !cwd || !clip) return -EINVAL;
    *dirty = *title = *cwd = false;
    *clip = (n2t_bytes){0};
    int rc = flush_input(t);
    if (rc) return rc;
    bool eof = false;
    /* Yield to other panes and the network even under continuous output. */
    for (int i = 0; i < 64; i++) {
        uint8_t data[8192];
        ssize_t n = n2t_pty_read(&t->pty, data, sizeof data);
        if (n == -EAGAIN || n == -EWOULDBLOCK) break;
        if (n < 0) return (int)n;
        if (!n) { eof = true; break; }
        *dirty = true;
        rc = n2t_vt_feed(t->vt, data, n);
        if (rc || t->reply_error) return rc ? rc : t->reply_error;
    }
    if (*dirty && t->dragging && !n2t_vt_copy_hold(t->vt, 0, 0)) n2t_term_end_drag(t);
    if ((rc = update(&t->title, n2t_vt_title(t->vt), title)) ||
        (rc = update(&t->cwd, n2t_vt_cwd(t->vt), cwd))) return rc;
    size_t len;
    uint8_t *bytes = n2t_vt_take_osc52_clipboard(t->vt, &len);
    *clip = (n2t_bytes){bytes, (uint32_t)len};
    return eof;
}

int n2t_term_handle_text(n2t_term *t, const char *text, size_t len)
{
    return send_input(t, text, len);
}

void n2t_term_cancel_input(n2t_term *t)
{
    t->source = (n2t_input_source){0};
    if (t->input == PASTE_PENDING) t->input = PASTE_BLOCKED;
    n2t_term_end_drag(t);
}

int n2t_term_dispatch_keyboard(n2t_term *t, uint16_t op, const uint8_t *p, size_t n)
{
    /* Desktop source tags apply to one event. Direct attachments have no tag. */
    n2t_input_source source = t->source;
    t->source = (n2t_input_source){0};
    if (op == N2T_OP_INPUT_SOURCE) {
        n2t_input_source next;
        if (n2t_decode_input_source(&next, p, n) != (int)n || !next.viewer_id || !next.epoch)
            return -EPROTO;
        if (!next.kind) {
            n2t_term_cancel_input(t);
            return 0;
        }
        if (t->input == PASTE_PENDING && next.viewer_id == t->paste_source.viewer_id &&
            next.epoch != t->paste_source.epoch) t->input = PASTE_BLOCKED;
        if (next.kind == N2T_OP_KEY_EVENT || next.kind == N2T_OP_TEXT_INPUT ||
            next.kind == N2T_OP_TEXT_EDITING) t->source = next;
        return 0;
    }
    if (source.kind && source.kind != op) return -EPROTO;
    if (op == N2T_OP_KEY_EVENT) {
        n2t_key_event key;
        if (n2t_decode_key_event(&key, p, n) != (int)n) return -EPROTO;
        if (n2t_lookup(term_keys, key.hid_usage) == CMD_PASTE &&
            key.modifiers == (N2T_MODIFIER_CTRL | N2T_MODIFIER_SHIFT)) {
            t->paste_source = source;
            t->input = t->focused && key.action == N2T_KEY_ACTION_PRESS
                     ? PASTE_PENDING : PASTE_BLOCKED;
            return 0;
        }
        if (key.action != N2T_KEY_ACTION_RELEASE) t->input = TYPING;
        else if (t->input == PASTE_PENDING) t->input = PASTE_BLOCKED;
        return n2t_term_handle_key(t, &key);
    }
    if (op == N2T_OP_TEXT_EDITING) {
        n2t_text_editing edit;
        if (n2t_decode_text_editing(&edit, p, n) != (int)n) return -EPROTO;
        /* A new composition starts independent typing. Empty preedit only clears it. */
        if (edit.text.len && n2t_valid_text(edit.text)) t->input = TYPING;
        else if (t->input == PASTE_PENDING) t->input = PASTE_BLOCKED;
        return 0;
    }
    n2t_text_input e;
    if (op != N2T_OP_TEXT_INPUT || n2t_decode_text_input(&e, p, n) != (int)n) return -EPROTO;
    if (t->input == PASTE_BLOCKED) return 0;
    if (t->input == TYPING)
        return n2t_valid_text(e.text) ? n2t_term_handle_text(t, e.text.data, e.text.len) : 0;
    /* A cancelled or duplicate commit must not fall through as ordinary typing. */
    t->input = PASTE_BLOCKED;
    if (source.viewer_id != t->paste_source.viewer_id || source.epoch != t->paste_source.epoch)
        return 0;
    int rc = n2t_term_paste(t, e.text.data, e.text.len);
    return rc == -EINVAL ? 0 : rc;
}

int n2t_term_handle_focus(n2t_term *t, bool focused)
{
    n2t_term_cancel_input(t);
    t->focused = focused;
    return n2t_vt_focus_reporting(t->vt) ? send_input(t, focused ? "\033[I" : "\033[O", 3) : 0;
}

int n2t_term_dispatch_focus(n2t_term *t, bool focused, bool *dirty)
{
    int rc = n2t_term_handle_focus(t, focused);
    *dirty |= t->redraw;
    return rc;
}

int n2t_term_paste(n2t_term *t, const char *text, size_t len)
{
    if (!len) return 0;
    if (!n2t_paste_valid(text, len)) return -EINVAL;
    bool bracketed = n2t_vt_bracketed_paste(t->vt);
    size_t capacity = len + (bracketed ? 12 : 0);
    uint8_t *out;
    int rc = reserve_input(t, capacity, &out);
    if (rc) return rc;
    /* Ghostty mutates its source. Encode the private copy directly into
     * the queue and publish the bytes only after a successful encode. */
    char *copy = malloc(len);
    if (!copy) return -ENOMEM;
    memcpy(copy, text, len);
    size_t written;
    rc = ghostty_paste_encode(copy, len, bracketed, out, capacity, &written);
    free(copy);
    return rc ? -EINVAL : commit_input(t, written);
}

static uint16_t coordinate(float px, uint16_t cell, uint16_t count)
{
    if (!(px > 0)) return 0;
    return px / cell >= count ? count - 1 : (uint16_t)(px / cell);
}

static int mouse(n2t_term *t, unsigned button, unsigned action, unsigned mods, bool *sent)
{
    uint8_t data[128];
    size_t len;
    int rc = n2t_vt_encode_mouse(t->vt, t->col, t->row, button, action, mods,
                                 data, sizeof data, &len);
    if (rc) return rc;
    *sent = len != 0;
    return send_input(t, data, len);
}

static uint32_t selection_start(const n2t_term *t)
{
    return t->anchor < t->endpoint ? t->anchor : t->endpoint;
}

static uint32_t selection_end(const n2t_term *t)
{
    return t->anchor > t->endpoint ? t->anchor : t->endpoint;
}

int n2t_term_copy_begin(n2t_term *t, int *x, int *y)
{
    n2t_term_end_drag(t);
    uint16_t col, row;
    bool visible;
    int rc = n2t_vt_cursor(t->vt, &col, &row, &visible, NULL);
    if (rc) return rc;
    *x = visible ? col : 0;
    *y = visible ? row : 0;
    return n2t_vt_copy_begin(t->vt);
}

bool n2t_term_copy_hold(n2t_term *t, int scroll, int first)
{
    return n2t_vt_copy_hold(t->vt, scroll, first);
}

void n2t_term_copy_end(n2t_term *t)
{
    n2t_vt_copy_end(t->vt);
}

int n2t_term_copy_scroll(n2t_term *t, int lines, int *moved)
{
    uint64_t before, after;
    int rc = n2t_vt_viewport_offset(t->vt, &before);
    if (!rc) rc = n2t_vt_scroll_viewport(t->vt, -lines);
    if (!rc) rc = n2t_vt_viewport_offset(t->vt, &after);
    if (!rc) *moved = (int)((int64_t)before - (int64_t)after);
    return rc;
}

int n2t_term_copy_range(n2t_term *t, int x0, int y0, int x1, int y1, n2t_buf *out)
{
    return n2t_vt_copy_range(t->vt, x0, y0, x1, y1, out);
}

n2t_bytes n2t_term_take_selection(n2t_term *t)
{
    if (!t->selected) return (n2t_bytes){0};
    t->selected = false;
    return (n2t_bytes){t->selection.data, (uint32_t)t->selection.len};
}

static int copy_selection(n2t_term *t)
{
    if (t->dragging) {
        uint32_t a = selection_start(t), b = selection_end(t);
        if (a == b) {
            n2t_buf_clear(&t->selection);
            return 0;
        }
        int rc = n2t_term_copy_range(t, a % t->cols, a / t->cols, b % t->cols, b / t->cols,
                                     &t->selection);
        if (rc) return rc;
    }
    t->selected = t->selection.len != 0;
    return 0;
}

int n2t_term_handle_key(n2t_term *t, const n2t_key_event *key)
{
    if ((key->hid_usage == 6 || key->hid_usage == 0x70006) &&
        key->modifiers == (N2T_MODIFIER_CTRL | N2T_MODIFIER_SHIFT))
        return key->action == N2T_KEY_ACTION_PRESS ? copy_selection(t) : 0;
    uint8_t data[128];
    size_t len;
    int rc = n2t_vt_encode_key(t->vt, key->hid_usage, key->modifiers, key->action,
                               NULL, 0, data, sizeof data, &len);
    return rc ? rc : send_input(t, data, len);
}

int n2t_term_handle_pointer(n2t_term *t, const n2t_pointer_event *e)
{
    t->col = coordinate(e->x, t->cell_w, t->cols);
    t->row = coordinate(e->y, t->cell_h, t->rows);
    if (e->action > N2T_POINTER_ACTION_RELEASE || e->button > 5) return 0;
    uint32_t pos = (uint32_t)t->row * t->cols + t->col;
    if (t->dragging && (e->action == N2T_POINTER_ACTION_MOVE ||
                        (e->button == 1 && e->action == N2T_POINTER_ACTION_RELEASE))) {
        if (pos != t->endpoint) t->redraw = true;
        t->endpoint = pos;
        if (e->action == N2T_POINTER_ACTION_MOVE) return 0;
        int rc = copy_selection(t);
        n2t_term_end_drag(t);
        return rc;
    }
    bool sent;
    int rc = mouse(t, e->button, e->action, e->modifiers, &sent);
    if (!rc && !sent && e->button == 1 && e->action == N2T_POINTER_ACTION_PRESS) {
        n2t_term_end_drag(t);
        rc = n2t_vt_copy_begin(t->vt);
        if (rc) return rc;
        t->anchor = t->endpoint = pos;
        n2t_buf_clear(&t->selection);
        t->dragging = true;
        t->selected = false;
    }
    return rc;
}

int n2t_term_dispatch_pointer(n2t_term *t, const n2t_pointer_event *e, bool *dirty)
{
    /* Always update mouse coordinates and deliver application mouse reports.
     * Only local selection changes require painting before the PTY responds. */
    int rc = n2t_term_handle_pointer(t, e);
    *dirty |= t->redraw;
    return rc;
}

int n2t_term_handle_scroll(n2t_term *t, const n2t_scroll_event *e)
{
    bool dirty = false;
    return n2t_term_dispatch_scroll(t, e, &dirty);
}

int n2t_term_dispatch_scroll(n2t_term *t, const n2t_scroll_event *e, bool *dirty)
{
    if (!isfinite(e->dy) || !e->dy) return 0;
    n2t_term_end_drag(t);
    *dirty |= t->redraw;
    int steps = (int)fminf(100, ceilf(fabsf(e->dy)));
    for (int i = 0; i < steps; i++) {
        bool sent;
        int rc = mouse(t, e->dy > 0 ? 4 : 5, N2T_POINTER_ACTION_PRESS, e->modifiers, &sent);
        if (rc) return rc;
        if (!sent) {
            /* Wheel reports only affect the display when the application
             * responds. Local scrolling can also stop at either boundary. */
            int moved;
            rc = n2t_term_copy_scroll(t, e->dy > 0 ? steps : -steps, &moved);
            if (!rc) *dirty |= moved != 0;
            return rc;
        }
    }
    return 0;
}

int n2t_term_handle_resize(n2t_term *t, uint32_t w, uint32_t h)
{
    if (w == t->width && h == t->height) return t->reply_error;
    if (!w || !h) return -EINVAL;
    uint32_t cols = w / t->cell_w, rows = h / t->cell_h;
    if (!cols) cols = 1;
    if (!rows) rows = 1;
    if (!valid_grid(cols, rows)) return t->reply_error;
    n2t_term_end_drag(t);
    if (cols != t->cols || rows != t->rows) {
        int rc = n2t_pty_resize(&t->pty, cols, rows);
        if (rc) return rc;
        rc = n2t_vt_resize(t->vt, cols, rows);
        if (rc) {
            n2t_pty_resize(&t->pty, t->cols, t->rows);
            return rc;
        }
        t->cols = cols;
        t->rows = rows;
        t->col = t->row = 0;
    }
    t->width = w;
    t->height = h;
    n2t_buf_clear(&t->last_frame);
    t->redraw = true;
    return t->reply_error;
}

enum render_mode { INCREMENTAL, FULL_GRID, RETAINED_FRAME };

static int render(n2t_term *t, n2t_draw_builder *b, enum render_mode mode)
{
    size_t before = b->buf.len;
    bool highlight = t->dragging && t->anchor != t->endpoint;
    bool compact = mode == RETAINED_FRAME;
    if (mode == INCREMENTAL && highlight && !t->redraw) {
        /* A delta can leave selected cells untouched. Restore the base
         * before blending the entire translucent highlight again. */
        int pending = n2t_vt_draw_changed(t->vt);
        if (pending <= 0) return pending;
        compact = true;
    }
    uint32_t background;
    int changed = n2t_vt_background(t->vt, &background);
    if (changed < 0) return changed;
    /* The clear also covers partial cells at the right and bottom edges. */
    bool full = compact || mode == FULL_GRID || t->redraw || changed;
    int rc = full ? n2t_draw_builder_clear(b, &(n2t_draw_clear){background}) : 0;
    bool custom_selection = highlight && t->selection_fg && t->selection_bg;
    if (!rc && custom_selection)
        rc = n2t_vt_build_selected_frame(t->vt, b, compact ? background : 0,
                                         t->cell_w, t->cell_h, t->width, t->height,
                                         selection_start(t), selection_end(t),
                                         t->selection_fg, t->selection_bg);
    else if (!rc && compact)
        rc = n2t_vt_build_frame(t->vt, b, background, t->cell_w, t->cell_h, t->width, t->height);
    else if (!rc)
        rc = n2t_vt_build_draw_list(t->vt, b, full, t->cell_w, t->cell_h, t->width, t->height);
    if (!rc && highlight && !custom_selection && before != b->buf.len) {
        uint32_t start = selection_start(t), end = selection_end(t);
        while (!rc && start <= end) {
            uint32_t col = start % t->cols, count = t->cols - col;
            if (count > end - start + 1) count = end - start + 1;
            n2t_draw_fill_rect rect = {
                .x = col * t->cell_w, .y = (start / t->cols) * t->cell_h,
                .w = count * t->cell_w, .h = t->cell_h,
                .color = (t->theme.accent & 0xffffff00u) | 0x55u,
            };
            rc = n2t_draw_builder_fill_rect(b, &rect);
            start += count;
        }
    }
    if (rc) { b->buf.len = before; t->redraw = true; }
    else {
        t->redraw = false;
        if (b->buf.len == before) return 0;
        /* PTY rewrites can dirty rows without changing any visible command.
         * Compare only our appended commands, including cursor and selection. */
        size_t len = b->buf.len - before;
        const uint8_t *commands = b->buf.data + before;
        if (mode == RETAINED_FRAME && len == t->last_frame.len &&
            !memcmp(commands, t->last_frame.data, len)) {
            b->buf.len = before;
            return 0;
        }
        n2t_buf_clear(&t->last_frame);
        /* Oversize frames and allocation failures leave the cache empty. */
        if (mode == RETAINED_FRAME) (void)n2t_buf_write(&t->last_frame, commands, len);
        t->frame_seq++;
    }
    return rc;
}

int n2t_term_render(n2t_term *t, n2t_draw_builder *b, bool full)
{
    return render(t, b, full ? FULL_GRID : INCREMENTAL);
}

int n2t_term_render_frame(n2t_term *t, n2t_draw_builder *b, bool force)
{
    if (force) n2t_buf_clear(&t->last_frame);
    if (!force && !t->redraw) {
        int changed = n2t_vt_draw_changed(t->vt);
        if (changed <= 0) return changed;
    }
    /* Each list replaces the previous list in the viewer and in server replay. */
    return render(t, b, RETAINED_FRAME);
}

int n2t_term_submit_frame(n2t_client *client, uint32_t surface, n2t_term *t,
                          n2t_term_frame *f, int64_t now, bool retry, bool final)
{
    if (f->blink_deadline && now >= f->blink_deadline) f->dirty = true;
    if (!f->dirty && !f->force) return 0;
    if (!final && n2t_term_sync_output(t)) {
        if (!f->sync_deadline) f->sync_deadline = now + 32;
        if (now < f->sync_deadline) return 0;
    }
    if (n2t_client_want_write(client)) return 0;
    /* Release and timeout bypass ordinary input batching. */
    bool released = n2t_vt_take_sync_release(t->vt);
    if (!final && !f->force && !released && !f->sync_deadline &&
        !n2t_term_frame_due(retry, &f->deadline))
        return 0;

    int rc = n2t_vt_update_blink(t->vt, now, &f->blink_deadline);
    if (rc) return rc;
    n2t_draw_builder_reset(&f->draw);
    size_t before = f->draw.buf.len;
    rc = n2t_term_render_frame(t, &f->draw, f->force);
    if (!rc && before != f->draw.buf.len) {
        rc = n2t_client_send_draw_list(client, surface, &f->draw);
        if (!rc) rc = n2t_client_frame_commit(client, surface, n2t_term_frame_seq(t));
        if (!rc && !final) {
            rc = n2t_client_flush(client, 0);
            if (rc == -EAGAIN) rc = 0; /* POLLOUT resumes the remaining bytes. */
        }
    }
    if (!rc) {
        f->deadline = f->sync_deadline = 0;
        f->dirty = f->force = false;
    }
    return rc;
}
