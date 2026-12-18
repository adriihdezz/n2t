#include "layout_tree.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef n2t_layout_node Node;
typedef n2t_layout_placement Placement;

void n2t_layout_free(Node *n)
{
    if (!n)
        return;
    for (size_t i = 0; i < n->count; i++)
        n2t_layout_free(n->children[i]);
    free(n->children);
    free(n->label);
    free(n);
}

static bool valid_ratio(float r) { return r >= 0.1f && r <= 0.9f; }

typedef struct {
    const char *p;
    n2t_grid grid;
    size_t nodes, leaves;
    uint32_t ids[N2T_LAYOUT_LIMIT];
} Parser;

static char peek(Parser *s)
{
    while (isspace((unsigned char)*s->p))
        s->p++;
    return *s->p;
}

static bool delimiter(char c) { return !c || c == '(' || c == ')' || isspace((unsigned char)c); }

static bool word(Parser *s, const char *name)
{
    size_t len = strlen(name);
    if (strncmp(s->p, name, len) || !delimiter(s->p[len]))
        return false;
    s->p += len;
    return true;
}

static bool integer(Parser *s, uint32_t *val)
{
    if (!isdigit((unsigned char)peek(s)))
        return false;
    char *end;
    errno = 0;
    unsigned long v = strtoul(s->p, &end, 10);
    if (errno || v > UINT32_MAX || !delimiter(*end))
        return false;
    *val = (uint32_t)v;
    s->p = end;
    return true;
}

static bool fraction(Parser *s, float *val)
{
    char c = peek(s);
    if (c != '.' && !isdigit((unsigned char)c))
        return false;
    char *end;
    float v = strtof(s->p, &end);
    if (!(v > 0 && v <= 1) || !delimiter(*end))
        return false;
    *val = v;
    s->p = end;
    return true;
}

static int parse_leaf(Parser *s, Node *n)
{
    n->border = 1;
    if (!integer(s, &n->surface_id) || !n->surface_id)
        return -EINVAL;
    for (size_t i = 0; i < s->leaves; i++)
        if (s->ids[i] == n->surface_id)
            return -EINVAL;
    s->ids[s->leaves++] = n->surface_id;
    if (peek(s) == '"') {
        const char *start = ++s->p;
        while (*s->p && *s->p != '"')
            s->p++;
        size_t len = (size_t)(s->p - start);
        if (!*s->p || len > 1024 || !delimiter(s->p[1]))
            return -EINVAL;
        n->label = malloc(len + 1);
        if (!n->label)
            return -ENOMEM;
        memcpy(n->label, start, len);
        n->label[len] = 0;
        s->p++;
    }
    if (peek(s) != ')' && !integer(s, &n->border))
        return -EINVAL;
    return 0;
}

static int parse_node(Parser *s, Node **slot, unsigned depth)
{
    if (depth > N2T_LAYOUT_DEPTH || ++s->nodes > N2T_LAYOUT_LIMIT)
        return -E2BIG;
    if (peek(s) != '(')
        return -EINVAL;
    s->p++;
    peek(s);
    Node *n = *slot = calloc(1, sizeof *n);
    if (!n)
        return -ENOMEM;
    size_t min = 1, max = 2;
    if (word(s, "leaf")) {
        int rc = parse_leaf(s, n);
        if (rc)
            return rc;
        min = max = 0;
    } else if (word(s, "tabs")) {
        n->kind = N2T_NODE_TABS;
        n->grid = s->grid;
        n->bar_height = s->grid.ch;
        if (peek(s) != '(' && !integer(s, &n->bar_height))
            return -EINVAL;
        max = N2T_LAYOUT_LIMIT;
    } else if (word(s, "float")) {
        n->kind = N2T_NODE_FLOAT;
        const char *start = s->p;
        if (!fraction(s, &n->width_fraction) || !fraction(s, &n->height_fraction) ||
            peek(s) != '(') {
            s->p = start;
            n->width_fraction = n->height_fraction = 0;
            if (!integer(s, &n->x) || !integer(s, &n->y) || !integer(s, &n->w) ||
                !integer(s, &n->h) || !n->w || !n->h)
                return -EINVAL;
        }
    } else {
        if (word(s, "hsplit"))
            n->kind = N2T_NODE_HSPLIT;
        else if (word(s, "vsplit"))
            n->kind = N2T_NODE_VSPLIT;
        else
            return -EINVAL;
        if (!fraction(s, &n->ratio) || !valid_ratio(n->ratio))
            return -EINVAL;
        if (peek(s) != '(' && !integer(s, &n->gap))
            return -EINVAL;
        min = 2;
    }
    while (peek(s) == '(') {
        if (n->count == max)
            return -EINVAL;
        Node **kids = realloc(n->children, (n->count + 1) * sizeof *kids);
        if (!kids)
            return -ENOMEM;
        n->children = kids;
        kids[n->count] = NULL;
        int rc = parse_node(s, &kids[n->count++], depth + 1);
        if (rc)
            return rc;
    }
    if (n->count < min || peek(s) != ')')
        return -EINVAL;
    s->p++;
    return 0;
}

int n2t_layout_parse(const char *src, Node **out)
{
    if (!out)
        return -EINVAL;
    *out = NULL;
    if (!src)
        return -EINVAL;
    Parser s = {.p = src, .grid = n2t_grid_env()};
    int rc = parse_node(&s, out, 1);
    if (!rc && peek(&s))
        rc = -EINVAL;
    if (rc) {
        n2t_layout_free(*out);
        *out = NULL;
    }
    return rc;
}

typedef struct {
    Node *leaf, *tabs, *split;
    size_t depth, nodes;
    uint32_t extra;
    bool duplicate;
} Search;

static bool search(Node *n, uint32_t id, size_t depth, Search *result)
{
    if (!n)
        return false;
    result->nodes++;
    if (n->kind == N2T_NODE_LEAF) {
        if (n->surface_id == result->extra)
            result->duplicate = true;
        if (n->surface_id != id)
            return false;
        result->leaf = n;
        result->depth = depth;
        return true;
    }
    bool found = false;
    for (size_t i = 0; i < n->count; i++)
        if (search(n->children[i], id, depth + 1, result))
            found = true;
    if (found) {
        if (n->kind == N2T_NODE_TABS && !result->tabs)
            result->tabs = n;
        if ((n->kind == N2T_NODE_HSPLIT || n->kind == N2T_NODE_VSPLIT) && !result->split)
            result->split = n;
    }
    return found;
}

int n2t_layout_split(Node *root, uint32_t id, n2t_layout_kind kind, float ratio, uint32_t new_id)
{
    if (!new_id || !valid_ratio(ratio) || (kind != N2T_NODE_HSPLIT && kind != N2T_NODE_VSPLIT))
        return -EINVAL;
    Search s = {.extra = new_id};
    if (!search(root, id, 1, &s))
        return -ENOENT;
    if (s.duplicate)
        return -EEXIST;
    if (s.depth >= N2T_LAYOUT_DEPTH || s.nodes + 2 > N2T_LAYOUT_LIMIT)
        return -E2BIG;
    Node **kids = malloc(2 * sizeof *kids);
    if (!kids)
        return -ENOMEM;
    kids[0] = malloc(sizeof(Node));
    kids[1] = malloc(sizeof(Node));
    if (!kids[0] || !kids[1]) {
        free(kids[0]);
        free(kids[1]);
        free(kids);
        return -ENOMEM;
    }
    *kids[0] = *s.leaf;
    *kids[1] = (Node){.kind = N2T_NODE_LEAF, .surface_id = new_id, .border = s.leaf->border};
    *s.leaf = (Node){.kind = kind, .ratio = ratio, .children = kids, .count = 2};
    return 0;
}

int n2t_layout_set_ratio(Node *root, uint32_t id, float ratio)
{
    Search s = {0};
    if (!valid_ratio(ratio))
        return -EINVAL;
    search(root, id, 1, &s);
    if (!s.split)
        return -ENOENT;
    s.split->ratio = ratio;
    return 0;
}

int n2t_layout_select_tab(Node *root, uint32_t id, size_t index)
{
    Search s = {0};
    search(root, id, 1, &s);
    if (!s.tabs)
        return -ENOENT;
    if (index >= s.tabs->count)
        return -ERANGE;
    s.tabs->active_idx = index;
    return 0;
}

int n2t_layout_close_leaf(Node **slot, uint32_t id)
{
    if (!slot || !*slot)
        return -ENOENT;
    Node *n = *slot;
    if (n->kind == N2T_NODE_LEAF) {
        if (n->surface_id != id)
            return -ENOENT;
        n2t_layout_free(n);
        *slot = NULL;
        return 0;
    }
    for (size_t i = 0; i < n->count; i++) {
        if (n2t_layout_close_leaf(&n->children[i], id))
            continue;
        if (n->children[i])
            return 0;
        n->count--;
        memmove(n->children + i, n->children + i + 1, (n->count - i) * sizeof *n->children);
        if (n->active_idx && (i < n->active_idx || n->active_idx == n->count))
            n->active_idx--;
        /* Removing the background leaves a standalone popup. */
        if (n->count == 1 && n->kind == N2T_NODE_FLOAT && i == 0)
            return 0;
        if (n->count <= 1) {
            *slot = n->count ? n->children[0] : NULL;
            n->count = 0;
            n2t_layout_free(n);
        }
        return 0;
    }
    return -ENOENT;
}

typedef struct {
    uint32_t x, y, w, h;
} Rect;
typedef struct {
    Placement *items;
    size_t cap, count;
    const n2t_theme *theme;
    n2t_draw_builder *draw;
    uint32_t focus;
    int16_t next_z;
} Pass;

static uint32_t smaller(uint32_t a, uint32_t b) { return a < b ? a : b; }
static uint32_t scale(uint32_t length, float ratio)
{
    return (uint32_t)(length * (double)ratio + 0.5);
}

static int fill(Pass *p, Rect r, uint32_t color)
{
    if (!r.w || !r.h)
        return 0;
    return n2t_grid_fill(p->draw, r.x, r.y, r.w, r.h, color);
}

static int header(Pass *p, const Node *n, Rect r, size_t i)
{
    if (!r.w || !r.h)
        return 0;
    bool active = i == n->active_idx;
    int rc = fill(p, r, active ? p->theme->base[15] : p->theme->status_bg);
    if (rc || r.w < (uint32_t)n->grid.cw)
        return rc;
    const Node *child = n->children[i];
    char fallback[32];
    if (child->kind == N2T_NODE_LEAF)
        snprintf(fallback, sizeof fallback, "#%u", child->surface_id);
    else
        snprintf(fallback, sizeof fallback, "Tab %zu", i + 1);
    const char *label = child->label ? child->label : fallback;
    if (!*label)
        return 0;
    n2t_draw_clip_push clip = {(int32_t)r.x, (int32_t)r.y, r.w, r.h};
    rc = n2t_draw_builder_clip_push(p->draw, &clip);
    if (rc)
        return rc;
    uint32_t padding = r.w >= 3u * n->grid.cw ? n->grid.cw : 0;
    rc = n2t_grid_text(p->draw, r.x + padding, r.y, label, p->theme->status_fg);
    int pop = n2t_draw_builder_clip_pop(p->draw, &(n2t_draw_clip_pop){0});
    return rc ? rc : pop;
}

static int walk(Pass *p, const Node *n, Rect r, int16_t z, bool visible)
{
    visible = visible && r.w && r.h;
    if (n->kind == N2T_NODE_LEAF) {
        uint32_t b = n->border;
        Rect outer = r;
        uint32_t dx = smaller(b, r.w), dy = smaller(b, r.h);
        r.x += dx;
        r.y += dy;
        r.w -= dx;
        r.h -= dy;
        r.w -= smaller(b, r.w);
        r.h -= smaller(b, r.h);
        if (p->draw && visible && b) {
            uint32_t color = n->surface_id == p->focus ? p->theme->base[10] : p->theme->base[3];
            if (!r.w || !r.h)
                return fill(p, outer, color);
            Rect edges[] = {{outer.x, outer.y, outer.w, b},
                            {outer.x, r.y + r.h, outer.w, b},
                            {outer.x, r.y, b, r.h},
                            {r.x + r.w, r.y, b, r.h}};
            for (size_t i = 0; i < 4; i++) {
                int rc = fill(p, edges[i], color);
                if (rc)
                    return rc;
            }
        }
        if (p->count < p->cap)
            p->items[p->count] = (Placement){
                n->surface_id, (int32_t)r.x, (int32_t)r.y, r.w, r.h, z, visible && r.w && r.h};
        p->count++;
        return 0;
    }
    if (n->kind == N2T_NODE_FLOAT) {
        if (n->count == 2) {
            int rc = walk(p, n->children[0], r, z, visible);
            if (rc)
                return rc;
        }
        if (n->width_fraction) {
            uint32_t w = scale(r.w, n->width_fraction), h = scale(r.h, n->height_fraction);
            r = (Rect){r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h};
        } else {
            uint32_t x = smaller(n->x, r.w), y = smaller(n->y, r.h);
            r = (Rect){r.x + x, r.y + y, smaller(n->w, r.w - x), smaller(n->h, r.h - y)};
        }
        /* Allocate after the background, including any nested popups. */
        int16_t popup_z = ++p->next_z;
        return walk(p, n->children[n->count - 1], r, popup_z, visible);
    }
    if (n->kind == N2T_NODE_TABS) {
        uint32_t bar = smaller(n->bar_height, r.h);
        Rect body = {r.x, r.y + bar, r.w, r.h - bar};
        uint32_t cols = p->draw && visible ? n2t_grid_cols(n->grid, r.w) : 0;
        uint32_t left = 0;
        for (size_t i = 0; i < n->count; i++) {
            /* Keep the active label visible when there are fewer cells than tabs. */
            if (p->draw && visible && (cols >= n->count || i == n->active_idx)) {
                uint32_t right = r.w;
                if (cols >= n->count && i + 1 < n->count)
                    right = n2t_grid_x(n->grid, (uint64_t)(i + 1) * cols / n->count);
                int rc = header(p, n, (Rect){r.x + left, r.y, right - left, bar}, i);
                if (rc)
                    return rc;
                left = right;
            }
            int rc = walk(p, n->children[i], body, z, visible && i == n->active_idx);
            if (rc)
                return rc;
        }
        return 0;
    }
    bool horizontal = n->kind == N2T_NODE_HSPLIT;
    uint32_t length = horizontal ? r.w : r.h, gap = smaller(n->gap, length);
    uint32_t a = scale(length - gap, n->ratio), b = length - gap - a;
    Rect first = r, second = r;
    if (horizontal) {
        first.w = a;
        second.x += a + gap;
        second.w = b;
    } else {
        first.h = a;
        second.y += a + gap;
        second.h = b;
    }
    int rc = walk(p, n->children[0], first, z, visible);
    return rc ? rc : walk(p, n->children[1], second, z, visible);
}

int n2t_layout_solve(const Node *root, uint32_t w, uint32_t h, Placement *out, size_t cap,
                     size_t *count)
{
    if (!count || (!out && cap) || w > INT32_MAX || h > INT32_MAX)
        return -EINVAL;
    Pass pass = {.items = out, .cap = cap};
    if (root)
        walk(&pass, root, (Rect){0, 0, w, h}, 0, true);
    *count = pass.count;
    return pass.count > cap ? -ENOSPC : 0;
}

int n2t_layout_render_chrome(const Node *root, uint32_t focus, uint32_t w, uint32_t h,
                             const n2t_theme *theme, n2t_draw_builder *builder)
{
    if (!theme || !builder || w > INT32_MAX || h > INT32_MAX)
        return -EINVAL;
    Pass pass = {.theme = theme, .draw = builder, .focus = focus};
    int rc = n2t_draw_builder_clear(builder, &(n2t_draw_clear){theme->bg});
    if (rc || !root)
        return rc;
    return walk(&pass, root, (Rect){0, 0, w, h}, 0, true);
}

uint32_t n2t_layout_focus_dir(const Placement *items, size_t count, uint32_t id, char dir)
{
    const Placement *from = NULL;
    if (!items || !dir || !strchr("hjkl", dir))
        return id;
    for (size_t i = 0; i < count; i++)
        if (items[i].visible && items[i].surface_id == id)
            from = &items[i];
    if (!from)
        return id;
    bool horizontal = dir == 'h' || dir == 'l';
    double best = 0;
    uint32_t result = id;
    bool aligned = false;
    for (size_t i = 0; i < count; i++) {
        const Placement *to = &items[i];
        if (!to->visible || to == from)
            continue;
        double dx = to->x + (double)to->w / 2 - from->x - (double)from->w / 2;
        double dy = to->y + (double)to->h / 2 - from->y - (double)from->h / 2;
        double along = horizontal ? dx : dy, cross = horizontal ? dy : dx;
        if (dir == 'h' || dir == 'k')
            along = -along;
        if (along <= 0)
            continue;
        double span = horizontal ? from->h + (double)to->h : from->w + (double)to->w;
        bool overlap = cross * 2 < span && cross * 2 > -span;
        double score = along * along + cross * cross;
        if (result == id || (overlap && !aligned) || (overlap == aligned && score < best)) {
            result = to->surface_id;
            aligned = overlap;
            best = score;
        }
    }
    return result;
}
