#include "n2t_ui.h"
#include "n2t_utf8.h"
#include "n2t_prompt.h"

#include <errno.h>
#include <limits.h>
#include <string.h>

typedef n2t_ui_rect rect;
typedef n2t_ui_layout layout;

static float clamp(float x, float max) { return x > 0 ? (x < max ? x : max) : 0; }

static float positive(float x) { return x > 0 ? x : 0; }

void n2t_ui_init(n2t_ui *u, const n2t_theme *theme, float cw, float ch)
{
    if (!(cw > 0 && ch > 0)) {
        n2t_grid g = n2t_grid_env();
        cw = g.cw;
        ch = g.ch;
    }
    *u = (n2t_ui){.theme = theme ? *theme : n2t_theme_env(), .cw = cw, .ch = ch};
}

void n2t_ui_feed_pointer(n2t_ui *u, const n2t_pointer_event *e)
{
    u->x = e->x;
    u->y = e->y;
    u->inside = e->action != N2T_POINTER_ACTION_LEAVE;
    if (!u->inside) {
        u->pressed = false;
        u->active = 0;
    } else if (e->button == 1 && e->action == N2T_POINTER_ACTION_PRESS) {
        u->pressed = true;
        u->released = false;
        u->press_x = e->x;
        u->press_y = e->y;
        u->focus = u->active = 0;
    } else if (e->button == 1 && e->action == N2T_POINTER_ACTION_RELEASE) {
        u->released = true;
        u->release_x = e->x;
        u->release_y = e->y;
    }
}

void n2t_ui_feed_scroll(n2t_ui *u, const n2t_scroll_event *e) { u->wheel += e->dy; }

/* Reserve ASCII controls in the input stream for HID editing actions. */
enum { UP = 1, DOWN, CLEAR, SPACE, BACK, ENTER };

static void enqueue(n2t_ui *u, const void *data, size_t len)
{
    if (len > sizeof u->input - u->used)
        u->full = true;
    if (u->full)
        return;
    memcpy(u->input + u->used, data, len);
    u->used += len;
}

void n2t_ui_feed_key(n2t_ui *u, const n2t_key_event *e)
{
    if (e->action == N2T_KEY_ACTION_RELEASE)
        return;
    unsigned char k;
    switch (e->hid_usage) {
    case 0x52:
        k = UP;
        break;
    case 0x51:
        k = DOWN;
        break;
    case 0x2a:
        k = BACK;
        break;
    case 0x18:
        if (!(e->modifiers & N2T_MODIFIER_CTRL))
            return;
        k = CLEAR;
        break;
    case 0x2c:
        k = SPACE;
        break;
    case 0x58:
    case 0x28:
        k = ENTER;
        break;
    default:
        return;
    }
    if ((k == ENTER || k == SPACE) && e->action != N2T_KEY_ACTION_PRESS)
        return;
    enqueue(u, &k, 1);
}

void n2t_ui_feed_text(n2t_ui *u, const n2t_text_input *e)
{
    const char *s = e->text.data;
    size_t left = e->text.len;
    while (left && !u->full) {
        size_t n = n2t_utf8_next(s, left, NULL);
        if ((unsigned char)*s >= 32 && *s != 127 && n2t_utf8_valid(s, n))
            enqueue(u, s, n);
        s += n;
        left -= n;
    }
}

#define EMIT(u, op, ...)                                                                           \
    do {                                                                                           \
        if (!(u)->error)                                                                           \
            (u)->error = n2t_draw_builder_##op((u)->draw, &(n2t_draw_##op){__VA_ARGS__});          \
    } while (0)

#define BOX(r)                                                                                     \
    n2t_grid_pixel((r).x), n2t_grid_pixel((r).y),                                                  \
        (uint32_t)n2t_grid_pixel(positive((r).w)), (uint32_t)n2t_grid_pixel(positive((r).h))

static void fill(n2t_ui *u, rect r, uint32_t color)
{
    if (!u->error)
        u->error = n2t_grid_fill(u->draw, r.x, r.y, r.w, r.h, color);
}

static void card(n2t_ui *u, rect r, float radius, uint32_t color)
{
    EMIT(u, rounded_rect, BOX(r), radius, color);
}

static float measure(n2t_ui *u, const char *s)
{
    return n2t_utf8_width(s, strlen(s)) * u->cw;
}

static void text(n2t_ui *u, rect r, const char *s, uint32_t color)
{
    if (!s || !*s || r.w <= 0 || r.h <= 0)
        return;
    bool clip = measure(u, s) > r.w || r.h < u->ch;
    if (clip)
        EMIT(u, clip_push, BOX(r));
    if (!u->error)
        u->error = n2t_grid_text(u->draw, r.x, r.y + (r.h - u->ch) / 2, s, color);
    if (clip)
        EMIT(u, clip_pop, 0);
}

static layout *top(n2t_ui *u) { return &u->stack[u->depth - 1]; }

void n2t_ui_begin(n2t_ui *u, n2t_draw_builder *b, uint32_t width, uint32_t height)
{
    n2t_draw_builder_reset(b);
    u->draw = b;
    u->depth = 1;
    u->overflow = 0;
    u->error = 0;
    u->blocked = u->modal;
    u->modal = u->in_modal = false;
    rect root = {0, 0, (float)width, (float)height};
    u->stack[0] = (layout){.space = root, .bounds = root};
    EMIT(u, clear, u->theme.bg);
}

int n2t_ui_end(n2t_ui *u)
{
    if (u->depth != 1 && !u->error)
        u->error = -EINVAL;
    if (u->released || (u->blocked && !u->modal))
        u->active = 0;
    if (u->blocked && !u->modal)
        u->focus = 0;
    u->pressed = u->released = u->full = false;
    u->wheel = 0;
    u->used = 0;
    return u->error;
}

static rect take(n2t_ui *u, float w, float h)
{
    layout *l = top(u);
    rect r = l->space;
    if (w > 0)
        r.w = clamp(w, r.w);
    if (h > 0)
        r.h = clamp(h, r.h);
    if (l->row) {
        l->space.x += r.w + l->gap;
        l->space.w = positive(l->space.w - r.w - l->gap);
    } else {
        l->space.y += r.h + l->gap;
        l->space.h = positive(l->space.h - r.h - l->gap);
    }
    return r;
}

static rect widget(n2t_ui *u, float w, float h) { return take(u, top(u)->row ? w : 0, h); }

static rect inset(rect r, float p)
{
    return (rect){r.x + p, r.y + p, positive(r.w - 2 * p), positive(r.h - 2 * p)};
}

static void push(n2t_ui *u, rect r, float pad, float gap, bool row, bool clip)
{
    if (u->depth == sizeof u->stack / sizeof *u->stack) {
        u->overflow++;
        u->error = -EOVERFLOW;
        return;
    }
    u->stack[u->depth++] = (layout){inset(r, pad), r, gap, row, clip};
    if (clip)
        EMIT(u, clip_push, BOX(r));
}

static void pop(n2t_ui *u)
{
    if (u->overflow) {
        --u->overflow;
        return;
    }
    if (u->depth <= 1) {
        u->error = -EINVAL;
        return;
    }
    if (top(u)->clipped)
        EMIT(u, clip_pop, 0);
    --u->depth;
}

void n2t_ui_begin_row(n2t_ui *u, float h, float pad, float gap)
{
    push(u, take(u, 0, h), pad, gap, true, false);
}
void n2t_ui_end_row(n2t_ui *u) { pop(u); }
void n2t_ui_begin_column(n2t_ui *u, float w, float pad, float gap)
{
    push(u, take(u, w, 0), pad, gap, false, false);
}
void n2t_ui_end_column(n2t_ui *u) { pop(u); }

void n2t_ui_begin_panel(n2t_ui *u, const char *title, float x, float y, float w, float h)
{
    rect r = {x, y, w, h};
    card(u, r, 8, u->theme.status_bg);
    push(u, r, 8, 4, false, true);
    if (title && *title)
        n2t_ui_label(u, title, u->theme.accent);
}
void n2t_ui_end_panel(n2t_ui *u) { pop(u); }

void n2t_ui_begin_modal(n2t_ui *u, const char *title, float w, float h)
{
    rect root = u->stack[0].bounds;
    if (!u->blocked)
        u->focus = u->active = 0;
    u->modal = u->in_modal = true;
    fill(u, root, (u->theme.bg & 0xffffff00u) | 0x99u);
    n2t_ui_begin_panel(u, title, (root.w - w) / 2, (root.h - h) / 2, w, h);
}
void n2t_ui_end_modal(n2t_ui *u)
{
    pop(u);
    u->in_modal = false;
}

n2t_confirm_result n2t_ui_confirm_key(uint32_t hid_usage, uint32_t modifiers, bool *yes)
{
    if (hid_usage == 41) return N2T_CONFIRM_NO;
    if (modifiers & ~N2T_MODIFIER_SHIFT) return N2T_CONFIRM_NONE;
    switch (hid_usage) {
    case 28: return N2T_CONFIRM_YES;
    case 17: return N2T_CONFIRM_NO;
    case 40:
    case 88: return *yes ? N2T_CONFIRM_YES : N2T_CONFIRM_NO;
    case 80: *yes = false; break;
    case 79: *yes = true; break;
    case 43: *yes = !*yes; break;
    default: return N2T_CONFIRM_NONE;
    }
    return N2T_CONFIRM_CHANGED;
}

n2t_confirm_result n2t_ui_confirm_modal(n2t_ui *u, const char *title, const char *question,
                                        bool yes)
{
    const char *help = "Enter: confirm  y: Yes  n/Esc: No";
    rect root = u->stack[0].bounds;
    float w = measure(u, help), h = u->ch;
    if (measure(u, title) > w) w = measure(u, title);
    for (const char *s = question;;) {
        size_t len = strcspn(s, "\n");
        float width = n2t_utf8_width(s, len) * u->cw;
        if (width > w) w = width;
        if (!s[len]) break;
        h += u->ch;
        s += len + 1;
    }
    // Keep both margins equal after rounding to pixels.
    w += n2t_grid_pixel(w) & 1;
    n2t_ui_begin_modal(u, title, clamp(w + 16, root.w), clamp(h + 3 * u->ch + 36, root.h));
    rect r = take(u, 0, h);
    for (const char *s = question;;) {
        size_t len = strcspn(s, "\n");
        if (len && !u->error)
            u->error = n2t_grid_span(u->draw, r.x, r.y, s, len, u->theme.status_fg);
        if (!s[len]) break;
        r.y += u->ch;
        s += len + 1;
    }
    n2t_ui_label(u, help, u->theme.status_fg);
    n2t_ui_begin_row(u, u->ch + 8, 0, u->cw);
    bool no = n2t_ui_button(u, N2T_CONFIRM_NO, yes ? "No" : "[No]");
    bool accept = n2t_ui_button(u, N2T_CONFIRM_YES, yes ? "[Yes]" : "Yes");
    n2t_ui_end_row(u);
    n2t_ui_end_modal(u);
    return no ? N2T_CONFIRM_NO : accept ? N2T_CONFIRM_YES : N2T_CONFIRM_NONE;
}

static bool contains(rect r, float x, float y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static bool hit(n2t_ui *u, rect r, float x, float y)
{
    if ((u->blocked || u->modal) && !u->in_modal)
        return false;
    if (!contains(r, x, y))
        return false;
    for (size_t i = 0; i < u->depth; ++i)
        if (!contains(u->stack[i].bounds, x, y))
            return false;
    return true;
}

static bool interact(n2t_ui *u, rect r, uint32_t id)
{
    if (u->pressed && hit(u, r, u->press_x, u->press_y)) {
        u->active = u->focus = id;
        u->pressed = false;
    }
    return u->released && u->active == id && hit(u, r, u->release_x, u->release_y);
}

static bool focused(n2t_ui *u, uint32_t id)
{
    return u->focus == id && (u->in_modal || (!u->blocked && !u->modal));
}

static bool hover(n2t_ui *u, rect r) { return u->inside && hit(u, r, u->x, u->y); }

static bool activate(n2t_ui *u, rect r, uint32_t id)
{
    if (interact(u, r, id))
        return true;
    return focused(u, id) && (memchr(u->input, ENTER, u->used) || memchr(u->input, SPACE, u->used));
}

void n2t_ui_label(n2t_ui *u, const char *s, uint32_t color)
{
    text(u, widget(u, measure(u, s), u->ch), s, color);
}

bool n2t_ui_button(n2t_ui *u, uint32_t id, const char *s)
{
    float w = measure(u, s);
    rect r = widget(u, w + 16, u->ch + 8);
    bool click = activate(u, r, id);
    bool hot = hover(u, r);
    bool held = u->active == id && !u->released;
    card(u, r, 5, held ? u->theme.cursor : hot ? u->theme.accent : u->theme.selection);
    if (focused(u, id))
        fill(u, (rect){r.x, r.y + r.h - 1, r.w, 1}, u->theme.accent);
    r.x += positive(r.w - w) / 2;
    text(u, r, s, hot || held ? u->theme.bg : u->theme.fg);
    return click;
}

bool n2t_ui_checkbox(n2t_ui *u, uint32_t id, const char *s, bool *checked)
{
    rect r = widget(u, measure(u, s) + u->ch + 8, u->ch + 8);
    bool change = activate(u, r, id);
    if (change)
        *checked = !*checked;
    float side = clamp(u->ch, clamp(r.w, r.h));
    rect box = {r.x, r.y + (r.h - side) / 2, side, side};
    card(u, box, 3, hover(u, r) || focused(u, id) ? u->theme.accent : u->theme.border);
    card(u, inset(box, 2), 2, u->theme.bg);
    if (*checked)
        fill(u, inset(box, 4), u->theme.accent);
    r.x += side + 8;
    r.w -= side + 8;
    // Only panels push clipped layouts. Rows and columns inherit their background.
    size_t i = u->depth - 1;
    while (i && !u->stack[i].clipped)
        --i;
    text(u, r, s, i ? u->theme.status_fg : u->theme.fg);
    return change;
}

static int edit(n2t_ui *u, char *buf, size_t cap)
{
    size_t len = strlen(buf);
    bool changed = false;
    for (size_t i = 0; i < u->used;) {
        unsigned char c = u->input[i++];
        if (c == ENTER)
            return 2;
        if (c == BACK && len) {
            len = n2t_utf8_prev(buf, len);
        } else if (c == CLEAR && len) {
            len = 0;
        } else if (c >= 32) {
            size_t start = i - 1;
            size_t n = n2t_utf8_next((const char *)u->input + start, u->used - start, NULL);
            i = start + n;
            if (n >= cap - len)
                continue;
            memcpy(buf + len, u->input + start, n);
            len += n;
        } else
            continue;
        changed = true;
        buf[len] = 0;
    }
    return changed;
}

int n2t_ui_text_input(n2t_ui *u, uint32_t id, char *buf, size_t cap, const char *placeholder)
{
    rect r = widget(u, 0, u->ch + 8);
    interact(u, r, id);
    bool focus = focused(u, id);
    if (!cap || !memchr(buf, 0, cap)) {
        u->error = -EINVAL;
        return 0;
    }
    int result = focus ? edit(u, buf, cap) : 0;
    card(u, r, 4, focus ? u->theme.accent : u->theme.border);
    card(u, inset(r, 1), 3, u->theme.bg);
    r = inset(r, 4);
    if (r.w < 1 || r.h < 1)
        return result;
    const char *s = buf;
    const char *end = s + strlen(s);
    float width = measure(u, s);
    while (s < end && width + 1 > r.w) {
        int cells;
        s += n2t_utf8_next(s, end - s, &cells);
        width -= cells * u->cw;
    }
    text(u, r, *buf ? s : placeholder, *buf ? u->theme.fg : u->theme.border);
    if (focus)
        fill(u, (rect){r.x + width, r.y, 1, r.h}, u->theme.cursor);
    return result;
}

bool n2t_ui_scroll_list(n2t_ui *u, uint32_t id, const char *const *items, size_t count,
                        int *selected, float *scroll_y, float height)
{
    rect r = widget(u, 0, height);
    float step = u->ch + 4;
    int n = count > INT_MAX ? INT_MAX : (int)count;
    int old = *selected;
    int sel = old < -1 ? -1 : old >= n ? n - 1 : old;
    float limit = positive((float)n * step - r.h);
    float offset = clamp(*scroll_y, limit);
    if (hover(u, r))
        offset = clamp(offset - u->wheel * step, limit);
    if (interact(u, r, id)) {
        float index = (u->release_y - r.y + offset) / step;
        if (index >= 0 && index < (float)n)
            sel = (int)index;
    }
    if (focused(u, id) && n) {
        for (size_t i = 0; i < u->used; ++i) {
            if (u->input[i] == DOWN)
                sel += sel < n - 1;
            else if (u->input[i] == UP)
                sel = sel > 0 ? sel - 1 : 0;
            else
                continue;
            float y = (float)sel * step;
            if (y + step > offset + r.h)
                offset = y + step - r.h;
            if (y < offset)
                offset = y;
        }
    }
    *selected = sel;
    *scroll_y = offset = clamp(offset, limit);
    EMIT(u, clip_push, BOX(r));
    fill(u, r, u->theme.bg);
    int first = offset / step < (float)n ? (int)(offset / step) : n;
    for (int i = first; i < n; ++i) {
        rect row = {r.x, r.y + ((float)i * step - offset), r.w, step};
        if (row.y >= r.y + r.h)
            break;
        if (i == sel)
            fill(u, row, u->theme.accent);
        else if (hover(u, r) && hover(u, row))
            fill(u, row, u->theme.selection);
        row.x += 4;
        row.w -= 8;
        text(u, row, items[i], i == sel ? u->theme.bg : u->theme.fg);
    }
    EMIT(u, clip_pop, 0);
    return sel != old;
}

void n2t_ui_sparkline(n2t_ui *u, const float *v, size_t count, float low, float high, float height,
                      uint32_t color)
{
    rect r = widget(u, 0, height);
    if (count < 2 || !(high > low) || r.w < 1 || r.h < 1)
        return;
    float x = 0, y = 0;
    for (size_t i = 0; i < count; ++i) {
        float f = clamp((v[i] - low) / (high - low), 1);
        float nx = r.x + 0.5f + (r.w - 1) * ((float)i / (float)(count - 1));
        float ny = r.y + 0.5f + (r.h - 1) * (1 - f);
        if (i)
            EMIT(u, line, x, y, nx, ny, 1, color);
        x = nx;
        y = ny;
    }
}

void n2t_ui_progress_bar(n2t_ui *u, float fraction, const char *label, uint32_t color)
{
    rect r = widget(u, 0, u->ch + 8);
    card(u, r, 4, u->theme.selection);
    rect bar = r;
    bar.w *= clamp(fraction, 1);
    if (bar.w > 0)
        card(u, bar, 4, color);
    if (label && *label) {
        r.x += positive(r.w - measure(u, label)) / 2;
        text(u, r, label, u->theme.fg);
    }
}

int n2t_prompt_event(n2t_prompt *p, n2t_header h, const uint8_t *data, size_t len)
{
    n2t_ui ui = {0};
    if (h.opcode == N2T_OP_TEXT_INPUT) {
        n2t_text_input text;
        if (n2t_decode_text_input(&text, data, len) != (int)len)
            return -EPROTO;
        if (text.text.len >= sizeof p->value - strlen(p->value))
            return 0;
        n2t_ui_feed_text(&ui, &text);
        if (ui.used != text.text.len)
            return 0;
    } else if (h.opcode == N2T_OP_KEY_EVENT) {
        n2t_key_event key;
        if (n2t_decode_key_event(&key, data, len) != (int)len)
            return -EPROTO;
        if (key.hid_usage >> 16 == 7)
            key.hid_usage &= 0xffff;
        if (key.hid_usage == 41 && key.action == N2T_KEY_ACTION_PRESS)
            return N2T_PROMPT_CANCEL;
        n2t_ui_feed_key(&ui, &key);
    } else
        return 0;
    int action = edit(&ui, p->value, sizeof p->value);
    return action == N2T_PROMPT_SUBMIT && !*p->value ? 0 : action;
}

int n2t_prompt_draw(const n2t_prompt *p, n2t_draw_builder *draw, uint32_t width,
                    uint32_t height, const char *label, const char *error)
{
    n2t_ui ui;
    n2t_ui_init(&ui, NULL, 0, 0);
    n2t_ui_begin(&ui, draw, width, height);
    float w = clamp(ui.cw * 64, width), h = clamp(ui.ch * 3 + 32, height);
    n2t_ui_begin_panel(&ui, label, (width - w) / 2, (height - h) / 2, w, h);
    ui.focus = 1;
    n2t_prompt field = *p;
    n2t_ui_text_input(&ui, 1, field.value, sizeof field.value, "");
    n2t_ui_label(&ui, error && *error ? error : "Enter to open    Ctrl+U to clear    Esc to cancel",
                 error && *error ? ui.theme.base[8] : ui.theme.status_fg);
    n2t_ui_end_panel(&ui);
    return n2t_ui_end(&ui);
}
