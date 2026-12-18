#include "../examples/layout/layout_tree.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef n2t_layout_node Node;
typedef n2t_layout_placement Placement;

static Node *parse(const char *src)
{
    Node *root = NULL;
    assert(!n2t_layout_parse(src, &root) && root);
    return root;
}

static void parser(void)
{
    Node *n = parse(" (vsplit 0.5 (leaf 10) (hsplit 0.6 (leaf 11) (tabs (leaf 12) (leaf 13))))\n");
    assert(n->kind == N2T_NODE_VSPLIT && n->children[1]->kind == N2T_NODE_HSPLIT);
    assert(n->children[1]->children[1]->count == 2);
    n2t_layout_free(n);
    const char *bad[] = {NULL,
                         "",
                         "(",
                         ")",
                         "()",
                         "(leaf)",
                         "(leaf 0)",
                         "(leaf -2)",
                         "(leaf 4294967296)",
                         "(leaf 12x)",
                         "(leaf 1) extra",
                         "(leaf 2))",
                         "(leaf 3 \"open)",
                         "(leaf 1 2 3)",
                         "(tabs)",
                         "(tabs (leaf 1) (leaf 1))",
                         "(tabs (leaf 1)",
                         "(tab (leaf 1))",
                         "(hsplit nan (leaf 1) (leaf 2))",
                         "(vsplit .91 (leaf 1) (leaf 2))",
                         "(hsplit .09 (leaf 1) (leaf 2))",
                         "(hsplit .5 (leaf 1))",
                         "(vsplit .5 (leaf 1) (leaf 2) (leaf 3))",
                         "(float 0 1 (leaf 1))",
                         "(float 1.1 .5 (leaf 1))",
                         "(float 1 2 3 (leaf 1))",
                         "(float .3 .4)"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        assert(n2t_layout_parse(bad[i], &n) < 0 && !n);
    }
    char deep[2048] = "";
    for (unsigned i = 1; i < N2T_LAYOUT_DEPTH; i++)
        strcat(deep, "(tabs ");
    strcat(deep, "(leaf 1)");
    for (unsigned i = 1; i < N2T_LAYOUT_DEPTH; i++)
        strcat(deep, ")");
    n = parse(deep);
    assert(n2t_layout_split(n, 1, N2T_NODE_VSPLIT, .5f, 2) == -E2BIG);
    n2t_layout_free(n);
    char deeper[2100];
    snprintf(deeper, sizeof deeper, "(tabs %s)", deep);
    assert(n2t_layout_parse(deeper, &n) == -E2BIG && !n);
}

static void check(Placement p, uint32_t id, int x, int y, uint32_t w, uint32_t h, int z,
                  bool visible)
{
    assert(p.surface_id == id && p.x == x && p.y == y && p.w == w && p.h == h);
    assert(p.z_order == z && p.visible == visible);
}

static void geometry(void)
{
    Node *n = parse("(float .8 .7 (vsplit .5 4 (leaf 10) (hsplit .6 5 (leaf 11) "
                    "(tabs (leaf 12) (leaf 13)))) (leaf 20))");
    Placement p[5];
    size_t count;
    assert(n2t_layout_solve(n, 1000, 800, NULL, 0, &count) == -ENOSPC && count == 5);
    assert(!n2t_layout_solve(n, 1000, 800, p, 5, &count) && count == 5);
    check(p[0], 10, 1, 1, 998, 396, 0, true);
    check(p[1], 11, 1, 403, 595, 396, 0, true);
    check(p[2], 12, 603, 423, 396, 376, 0, true);
    check(p[3], 13, 603, 423, 396, 376, 0, false);
    check(p[4], 20, 101, 121, 798, 558, 1, true);
    assert(!n2t_layout_select_tab(n, 12, 1));
    assert(!n2t_layout_solve(n, 1000, 800, p, 5, &count) && !p[2].visible && p[3].visible);
    assert(!n2t_layout_close_leaf(&n, 20) && n->kind == N2T_NODE_VSPLIT);
    assert(!n2t_layout_solve(n, 1, 2, p, 5, &count) && count == 4);
    for (size_t i = 0; i < count; i++)
        assert(!p[i].visible);
    n2t_layout_free(n);
    n = parse("(float 90 12 30 40 (float .5 .5 (leaf 4 0)))");
    assert(!n2t_layout_solve(n, 100, 100, p, 5, &count) && count == 1);
    check(p[0], 4, 92, 22, 5, 20, 2, true);
    n2t_layout_free(n);
    n = parse("(float .9 .9 (float .5 .5 (leaf 1) (leaf 2)) (leaf 3))");
    assert(!n2t_layout_solve(n, 100, 100, p, 5, &count) && count == 3);
    assert(p[0].z_order < p[1].z_order && p[1].z_order < p[2].z_order);
    n2t_layout_free(n);
    n = parse("(hsplit .5 (leaf 1 0) (leaf 2 0))");
    for (uint32_t w = 1; w < 200; w++) {
        assert(!n2t_layout_solve(n, w, 30, p, 5, &count));
        assert((uint32_t)p[1].x == p[0].w && p[0].w + p[1].w == w);
    }
    n2t_layout_free(n);
}

static void mutations(void)
{
    Node *n = parse("(leaf 1 \"editor\")");
    assert(!n2t_layout_split(n, 1, N2T_NODE_HSPLIT, .5f, 2));
    assert(!strcmp(n->children[0]->label, "editor"));
    assert(n2t_layout_split(n, 2, N2T_NODE_VSPLIT, .5f, 1) == -EEXIST);
    assert(!n2t_layout_split(n, 1, N2T_NODE_VSPLIT, .5f, 3));
    assert(!n2t_layout_split(n, 2, N2T_NODE_VSPLIT, .5f, 4));
    Placement p[4];
    size_t count;
    assert(!n2t_layout_solve(n, 400, 300, p, 4, &count) && count == 4);
    assert(n2t_layout_focus_dir(p, count, 1, 'l') == 2);
    assert(n2t_layout_focus_dir(p, count, 2, 'j') == 4);
    assert(n2t_layout_focus_dir(p, count, 4, 'h') == 3);
    assert(n2t_layout_focus_dir(p, count, 3, 'k') == 1);
    assert(n2t_layout_focus_dir(p, count, 3, 'h') == 3);
    assert(n2t_layout_set_ratio(n, 3, 1) < 0);
    assert(!n2t_layout_set_ratio(n, 3, .25f));
    assert(!n2t_layout_solve(n, 400, 300, p, 4, &count));
    check(p[1], 3, 1, 76, 198, 223, 0, true);
    assert(!n2t_layout_close_leaf(&n, 3));
    assert(n->children[0]->surface_id == 1);
    assert(!n2t_layout_close_leaf(&n, 1) && n->kind == N2T_NODE_VSPLIT);
    assert(!n2t_layout_close_leaf(&n, 2) && n->surface_id == 4);
    assert(!n2t_layout_close_leaf(&n, 4) && !n);
    assert(!n2t_layout_solve(n, 400, 300, p, 4, &count) && !count);
    n = parse("(hsplit .5 (leaf 1) (tabs (leaf 2) (leaf 3) (leaf 4)))");
    assert(n2t_layout_select_tab(n, 2, 3) == -ERANGE);
    assert(!n2t_layout_select_tab(n, 2, 2));
    assert(!n2t_layout_close_leaf(&n, 2));
    assert(!n2t_layout_solve(n, 400, 300, p, 4, &count));
    assert(n2t_layout_focus_dir(p, count, 1, 'l') == 4);
    assert(!n2t_layout_close_leaf(&n, 4) && n->children[1]->surface_id == 3);
    n2t_layout_free(n);
}

static void chrome(void)
{
    Node *n = parse("(hsplit .5 (leaf 1) (tabs (leaf 2 \"two words\") (leaf 3)))");
    n2t_draw_builder b;
    n2t_theme theme = n2t_theme_gogh();
    assert(!n2t_draw_builder_init(&b));
    assert(!n2t_layout_render_chrome(n, 2, 400, 300, &theme, &b));
    n2t_bytes data;
    assert(!n2t_draw_builder_finish(&b, &data));
    n2t_draw_iter iter;
    assert(!n2t_draw_iter_init(&iter, data.data, data.len));
    n2t_draw_command cmd;
    int rc, active = 0, inactive = 0, labels = 0, bars = 0;
    assert(n2t_draw_iter_next(&iter, &cmd) == 1 && cmd.header.opcode == N2T_DRAW_CLEAR);
    while ((rc = n2t_draw_iter_next(&iter, &cmd)) == 1) {
        if (cmd.header.opcode == N2T_DRAW_FILL_RECT) {
            n2t_draw_fill_rect r = cmd.body.fill_rect;
            if (r.color == N2T_GOGH_BASE0A) {
                active++;
                assert(r.x >= 200 && r.y >= 17);
            } else if (r.color == N2T_GOGH_BASE03) {
                inactive++;
                assert(r.x < 200);
            } else {
                bars++;
                assert(r.y == 0 && r.h == 17);
                assert(r.x == (bars == 1 ? 200 : 296) && r.w == (bars == 1 ? 96u : 104u));
                assert(r.color == (bars == 1 ? theme.base[15] : theme.status_bg));
            }
        } else if (cmd.header.opcode == N2T_DRAW_TEXT_RUN) {
            n2t_draw_text_run t = cmd.body.text_run;
            assert(!t.font_id && !t.size && t.color == theme.status_fg);
            assert(t.x == (labels ? 304 : 208) && t.y == 0);
            n2t_string s = t.text;
            const char *expected = labels ? "#3" : "two words";
            assert(s.len == strlen(expected) && !memcmp(s.data, expected, s.len));
            labels++;
        }
    }
    assert(rc == 0 && active == 4 && inactive == 4 && bars == 2 && labels == 2);
    n2t_draw_builder_reset(&b);
    assert(!n2t_layout_select_tab(n, 2, 1));
    assert(!n2t_layout_render_chrome(n, 3, 16, 300, &theme, &b));
    assert(!n2t_draw_builder_finish(&b, &data));
    assert(!n2t_draw_iter_init(&iter, data.data, data.len));
    labels = 0;
    while ((rc = n2t_draw_iter_next(&iter, &cmd)) == 1) {
        if (cmd.header.opcode == N2T_DRAW_TEXT_RUN) {
            n2t_string s = cmd.body.text_run.text;
            assert(s.len == 2 && !memcmp(s.data, "#3", 2));
            labels++;
        }
    }
    assert(!rc && labels == 1);
    n2t_draw_builder_free(&b);
    n2t_layout_free(n);
}

int main(void)
{
    assert(!unsetenv("N2T_TERM_CELL_W"));
    assert(!unsetenv("N2T_TERM_CELL_H"));
    parser();
    geometry();
    mutations();
    assert(!setenv("N2T_TERM_CELL_W", "8", 1));
    assert(!setenv("N2T_TERM_CELL_H", "17", 1));
    chrome();
    Node *custom = parse("(tabs 25 (leaf 1))");
    assert(custom->bar_height == 25);
    n2t_layout_free(custom);
    puts("layout tests passed");
    return 0;
}
