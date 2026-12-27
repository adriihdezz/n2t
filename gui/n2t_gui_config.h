#ifndef N2T_GUI_CONFIG_H
#define N2T_GUI_CONFIG_H

#include <stdbool.h>
#include <string.h>
#include "n2t_proto.h"
#include "n2t_gui_defaults.h"
#include "n2t_theme.h"

typedef struct n2t_gui_config {
    char *connect_uri;
    char *session_name;
    uint32_t surface_id; /* Zero selects the session root or first surface. */
    bool read_only, measure_font;
    enum n2t_resize_policy resize_policy;
    int width, height;
    char *font_path;
    float font_size;
    bool cli_font_path, cli_font_size;
    char *title;
    char *config_path;
    n2t_theme theme;
} n2t_gui_config;

static inline n2t_theme n2t_gui_theme(n2t_theme t, const char *colors)
{
    n2t_color_override(colors, "bg", &t.bg);
    n2t_color_override(colors, "fg", &t.fg);
    n2t_color_override(colors, "accent", &t.accent);
    n2t_color_override(colors, "status_bg", &t.status_bg);
    n2t_color_override(colors, "status_fg", &t.status_fg);
    n2t_color_override(colors, "readonly_badge", &t.readonly_badge);
    return t;
}

static inline bool n2t_gui_hide_mouse(const char *value)
{
    return !value || !*value || !strcmp(value, "1");
}

/* Only Unix sockets are local. A bridge may reach the server over a
 * Unix socket even when the viewer connects remotely. */
static inline uint64_t n2t_gui_viewer_caps(const char *uri)
{
    uint64_t caps = N2T_CAP_DRAW_LIST | N2T_CAP_RASTER_TILE | N2T_CAP_LZ4 | N2T_CAP_ZSTD |
                    N2T_CAP_COMPOSE | N2T_CAP_SHARING | N2T_CAP_DESKTOP_OUTPUT;
#ifndef __EMSCRIPTEN__
    if (!strncmp(uri, "unix://", 7)) return caps | N2T_CAP_SHM | N2T_CAP_SHM_REPLAY;
    caps |= N2T_CAP_DRAW_ZSTD | N2T_CAP_RGB8_REPLAY;
#else
    (void)uri;
#endif
    return caps | N2T_CAP_REMOTE_REPLAY;
}

/* Initialize once with defaults. The config owns its strings. All int
 * functions return 0 on success or -1 on failure. Free even on failure. */
int n2t_gui_config_defaults(n2t_gui_config *cfg);
/* Config.gui uses the field names above. Config.theme accepts base00..base0F
 * and semantic slots. Config.gui.colors overrides viewer slots. Colors accept
 * packed RGBA numbers or RGB/RGBA hex strings with an optional #. */
int n2t_gui_config_load_lua(n2t_gui_config *cfg, const char *path);
/* Loads --config first, then applies explicit CLI options. flag.h consumes
 * argv entries and exits for help and shell completion requests. */
int n2t_gui_config_parse_args(n2t_gui_config *cfg, int argc, char **argv);
void n2t_gui_config_free(n2t_gui_config *cfg);

#endif
