#ifndef N2T_LAYOUT_TREE_H
#define N2T_LAYOUT_TREE_H

#include "n2t_draw.h"
#include "n2t_grid.h"
#include "../../gui/n2t_theme.h"
#include <stdbool.h>

#define N2T_LAYOUT_DEPTH 64
#define N2T_LAYOUT_LIMIT 1024

typedef enum {
    N2T_NODE_LEAF,
    N2T_NODE_HSPLIT,
    N2T_NODE_VSPLIT,
    N2T_NODE_TABS,
    N2T_NODE_FLOAT
} n2t_layout_kind;

typedef struct n2t_layout_node {
    n2t_layout_kind kind;
    struct n2t_layout_node **children;
    size_t count, active_idx;
    uint32_t surface_id, border, gap, bar_height;
    n2t_grid grid;
    char *label;
    float ratio, width_fraction, height_fraction;
    uint32_t x, y, w, h;
} n2t_layout_node;

typedef struct {
    uint32_t surface_id;
    int32_t x, y;
    uint32_t w, h;
    int16_t z_order;
    bool visible;
} n2t_layout_placement;

/* Parsed trees own their children and labels. IDs are unique and nonzero.
 * (leaf ID ["label"] [border_px]) default border 1
 * (hsplit ratio [gap_px] A B) left/right, vsplit top/bottom
 * (tabs [bar_height_px] A ...) default one row
 * (float width_fraction height_fraction [background] popup) centered
 * (float x y width height [background] popup) parent-relative pixels
 * Integer results are zero or negative errno. Mutations target a leaf ID
 * and its nearest enclosing split / tabs. Closing the last leaf clears root. */
int n2t_layout_parse(const char *src, n2t_layout_node **out);
void n2t_layout_free(n2t_layout_node *root);
int n2t_layout_split(n2t_layout_node *root, uint32_t id, n2t_layout_kind kind, float ratio,
                     uint32_t new_id);
int n2t_layout_close_leaf(n2t_layout_node **root, uint32_t id);
int n2t_layout_set_ratio(n2t_layout_node *root, uint32_t id, float ratio);
int n2t_layout_select_tab(n2t_layout_node *root, uint32_t id, size_t index);
/* One entry per leaf in tree order, including hidden tabs. On -ENOSPC,
 * count gives the required capacity. NULL root represents an empty layout. */
int n2t_layout_solve(const n2t_layout_node *root, uint32_t w, uint32_t h, n2t_layout_placement *out,
                     size_t cap, size_t *count);
/* Returns current ID when there is no visible neighbor. */
uint32_t n2t_layout_focus_dir(const n2t_layout_placement *items, size_t count, uint32_t id,
                              char direction);
int n2t_layout_render_chrome(const n2t_layout_node *root, uint32_t focused, uint32_t w, uint32_t h,
                             const n2t_theme *theme, n2t_draw_builder *builder);
#endif
