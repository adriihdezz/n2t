#include "tabs_core.h"
#include "n2t_badge.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

uint32_t tabs_strip_height(void)
{
    int height = n2t_grid_dimension(getenv("N2T_TABS_HEIGHT"));
    if (height)
        return height < 12 ? 12 : height;
    int ch = n2t_grid_env().ch;
    return ch > TABS_HEIGHT ? ch : TABS_HEIGHT;
}

static n2t_grid strip_grid(int height)
{
    n2t_grid g = n2t_grid_env();
    if (height < g.ch) {
        /* Leave the two-pixel accent clear on either edge. */
        int ch = height - 4;
        int cw = ((uint32_t)g.cw * ch + g.ch / 2) / g.ch;
        g = n2t_grid_make(cw ? cw : 1, ch);
    }
    return g;
}

bool tabs_same(tabs_id a, tabs_id b)
{
    return a.session && a.session == b.session && !memcmp(a.launch, b.launch, 16);
}

size_t tabs_find(const tabs_state *s, tabs_id id)
{
    for (size_t i = 0; i < s->count; i++)
        if (tabs_same(s->rows[i].member.id, id))
            return i;
    return s->count;
}

size_t tabs_window(const tabs_state *s)
{
    size_t n = 0;
    while (n < s->count && !s->rows[n].member.group)
        n++;
    return n;
}

bool tabs_update(tabs_row *row, n2t_managed_info info)
{
    if (!info.session_id || info.launch_id.len != 16 || info.name.len >= sizeof row->name)
        return false;
    tabs_id id = {.session = info.session_id};
    memcpy(id.launch, info.launch_id.data, 16);
    if (row->member.id.session && !tabs_same(row->member.id, id))
        return false;
    row->member.id = id;
    memcpy(row->name, info.name.data, info.name.len);
    row->name[info.name.len] = 0;
    row->managed = info.managed;
    row->pinned = info.persistent;
    return true;
}

void tabs_cancel(tabs_state *s)
{
    s->prompt = (tabs_id){0};
    s->prompt_frame = 0;
    s->presented = s->confirm = s->renaming = false;
}

static void reconcile(tabs_state *s, size_t previous)
{
    size_t n = tabs_window(s);
    if (tabs_find(s, s->active) >= n)
        s->active = n ? s->rows[previous < n ? previous : n - 1].member.id : (tabs_id){0};
    if (tabs_find(s, s->selected) == s->count)
        s->selected = s->active;
    if ((s->renaming && !tabs_same(s->active, s->prompt)) ||
        !tabs_writable(s, tabs_find(s, s->prompt)))
        tabs_cancel(s);
}

bool tabs_snapshot(tabs_state *s, n2t_bytes rows)
{
    size_t previous = tabs_find(s, s->active);
    /* Match first, then append new launches so a full window can replace stale IDs. */
    n2t_managed_info live[TABS_MAX];
    size_t count = 0;
    while (rows.len) {
        if (count == TABS_MAX)
            return false;
        n2t_managed_info *info = &live[count++];
        int n = n2t_decode_managed_info(info, rows.data, rows.len);
        if (n <= 0 || !info->session_id || info->launch_id.len != 16 ||
            info->name.len >= sizeof s->rows[0].name)
            return false;
        for (size_t j = 0; j + 1 < count; j++)
            if (live[j].session_id == info->session_id)
                return false;
        rows.data += n;
        rows.len -= n;
    }
    size_t kept = 0;
    for (size_t i = 0; i < s->count; i++) {
        tabs_row *old = &s->rows[i];
        for (size_t j = 0; j < count; j++) {
            if (old->member.id.session != live[j].session_id ||
                memcmp(old->member.id.launch, live[j].launch_id.data, 16))
                continue;
            if (tabs_same(old->member.id, s->prompt) &&
                (strlen(old->name) != live[j].name.len ||
                 memcmp(old->name, live[j].name.data, live[j].name.len)))
                tabs_cancel(s);
            tabs_update(old, live[j]);
            s->rows[kept++] = *old;
            live[j].session_id = 0;
            break;
        }
    }
    s->count = kept;
    for (size_t j = 0; j < count; j++) {
        if (!live[j].session_id)
            continue;
        tabs_row *fresh = &s->rows[s->count++];
        *fresh = (tabs_row){.member.group = TABS_LOOSE};
        tabs_update(fresh, live[j]);
    }
    for (size_t i = kept; i-- > 0;)
        if (s->rows[i].member.group && s->rows[i].member.group != TABS_LOOSE && !s->rows[i].pinned)
            tabs_transfer(s, i, TABS_LOOSE, 0);
    reconcile(s, previous);
    return true;
}

bool tabs_writable(const tabs_state *s, size_t i)
{
    size_t active = tabs_find(s, s->active);
    return !s->readonly && i < s->count && s->rows[i].managed &&
           s->rows[i].member.mode != N2T_VIEW_MODE_SPECTATOR &&
           (active == s->count || s->rows[active].member.mode == N2T_VIEW_MODE_WRITER);
}

bool tabs_switch(tabs_state *s, const char *cmd)
{
    size_t n = tabs_window(s), i = tabs_find(s, s->active);
    if (!n || s->prompt.session)
        return false;
    if (!strcmp(cmd, "next"))
        i = (i + 1) % n;
    else if (!strcmp(cmd, "prev"))
        i = (i + n - 1) % n;
    else if (*cmd >= '1' && *cmd <= '9' && !cmd[1] && (size_t)(*cmd - '1') < n)
        i = *cmd - '1';
    else
        return false;
    s->active = s->selected = s->rows[i].member.id;
    return true;
}

uint16_t tabs_free_group(const tabs_state *s)
{
    uint16_t group = 1;
    for (size_t i = 0; i < s->count; i++)
        if (s->rows[i].member.group == group)
            group++;
    return group;
}

bool tabs_direction(const tabs_state *s, size_t i, const char *dir, bool moving, uint16_t *group,
                    size_t *column)
{
    if (i >= s->count || (moving && !tabs_writable(s, i)))
        return false;
    *group = s->rows[i].member.group;
    size_t first = i, end = i + 1;
    while (first && s->rows[first - 1].member.group == *group)
        first--;
    while (end < s->count && s->rows[end].member.group == *group)
        end++;
    *column = i - first;
    if (!strcmp(dir, "left") && i > first)
        --*column;
    else if (!strcmp(dir, "right") && i + 1 < end)
        ++*column;
    else if (!moving && !strcmp(dir, "first"))
        *column = 0;
    else if (!moving && !strcmp(dir, "last"))
        *column = end - first - 1;
    else if (!strcmp(dir, "up") && (first || (moving && *group)))
        *group = first ? s->rows[first - 1].member.group : 0;
    else if (!strcmp(dir, "down")) {
        if (moving && *group != TABS_LOOSE && end - first > 1 &&
            (end == s->count || s->rows[end].member.group == TABS_LOOSE)) {
            if (*group == TABS_LOOSE - 1)
                return false;
            ++*group;
        } else if (end < s->count)
            *group = s->rows[end].member.group;
        else
            return false;
    } else
        return false;
    size_t start = 0;
    while (start < s->count && s->rows[start].member.group < *group)
        start++;
    size_t len = 0;
    while (start + len < s->count && s->rows[start + len].member.group == *group)
        len++;
    if (!moving) {
        *column = start + (*column < len ? *column : len - 1);
    } else if (*group == s->rows[i].member.group && !tabs_writable(s, start + *column))
        return false;
    return true;
}

void tabs_transfer(tabs_state *s, size_t i, uint16_t group, size_t column)
{
    size_t previous = tabs_find(s, s->active);
    tabs_row row = s->rows[i];
    row.member.group = group;
    if (group) {
        row.member.mode = 0;
        memset(row.member.lease, 0, sizeof row.member.lease);
        row.timed = false;
    }
    memmove(s->rows + i, s->rows + i + 1, (s->count - i - 1) * sizeof row);
    size_t pos = 0;
    while (pos + 1 < s->count && s->rows[pos].member.group < group)
        pos++;
    while (pos + 1 < s->count && s->rows[pos].member.group == group && column) {
        pos++;
        column--;
    }
    memmove(s->rows + pos + 1, s->rows + pos, (s->count - pos - 1) * sizeof row);
    s->rows[pos] = row;
    reconcile(s, previous);
}

bool tabs_begin_popout(tabs_state *s)
{
    size_t i = tabs_find(s, s->active);
    if (s->prompt.session || s->popout.id.session || i >= tabs_window(s))
        return false;
    s->popout = s->rows[i].member;
    return true;
}

bool tabs_finish_popout(tabs_state *s, bool launched, bool (*layout)(void),
                        bool (*release)(tabs_row *, uint16_t, tabs_id))
{
    /* Focus can change while the new viewer starts. Only release the original lease. */
    tabs_member pending = s->popout;
    s->popout = (tabs_member){0};
    size_t i = tabs_find(s, pending.id);
    size_t n = tabs_window(s);
    if (i >= n || memcmp(s->rows[i].member.lease, pending.lease, sizeof pending.lease))
        return false;
    if (!launched)
        return true;
    tabs_id active = s->active;
    if (tabs_same(active, pending.id))
        s->active = n == 1 ? (tabs_id){0} : s->rows[i + 1 < n ? i + 1 : i - 1].member.id;
    /* Retire the visible stream before dropping its lease, even with queued frames. */
    if (!layout() || !release(&s->rows[i], N2T_RELEASE_REASON_LOST, s->active)) {
        s->active = active;
        return false;
    }
    tabs_transfer(s, i, TABS_LOOSE, 0);
    if (tabs_same(s->selected, pending.id))
        s->selected = s->active;
    return true;
}

/* Only a consumed confirmation authorizes a session change. */
bool tabs_modal(tabs_state *s, size_t i, const char *cmd)
{
    if (!tabs_writable(s, i)) {
        tabs_cancel(s);
        return false;
    }
    if (!s->prompt.session) {
        if (!strcmp(cmd, "stop") || !strcmp(cmd, "rename")) {
            s->renaming = !strcmp(cmd, "rename");
            if (s->renaming)
                strcpy(s->draft, s->rows[i].name);
            s->prompt = s->rows[i].member.id;
            n2t_grid g = n2t_grid_env();
            n2t_ui_init(&s->popup, NULL, g.cw, g.ch);
        }
        return false;
    }
    if (!tabs_same(s->prompt, s->rows[i].member.id) || !strcmp(cmd, "cancel"))
        tabs_cancel(s);
    else if (!strcmp(cmd, "presented"))
        s->presented = true;
    else if (s->presented) {
        if (!strcmp(cmd, "right") || !strcmp(cmd, "left"))
            s->confirm = !strcmp(cmd, "right");
        else if (!strcmp(cmd, "toggle"))
            s->confirm = !s->confirm;
        else if (!strcmp(cmd, "accept") || !strcmp(cmd, "yes")) {
            bool yes = s->renaming || s->confirm || !strcmp(cmd, "yes");
            tabs_cancel(s);
            return yes;
        }
    }
    return false;
}

static int draw_prompt(tabs_state *s, uint32_t width, uint32_t height, n2t_draw_builder *d)
{
    size_t i = tabs_find(s, s->prompt);
    if (i == s->count)
        return -EINVAL;
    n2t_ui *ui = &s->popup;
    /* Clear transparently but keep the theme background for hovered button text. */
    uint32_t bg = ui->theme.bg;
    ui->theme.bg = 0;
    n2t_ui_begin(ui, d, width, height);
    ui->theme.bg = bg;
    int action;
    if (s->renaming) {
        float w = 40 * ui->cw + 16, h = 4 * ui->ch + 44;
        n2t_ui_begin_modal(ui, "Rename session", w > width ? width : w, h > height ? height : h);
        ui->focus = TABS_NAME;
        bool submit = n2t_ui_text_input(ui, TABS_NAME, s->draft, sizeof s->draft, "") == 2;
        n2t_ui_label(ui, "Enter: Rename  Esc: Cancel", ui->theme.status_fg);
        n2t_ui_begin_row(ui, ui->ch + 8, 0, ui->cw);
        bool cancel = n2t_ui_button(ui, TABS_CANCEL, "[Cancel]");
        bool confirm = n2t_ui_button(ui, TABS_CONFIRM, "Rename");
        n2t_ui_end_row(ui);
        n2t_ui_end_modal(ui);
        action = cancel ? TABS_CANCEL : (submit || confirm) ? TABS_CONFIRM : 0;
    } else {
        const char *name = s->rows[i].name;
        char suffix[48], question[sizeof s->rows[i].name + 64];
        snprintf(suffix, sizeof suffix, " (#%u) for all viewers?", s->prompt.session);
        int cols = (width - 16.f) / ui->cw - 5 - (int)strlen(suffix);
        bool shorten = n2t_utf8_width(name, strlen(name)) > cols;
        size_t len = n2t_utf8_fit(name, strlen(name), cols - shorten);
        snprintf(question, sizeof question, "Stop %.*s%s%s", (int)len, name, shorten ? "…" : "", suffix);
        action = n2t_ui_confirm_modal(ui, "Stop session", question, s->confirm);
    }
    int rc = n2t_ui_end(ui);
    return rc ? rc : action;
}

enum { TAB_PAD = 10, MARK_GAP = 6 };

typedef struct {
    uint32_t edge[TABS_MAX + 1], badge_pad;
    size_t first, end, n, badge_len;
} strip_layout;

static bool tab_read_only(const tabs_state *s, const tabs_row *row)
{
    return s->origin.read_only || row->member.mode == N2T_VIEW_MODE_SPECTATOR;
}

static strip_layout strip_slots(const tabs_state *s, uint32_t width, n2t_grid g)
{
    strip_layout l = {.n = tabs_window(s), .badge_pad = TAB_PAD};
    const char *badge = s->origin.label;
    if (s->origin.kind != N2T_ORIGIN_LOCAL || s->origin.read_only)
        l.badge_len = strlen(badge);
    uint32_t badge_w = n2t_utf8_width(badge, l.badge_len) * g.cw;
    /* Collapse to the transport, keeping room for [RO] and a pin. */
    if (l.n && l.badge_len && badge_w + 2 * TAB_PAD > width / 3) {
        l.badge_len = strcspn(badge, " ");
        badge_w = n2t_utf8_width(badge, l.badge_len) * g.cw;
    }
    uint32_t reserve = l.n ? 5 * g.cw : 0;
    uint32_t limit = width > reserve ? width - reserve : 0;
    if (badge_w + 2 * TAB_PAD > limit) {
        l.badge_pad = TAB_PAD / 2;
        int cols = limit > TAB_PAD ? (limit - TAB_PAD) / g.cw : 0;
        l.badge_len = n2t_utf8_fit(badge, l.badge_len, cols);
        badge_w = n2t_utf8_width(badge, l.badge_len) * g.cw;
    }
    uint32_t offset = l.badge_len ? badge_w + 2 * l.badge_pad : 0;
    uint32_t available = width - offset;
    l.edge[0] = offset;
    if (!l.n || !available)
        return l;

    uint32_t minimum = 5 * g.cw + 2 * TAB_PAD;
    if (minimum > available)
        minimum = available;
    size_t slots = available / minimum, active = tabs_find(s, s->active);
    l.first = active >= slots && active < l.n ? active - slots + 1 : 0;
    l.end = l.first + slots < l.n ? l.first + slots : l.n;
    l.edge[l.first] = offset;

    /* Shrink each tab's space above the minimum proportionally. */
    uint32_t extra = 0;
    for (size_t i = l.first; i < l.end; i++) {
        const tabs_row *row = &s->rows[i];
        bool ro = tab_read_only(s, row);
        int cols = snprintf(NULL, 0, "%zu ", i + 1) + n2t_utf8_width(row->name, strlen(row->name));
        cols += 4 * ro + row->pinned;
        uint32_t natural = 2 * TAB_PAD + (cols > 20 ? 20 : cols) * g.cw +
                           MARK_GAP * (ro + row->pinned);
        if (natural > minimum)
            extra += natural - minimum;
        l.edge[i + 1] = extra;
    }
    uint32_t room = available - minimum * (l.end - l.first);
    for (size_t i = l.first + 1; i <= l.end; i++) {
        if (extra > room)
            l.edge[i] = (uint64_t)l.edge[i] * room / extra;
        l.edge[i] += offset + (i - l.first) * minimum;
    }
    return l;
}

tabs_ptr_result tabs_pointer(tabs_state *s, uint32_t width, const n2t_pointer_event *ev)
{
    if (!s || !ev || s->prompt.session || s->readonly) {
        if (s) s->pressing = s->dragging = false;
        return TABS_PTR_NONE;
    }
    strip_layout l = strip_slots(s, width, strip_grid(tabs_strip_height()));
    if (l.first >= l.end || ev->action == N2T_POINTER_ACTION_LEAVE) {
        s->pressing = s->dragging = false;
        return TABS_PTR_NONE;
    }
    size_t target = l.first;
    while (target + 1 < l.end && ev->x >= l.edge[target + 1])
        target++;
    if (ev->action == N2T_POINTER_ACTION_PRESS && ev->button == 1) {
        s->pressing = ev->x >= l.edge[l.first] && ev->x < l.edge[l.end];
        s->dragging = false;
        if (s->pressing) {
            s->drag_id = s->rows[target].member.id;
            s->drag_start_x = ev->x;
        }
        return TABS_PTR_NONE;
    }
    if (!s->pressing)
        return TABS_PTR_NONE;
    size_t idx = tabs_find(s, s->drag_id);
    if (idx >= l.n) {
        s->pressing = s->dragging = false;
        return TABS_PTR_NONE;
    }
    if (ev->action == N2T_POINTER_ACTION_MOVE) {
        if (!s->dragging) {
            float dx = ev->x - s->drag_start_x;
            if (dx < 0.0f) dx = -dx;
            if (dx < 6.0f)
                return TABS_PTR_NONE;
            s->dragging = true;
        }
        float midpoint = l.edge[target] + (l.edge[target + 1] - l.edge[target]) / 2.0f;
        if (target > idx && ev->x < midpoint)
            target--;
        else if (target < idx && ev->x > midpoint)
            target++;
        if (target != idx) {
            tabs_transfer(s, idx, 0, target);
            return TABS_PTR_REDRAW;
        }
    }
    if (ev->action == N2T_POINTER_ACTION_RELEASE && ev->button == 1) {
        bool changed = s->dragging || !tabs_same(s->active, s->drag_id);
        s->pressing = s->dragging = false;
        s->active = s->selected = s->drag_id;
        return changed ? TABS_PTR_COMMIT : TABS_PTR_NONE;
    }
    return TABS_PTR_NONE;
}

static bool tabs_at_top(void)
{
    const char *position = getenv("N2T_TABS_POSITION");
    return position && !strcmp(position, "top");
}

/* The viewer can have wider cells than the destination that laid out the strip. */
int tabs_draw(tabs_state *s, uint32_t width, uint32_t height, n2t_draw_builder *d)
{
    if (s->prompt.session)
        return draw_prompt(s, width, height, d);
    n2t_draw_builder_reset(d);
    uint32_t sh = tabs_strip_height();
    n2t_grid g = strip_grid(sh);
    int ty = sh > (uint32_t)g.ch ? (int)(sh - (uint32_t)g.ch) / 2 : 0;
    strip_layout l = strip_slots(s, width, g);
    n2t_theme theme = n2t_theme_env();
    if (n2t_grid_fill(d, 0, 0, width, sh, theme.tab_bg) ||
        n2t_grid_fill(d, 0, 0, width, 1, theme.border))
        return -1;
    if (l.badge_len &&
        (n2t_grid_fill(d, 0, 1, l.edge[l.first], sh - 1, s->origin.color) ||
         n2t_label_draw(d, g, l.badge_pad, ty, (l.edge[l.first] - 2 * l.badge_pad) / g.cw,
                        s->origin.label, n2t_badge_fg(theme.tab_fg, s->origin.color), true)))
        return -1;
    size_t active = tabs_find(s, s->active);
    for (size_t i = l.first; i < l.end; i++) {
        const tabs_row *row = &s->rows[i];
        int x = l.edge[i], w = l.edge[i + 1] - l.edge[i];
        if (i == active) {
            int accent_y = tabs_at_top() && sh > 2 ? sh - 2 : 0;
            if (n2t_grid_fill(d, x, 0, w, sh, theme.tab_active) ||
                n2t_grid_fill(d, x, accent_y, w, 2, theme.accent))
                return -1;
        } else {
            if (theme.tab_inactive != theme.tab_bg &&
                n2t_grid_fill(d, x, 1, w, sh - 1, theme.tab_inactive))
                return -1;
            if (i > l.first && i - 1 != active &&
                n2t_grid_fill(d, x, sh / 4, 1, sh / 2, theme.border))
                return -1;
        }
        bool ro = tab_read_only(s, row) && w >= 4 * g.cw;
        bool pin = row->pinned && w >= (4 * ro + 1) * g.cw;
        int spare = w - (4 * ro + pin) * g.cw;
        int pad = spare < 2 * TAB_PAD ? spare / 2 : TAB_PAD;
        int gap = spare - 2 * pad >= (ro + pin) * MARK_GAP ? MARK_GAP : 0;
        int pin_x = x + w - pad - pin * g.cw;
        int ro_x = pin_x - ro * (4 * g.cw + pin * gap);
        int label_w = ro_x - (ro || pin ? gap : 0) - x - pad;
        char text[sizeof row->name + 24];
        int prefix = snprintf(text, sizeof text, "%zu ", i + 1);
        int cols = n2t_grid_cols(g, label_w);
        if (cols >= prefix) {
            strcpy(text + prefix, row->name);
            uint32_t fg = i == active ? theme.tab_fg : theme.base[3];
            if (n2t_label_draw(d, g, x + pad, ty, cols, text, fg, false))
                return -1;
        }
        if (ro && (n2t_grid_fill(d, ro_x, ty, 4 * g.cw, g.ch, N2T_ORIGIN_RO_COLOR) ||
                   n2t_label_draw(d, g, ro_x, ty, 4, "[RO]",
                                  n2t_badge_fg(theme.tab_fg, N2T_ORIGIN_RO_COLOR), true)))
            return -1;
        if (pin && n2t_label_draw(d, g, pin_x, ty, 1, "◆", theme.tab_pin, true))
            return -1;
    }
    return 0;
}

int tabs_layout(const tabs_state *s, const n2t_desktop_event *e, uint32_t strip, uint8_t stack[154],
                n2t_desktop_set_layout *out)
{
    n2t_desktop_source root[2] = {0};
    n2t_bytes b = e->sources;
    while (b.len) {
        n2t_desktop_source src;
        int n = n2t_decode_desktop_source(&src, b.data, b.len);
        if (n <= 0 || src.launch_id.len != 16)
            return -EINVAL;
        b.data += n;
        b.len -= n;
        if (src.parent_id)
            continue;
        if (src.surface_id == strip)
            root[1] = src;
        else if (src.session_id == s->active.session &&
                 !memcmp(src.launch_id.data, s->active.launch, 16) &&
                 (!root[0].surface_id || src.surface_id < root[0].surface_id))
            root[0] = src;
    }
    *out = (n2t_desktop_set_layout){.expected_revision = e->revision, .stack.data = stack};
    uint32_t sh = tabs_strip_height();
    uint32_t h = e->height < sh ? e->height : sh;
    bool top = tabs_at_top();
    size_t active = tabs_find(s, s->active);
    for (int i = 0; i < 2; i++) {
        n2t_desktop_source r = root[i];
        if (!r.surface_id || (!i && (active >= tabs_window(s) || e->height == h)))
            continue;
        bool modal = i && s->prompt.session;
        uint16_t mode = e->read_only ? N2T_VIEW_MODE_SPECTATOR
                        : i          ? N2T_VIEW_MODE_WRITER
                                     : s->rows[active].member.mode;
        uint32_t height = modal ? e->height : i ? h : e->height - h;
        int y = i ? (top || modal ? 0 : (int)(e->height - h)) : (top ? (int)h : 0);
        n2t_desktop_placement p = {i + 1,
                                   r.session_id,
                                   r.launch_id,
                                   r.surface_id,
                                   r.generation,
                                   0,
                                   y,
                                   e->width,
                                   height,
                                   0,
                                   y,
                                   e->width,
                                   height,
                                   mode,
                                   !i,
                                   i,
                                   modal};
        int n = n2t_encode_desktop_placement(stack + out->stack.len, 154 - out->stack.len, &p);
        if (n <= 0)
            return -EINVAL;
        out->stack.len += n;
        if ((!i || modal) && mode == N2T_VIEW_MODE_WRITER) {
            out->placement_id = p.id;
            out->surface_id = p.surface_id;
            out->generation = p.generation;
        }
    }
    return 0;
}
