#include "nvim_ui.h"
#include "../../gui/n2t_theme.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t fg, bg;
    uint16_t style;
    bool reverse;
} highlight;
// Leave room for the grid command, cursor and DRAW_LIST framing.
enum { MAX_CELLS = 800000, MAX_GRAPHEME = 4096, CELL_HEADER = 18 };
typedef struct {
    uint16_t hl;
    bool dirty;
    uint32_t len;
    union {
        char small[8];
        char *large;
    };
} cell;
typedef struct {
    char shape;
    unsigned percent;
} cursor_style;
struct n2t_nvim_ui {
    int cols, rows, x, y;
    cell *cells;
    highlight *attrs;
    size_t attr_count;
    uint32_t fg, bg;
    bool flushed, all, styles;
    cursor_style modes[64];
    unsigned mode;
    char *title, *font;
};
n2t_nvim_ui *n2t_nvim_new(void)
{
    n2t_nvim_ui *u = calloc(1, sizeof *u);
    if (u) {
        n2t_theme theme = n2t_theme_env();
        u->fg = theme.fg;
        u->bg = theme.bg;
        u->x = -1;
    }
    return u;
}

static void erase(cell *c)
{
    if (c->len > sizeof c->small)
        free(c->large);
    *c = (cell){.dirty = true, .len = 1, .small = " "};
}

static void clear(n2t_nvim_ui *u)
{
    for (int i = 0; i < u->cols * u->rows; i++)
        erase(&u->cells[i]);
}

static void destroy_grid(n2t_nvim_ui *u)
{
    clear(u);
    free(u->cells);
    u->cells = NULL;
    u->cols = u->rows = 0;
    u->x = -1;
}

void n2t_nvim_free(n2t_nvim_ui *u)
{
    if (!u)
        return;
    destroy_grid(u);
    free(u->attrs);
    free(u->font);
    free(u->title);
    free(u);
}
const char *n2t_nvim_title(const n2t_nvim_ui *u) { return u->title ? u->title : "n2t-nvim"; }
static int number(n2t_mp v)
{
    if (v.type == MP_UINT && v.u <= INT32_MAX)
        return (int)v.u;
    if (v.type == MP_INT && v.i >= -INT32_MAX && v.i <= INT32_MAX)
        return (int)v.i;
    return INT32_MIN;
}

static n2t_mp lookup(n2t_mp map, const char *name)
{
    n2t_mp k, v;
    if (map.type == MP_MAP)
        while (mp_next(&map, &k) && mp_next(&map, &v))
            if (mp_is(k, name))
                return v;
    return (n2t_mp){0};
}

static bool yes(n2t_mp v) { return v.type == MP_BOOL && v.boolean; }
static uint32_t color(n2t_mp v, uint32_t fallback)
{
    int rgb = number(v);
    return rgb < 0 || rgb > 0xffffff ? fallback : ((uint32_t)rgb << 8) | 255;
}

static int define(n2t_nvim_ui *u, int id, n2t_mp map)
{
    if (id < 0 || id > UINT16_MAX || map.type != MP_MAP)
        return -EINVAL;
    if ((size_t)id >= u->attr_count) {
        size_t count = ((size_t)id + 1) * 2;
        highlight *p = realloc(u->attrs, count * sizeof *p);
        if (!p)
            return -ENOMEM;
        memset(p + u->attr_count, 0, (count - u->attr_count) * sizeof *p);
        u->attrs = p;
        u->attr_count = count;
    }
    highlight h = {.fg = color(lookup(map, "foreground"), 0),
                   .bg = color(lookup(map, "background"), 0),
                   .reverse = yes(lookup(map, "reverse"))};
    if (yes(lookup(map, "bold")))
        h.style |= N2T_CELL_STYLE_BOLD;
    if (yes(lookup(map, "italic")))
        h.style |= N2T_CELL_STYLE_ITALIC;
    if (yes(lookup(map, "underline")))
        h.style |= N2T_CELL_STYLE_UNDERLINE;
    if (yes(lookup(map, "strikethrough")))
        h.style |= N2T_CELL_STYLE_STRIKETHROUGH;
    u->attrs[id] = h;
    if (!u->all)
        for (int i = 0; i < u->rows * u->cols; i++)
            if (u->cells[i].hl == id)
                u->cells[i].dirty = true;
    return 0;
}

static cell *at(n2t_nvim_ui *u, int y, int x) { return &u->cells[y * u->cols + x]; }
static int resize(n2t_nvim_ui *u, int w, int h)
{
    if (w < 1 || h < 1 || w > UINT16_MAX || h > UINT16_MAX || w > MAX_CELLS / h)
        return -EINVAL;
    cell *p = calloc((size_t)(w * h), sizeof *p);
    if (!p)
        return -ENOMEM;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            cell *c = &p[y * w + x];
            if (y < u->rows && x < u->cols) {
                *c = *at(u, y, x);
                *at(u, y, x) = (cell){0};
            } else
                erase(c);
        }
    bool hide = u->x >= w || u->y >= h;
    clear(u);
    free(u->cells);
    u->cells = p;
    u->cols = w;
    u->rows = h;
    u->all = true;
    if (hide)
        u->x = -1;
    return 0;
}

static int line(n2t_nvim_ui *u, int y, int x, n2t_mp items)
{
    if (y < 0 || y >= u->rows || x < 0 || x > u->cols || items.type != MP_ARRAY)
        return -EINVAL;
    int hl = 0;
    n2t_mp item, s, v;
    while (mp_next(&items, &item)) {
        if (item.type != MP_ARRAY || !mp_next(&item, &s) || s.type != MP_STR)
            return -EINVAL;
        if (mp_next(&item, &v))
            hl = number(v);
        int repeat = mp_next(&item, &v) ? number(v) : 1;
        if (hl < 0 || hl > UINT16_MAX || repeat < 0 || repeat > u->cols - x || s.len > MAX_GRAPHEME)
            return -EINVAL;
        while (repeat--) {
            cell *c = at(u, y, x++);
            erase(c);
            if (s.len > sizeof c->small) {
                c->large = malloc(s.len);
                if (!c->large)
                    return -ENOMEM;
                memcpy(c->large, s.data, s.len);
            } else
                memcpy(c->small, s.data, s.len);
            c->len = s.count;
            c->hl = (uint16_t)hl;
        }
    }
    return 0;
}

static int scroll_grid(n2t_nvim_ui *u, int t, int b, int l, int r, int dy, int dx)
{
    if (t < 0 || t >= b || b > u->rows || l < 0 || l >= r || r > u->cols || dy < t - b ||
        dy > b - t || dx < l - r || dx > r - l)
        return -EINVAL;
    if (!dy && !dx)
        return 0;
    /* Traverse toward the source, moving ownership of long graphemes. */
    for (int i = t; i < b; i++)
        for (int j = l; j < r; j++) {
            int y = dy < 0 ? b - 1 - (i - t) : i, x = dx < 0 ? r - 1 - (j - l) : j;
            cell *dst = at(u, y, x);
            erase(dst);
            if (y + dy >= t && y + dy < b && x + dx >= l && x + dx < r) {
                cell *src = at(u, y + dy, x + dx);
                *dst = *src;
                dst->dirty = true;
                *src = (cell){0};
            }
        }
    return 0;
}

static int save(char **dst, n2t_mp v)
{
    if (v.type != MP_STR)
        return -EINVAL;
    char *p = malloc(v.len + 1);
    if (!p)
        return -ENOMEM;
    memcpy(p, v.data, v.len);
    p[v.len] = 0;
    free(*dst);
    *dst = p;
    return 0;
}

static int event(n2t_nvim_ui *u, n2t_mp name, n2t_mp args)
{
    if (args.type != MP_ARRAY)
        return -EINVAL;
    n2t_mp a[7] = {0};
    int n[7];
    for (int i = 0; i < 7; i++) {
        mp_next(&args, &a[i]);
        n[i] = number(a[i]);
    }
    if (mp_is(name, "flush")) {
        u->flushed = true;
        return 0;
    }
    if (mp_is(name, "default_colors_set")) {
        n2t_theme theme = n2t_theme_env();
        u->fg = color(a[0], theme.fg);
        u->bg = color(a[1], theme.bg);
        u->all = true;
    } else if (mp_is(name, "hl_attr_define"))
        return define(u, n[0], a[1]);
    else if (mp_is(name, "set_title"))
        return save(&u->title, a[0]);
    else if (mp_is(name, "option_set") && mp_is(a[0], "guifont"))
        return save(&u->font, a[1]);
    else if (mp_is(name, "mode_info_set")) {
        u->styles = yes(a[0]);
        memset(u->modes, 0, sizeof u->modes);
        n2t_mp m;
        for (int i = 0; i < 64 && mp_next(&a[1], &m); i++) {
            n2t_mp shape = lookup(m, "cursor_shape");
            int pct = number(lookup(m, "cell_percentage"));
            u->modes[i] = (cursor_style){mp_is(shape, "vertical")     ? 'v'
                                         : mp_is(shape, "horizontal") ? 'h'
                                                                      : 'b',
                                         pct > 0 && pct <= 100 ? (unsigned)pct : 25};
        }
    } else if (mp_is(name, "mode_change"))
        u->mode = n[1] >= 0 && n[1] < 64 ? (unsigned)n[1] : 0;
    else if (n[0] == 1) { /* ext_linegrid without ext_multigrid uses grid 1. */
        if (mp_is(name, "grid_resize"))
            return resize(u, n[1], n[2]);
        if (mp_is(name, "grid_destroy"))
            destroy_grid(u);
        if (mp_is(name, "grid_clear"))
            clear(u);
        if (mp_is(name, "grid_line"))
            return line(u, n[1], n[2], a[3]);
        if (mp_is(name, "grid_scroll"))
            return scroll_grid(u, n[1], n[2], n[3], n[4], n[5], n[6]);
        if (mp_is(name, "grid_cursor_goto")) {
            if (n[1] < 0 || n[1] >= u->rows || n[2] < 0 || n[2] >= u->cols)
                return -EINVAL;
            if (u->x >= 0)
                at(u, u->y, u->x)->dirty = true;
            u->y = n[1];
            u->x = n[2];
        }
    }
    return 0;
}

int n2t_nvim_redraw(n2t_nvim_ui *u, n2t_mp msg)
{
    n2t_mp type, method, groups, g, name, args;
    if (msg.type != MP_ARRAY || !mp_next(&msg, &type) || number(type) != 2 ||
        !mp_next(&msg, &method) || !mp_is(method, "redraw"))
        return 0;
    if (!mp_next(&msg, &groups) || groups.type != MP_ARRAY)
        return -EINVAL;
    while (mp_next(&groups, &g)) {
        if (g.type != MP_ARRAY || !mp_next(&g, &name) || name.type != MP_STR)
            return -EINVAL;
        while (mp_next(&g, &args)) {
            int rc = event(u, name, args);
            if (rc < 0)
                return rc;
        }
    }
    return u->flushed;
}

int n2t_nvim_build_draw_list(n2t_nvim_ui *u, n2t_draw_builder *b, bool full, uint16_t w, uint16_t h)
{
    if (!w || !h)
        return -EINVAL;
    if (full)
        u->all = true;
    if (!u->flushed)
        return 0;
    mp_buf bytes = {0};
    int rc = 0;
    for (int y = 0; y < u->rows; y++)
        for (int x = 0; x < u->cols; x++) {
            cell *c = at(u, y, x);
            if (!u->all && !c->dirty && !(x == u->x && y == u->y))
                continue;
            highlight a = c->hl < u->attr_count ? u->attrs[c->hl] : (highlight){0};
            uint32_t fg = a.fg ? a.fg : u->fg, bg = a.bg ? a.bg : u->bg;
            n2t_cell value = {(uint16_t)x,
                              (uint16_t)y,
                              a.reverse ? bg : fg,
                              a.reverse ? fg : bg,
                              a.style,
                              {c->len > sizeof c->small ? c->large : c->small, c->len}};
            uint8_t tmp[MAX_GRAPHEME + CELL_HEADER];
            int size = n2t_encode_cell(tmp, sizeof tmp, &value);
            if (size < 0) {
                rc = size;
                goto done;
            }
            if (bytes.len + (size_t)size > N2T_MAX_PAYLOAD_LEN - 64) {
                rc = -E2BIG;
                goto done;
            }
            mp_append(&bytes, tmp, (size_t)size);
            if (bytes.error) {
                rc = bytes.error;
                goto done;
            }
        }
    if (bytes.len) {
        n2t_draw_cell_grid_delta d = {0, 0, w, h, {bytes.data, (uint32_t)bytes.len}};
        rc = n2t_draw_builder_cell_grid_delta(b, &d);
        if (rc < 0)
            goto done;
    }
    if (u->x >= 0) {
        cursor_style s = u->styles ? u->modes[u->mode] : (cursor_style){0};
        int64_t x = (int64_t)u->x * w, y = (int64_t)u->y * h;
        if (x > INT32_MAX || y + h > INT32_MAX) {
            rc = -ERANGE;
            goto done;
        }
        n2t_draw_fill_rect r = {(int32_t)x, (int32_t)y, w, h, (u->fg & 0xffffff00u) | 128};
        if (s.shape == 'v')
            r.w = (w * s.percent + 99) / 100;
        if (s.shape == 'h') {
            r.h = (h * s.percent + 99) / 100;
            r.y += h - (int32_t)r.h;
        }
        rc = n2t_draw_builder_fill_rect(b, &r);
        if (rc < 0)
            goto done;
    }
    for (int i = 0; i < u->cols * u->rows; i++)
        u->cells[i].dirty = false;
    u->all = u->flushed = false;
    rc = 1;
done:
    mp_free(&bytes);
    return rc;
}

static void modifiers(char *out, unsigned mods)
{
    snprintf(out, 9, "%s%s%s%s", mods & N2T_MODIFIER_CTRL ? "C-" : "",
             mods & N2T_MODIFIER_ALT ? "M-" : "", mods & N2T_MODIFIER_SHIFT ? "S-" : "",
             mods & N2T_MODIFIER_SUPER ? "D-" : "");
}

int n2t_nvim_key_to_vim_notation(const n2t_key_event *e, char *out, size_t cap)
{
    static const char *const keys[] = {
        [40] = "CR",    [41] = "Esc",    [42] = "BS",   [43] = "Tab", [73] = "Insert",
        [74] = "Home",  [75] = "PageUp", [76] = "Del",  [77] = "End", [78] = "PageDown",
        [79] = "Right", [80] = "Left",   [81] = "Down", [82] = "Up",  [88] = "CR"};
    if (!cap || !out || !e)
        return -EINVAL;
    *out = 0;
    if (e->action == N2T_KEY_ACTION_RELEASE)
        return 0;
    uint32_t k = e->hid_usage;
    if (k >> 16 == 7)
        k &= 65535;
    const char *key = k < sizeof keys / sizeof *keys ? keys[k] : NULL;
    char single[8], mods[9];
    if (k >= 58 && k <= 69) {
        snprintf(single, sizeof single, "F%u", k - 57);
        key = single;
    }
    if (!key && (e->modifiers & (N2T_MODIFIER_CTRL | N2T_MODIFIER_ALT | N2T_MODIFIER_SUPER))) {
        if (k == 44)
            key = "Space";
        else if ((k >= 4 && k <= 39) || (k >= 45 && k <= 56)) {
            single[0] =
                k <= 39 ? "abcdefghijklmnopqrstuvwxyz1234567890"[k - 4] : "-=[]\\#;'`,./"[k - 45];
            single[1] = 0;
            key = single;
        }
    }
    if (!key)
        return 0;
    modifiers(mods, e->modifiers);
    int n = snprintf(out, cap, "<%s%s>", mods, key);
    return n < 0 || (size_t)n >= cap ? -ENOSPC : n;
}

void n2t_nvim_text(mp_buf *b, n2t_text_input t)
{
    mp_buf escaped = {0};
    for (uint32_t i = 0; i < t.text.len; i++) {
        if (t.text.data[i] == '<')
            mp_append(&escaped, "<LT>", 4);
        else
            mp_append(&escaped, t.text.data + i, 1);
    }
    if (escaped.error)
        b->error = escaped.error;
    else {
        n2t_mp_pack_notify(b, "nvim_input", 1);
        mp_string(b, escaped.data, escaped.len);
    }
    mp_free(&escaped);
}

void n2t_nvim_attach(mp_buf *b, uint32_t w, uint32_t h)
{
    n2t_mp_pack_request(b, 1, "nvim_ui_attach", 3);
    mp_uint(b, w);
    mp_uint(b, h);
    mp_map(b, 1);
    mp_str(b, "ext_linegrid");
    mp_bool(b, true);
}

void n2t_nvim_resize(mp_buf *b, uint32_t w, uint32_t h)
{
    n2t_mp_pack_notify(b, "nvim_ui_try_resize", 2);
    mp_uint(b, w);
    mp_uint(b, h);
}

int n2t_nvim_chdir(mp_buf *b, n2t_bytes p)
{
    if (!p.len || !p.data || memchr(p.data, 0, p.len))
        return -EINVAL;
    n2t_mp_pack_notify(b, "nvim_call_function", 2);
    mp_str(b, "chdir");
    mp_array(b, 1);
    mp_string(b, p.data, p.len);
    return b->error;
}

void n2t_nvim_mouse(mp_buf *b, const char *button, const char *action, uint16_t mods, uint32_t row,
                    uint32_t col)
{
    char flags[9];
    modifiers(flags, mods);
    n2t_mp_pack_notify(b, "nvim_input_mouse", 6);
    mp_str(b, button);
    mp_str(b, action);
    mp_str(b, flags);
    mp_uint(b, 0);
    mp_uint(b, row);
    mp_uint(b, col);
}
