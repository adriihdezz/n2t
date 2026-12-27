#ifndef N2T_KEYS_H
#define N2T_KEYS_H

/* Printable maps use committed characters. Plugin maps use USB keyboard usages. */
typedef enum {
    KEY_NONE, CMD_HELP, CMD_ALL, CMD_RUNNING, CMD_FOLDERS, CMD_TREE, CMD_TERM, CMD_WINDOW,
    CMD_NEXT, CMD_PREV, CMD_NUMBER, CMD_PIN, CMD_STOP, CMD_DETACH, CMD_DETACH_TAB,
    CMD_SEARCH, CMD_LEFT, CMD_DOWN, CMD_UP, CMD_RIGHT, CMD_FIRST, CMD_LAST,
    CMD_MOVE_LEFT, CMD_MOVE_DOWN, CMD_MOVE_UP, CMD_MOVE_RIGHT, CMD_RENAME,
    CMD_QUIT, CMD_FIT, CMD_RESET, CMD_IN, CMD_OUT, CMD_PAGE_UP, CMD_PAGE_DOWN,
    CMD_CLEAR, CMD_RELOAD, CMD_PARENT, CMD_PASTE, CMD_ACCEPT, CMD_CANCEL, CMD_OVERVIEW,
    CMD_POPOUT, CMD_ATTENTION
} n2t_command;

enum { MAP_WRITE = 1, MAP_APP = 2, MAP_TEXT = 4 };
typedef struct {
    unsigned key, alt;
    n2t_command action;
    const char *keys, *description;
    unsigned flags;
} n2t_mapping;

static inline const n2t_mapping *n2t_binding(const n2t_mapping *map, unsigned key)
{
    for (; map->keys; ++map)
        if (key && (key == map->key || key == map->alt)) return map;
    return map;
}

static inline n2t_command n2t_lookup(const n2t_mapping *map, unsigned key)
{
    return n2t_binding(map, key)->action;
}

/* The renderer derives printable shortcut names from the dispatch key.
 * An optional suffix lists alternate bindings handled by the widget. */
#define BIND(key, action, desc, flags) {key, 0, action, "", desc, MAP_TEXT | (flags)}
static const n2t_mapping leader_keys[] = {
    BIND('?', CMD_HELP, "Show commands", 0),
    BIND(' ', CMD_ALL, "All apps and sessions", MAP_APP),
    BIND('w', CMD_RUNNING, "Running sessions", MAP_APP),
    BIND('s', CMD_TREE, "Session tree", 0),
    BIND('o', CMD_OVERVIEW, "Session Overview", 0),
    BIND('f', CMD_FOLDERS, "Folder terminal", MAP_APP),
    BIND('c', CMD_TERM, "New terminal tab", MAP_APP),
    BIND('C', CMD_WINDOW, "New terminal window", MAP_APP),
    {0, 0, CMD_NEXT, "Tab", "Next tab", 0},
    {0, 0, CMD_PREV, "Shift+Tab", "Previous tab", 0},
    {'1', 0, CMD_NUMBER, "-9", "Select tab", MAP_TEXT},
    BIND('p', CMD_PIN, "Toggle persistence", MAP_APP | MAP_WRITE),
    BIND('r', CMD_RENAME, "Rename session", MAP_APP | MAP_WRITE),
    BIND('x', CMD_STOP, "Confirm stop for all viewers", MAP_APP | MAP_WRITE),
    BIND('D', CMD_DETACH_TAB, "Detach active tab", MAP_APP | MAP_WRITE),
    BIND('O', CMD_POPOUT, "Open active tab in a new window", 0),
    BIND('d', CMD_DETACH, "Detach window", MAP_WRITE),
    {0}
};

static const n2t_mapping overview_keys[] = {
    BIND('/', CMD_SEARCH, "Search", 0),
    BIND('a', CMD_ATTENTION, "Toggle tabs needing attention", 0),
    {'h', 0, CMD_LEFT, " or Left", "Previous tab", MAP_TEXT},
    {'l', 0, CMD_RIGHT, " or Right", "Next tab", MAP_TEXT},
    {'j', 0, CMD_DOWN, " or Down", "Next group", MAP_TEXT},
    {'k', 0, CMD_UP, " or Up", "Previous group", MAP_TEXT},
    BIND('g', CMD_FIRST, "First tab in group", 0),
    BIND('G', CMD_LAST, "Last tab in group", 0),
    BIND('H', CMD_MOVE_LEFT, "Move tab left", MAP_WRITE),
    BIND('L', CMD_MOVE_RIGHT, "Move tab right", MAP_WRITE),
    BIND('J', CMD_MOVE_DOWN, "Move tab to group below", MAP_WRITE),
    BIND('K', CMD_MOVE_UP, "Move tab to group above", MAP_WRITE),
    BIND('r', CMD_RENAME, "Rename session", MAP_WRITE),
    BIND('p', CMD_PIN, "Toggle persistence", MAP_WRITE),
    BIND('d', CMD_DETACH_TAB, "Detach tab from this window", MAP_WRITE),
    BIND('x', CMD_STOP, "Confirm stop for all viewers", MAP_WRITE),
    {0}
};

static const n2t_mapping viewer_keys[] = {
    {0x14, 0x29, CMD_QUIT, "q / Esc", "Quit viewer", 0},
    {0x0b, 0x50, CMD_LEFT, "h / Left", "Pan left", 0},
    {0x0d, 0x51, CMD_DOWN, "j / Down", "Pan down", 0},
    {0x0e, 0x52, CMD_UP, "k / Up", "Pan up", 0},
    {0x0f, 0x4f, CMD_RIGHT, "l / Right", "Pan right", 0},
    {0x2e, 0x57, CMD_IN, "= / KP+", "Zoom in", 0},
    {0x2d, 0x56, CMD_OUT, "- / KP-", "Zoom out", 0},
    {0x27, 0x62, CMD_RESET, "0 / KP0", "Reset zoom", 0},
    {0x09, 0, CMD_FIT, "f", "Fit to window", 0},
    {0}
};
static const n2t_mapping pdf_keys[] = {
    {0x4b, 0, CMD_PAGE_UP, "PageUp", "Scroll up a page", 0},
    {0x4e, 0, CMD_PAGE_DOWN, "PageDown", "Scroll down a page", 0},
    {0x4a, 0, CMD_FIRST, "Home", "Document start", 0},
    {0x4d, 0, CMD_LAST, "End", "Document end", 0},
    {0}
};
static const n2t_mapping board_keys[] = {{6, 0, CMD_CLEAR, "c", "Clear board", 0}, {0}};
static const n2t_mapping demo_keys[] = {{20, 0, CMD_QUIT, "q", "Quit counter", 0}, {0}};
static const n2t_mapping layout_keys[] = {
    {11, 0, CMD_LEFT, "h", "Focus left", 0},
    {13, 0, CMD_DOWN, "j", "Focus below", 0},
    {14, 0, CMD_UP, "k", "Focus above", 0},
    {15, 0, CMD_RIGHT, "l", "Focus right", 0},
    {30, 0, CMD_NUMBER, "1-9", "Select layout tab", 0},
    {0}
};
#define HINT(keys, desc) {0, 0, KEY_NONE, keys, desc, 0}
static const n2t_mapping navigation_keys[] = {
    BIND('/', CMD_SEARCH, "Search", 0),
    {'j', 0, CMD_DOWN, " / Down / Ctrl+n", "Next item", MAP_TEXT},
    {'k', 0, CMD_UP, " / Up / Ctrl+p", "Previous item", MAP_TEXT},
    HINT("Enter / Ctrl+o", "Open selection"),
    HINT("Esc / Ctrl+c", "Leave search or quit"),
    HINT("PgUp / PgDn", "Previous / next page"),
    HINT("Ctrl+u,w", "Clear search / delete word"),
    {0}
};
static const n2t_mapping files_keys[] = {
    {'h', 0, CMD_LEFT, " / Left", "Collapse or move to parent", MAP_TEXT},
    {'l', 0, CMD_RIGHT, " / Right", "Expand or move to child", MAP_TEXT},
    {42, 82, CMD_PARENT, "Backspace / Alt+Up", "Parent directory", 0},
    {21, 0, CMD_RELOAD, "Ctrl+r", "Reload directory", 0},
    {0}
};
static const n2t_mapping prompt_keys[] = {
    HINT("Enter / Esc", "Submit / cancel initial prompt"),
    HINT("Ctrl+u", "Clear prompt"),
    {0}
};
static const n2t_mapping term_keys[] = {{25, 0, CMD_PASTE, "Ctrl+Shift+v", "Paste clipboard", 0}, {0}};
#undef HINT
#undef BIND
#endif
