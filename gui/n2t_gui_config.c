#define _GNU_SOURCE
#include "n2t_gui_config.h"

#include "n2t_transport.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <flag.h>
#include <lauxlib.h>

static int gui_dofile(lua_State *L, const char *path)
{
    if (luaL_loadstring(L,
        "local dir = (...):match('^(.*/)') or './' "
        "local module, init = dir .. '?.lua', dir .. '?/init.lua' "
        "local paths = {module, init} "
        "for p in (package.path .. ';'):gmatch('(.-);') do "
        "  if p ~= module and p ~= init then paths[#paths + 1] = p end "
        "end "
        "package.path = table.concat(paths, ';')")) return -1;
    lua_pushstring(L, path);
    if (lua_pcall(L, 1, 0, 0) || luaL_dofile(L, path)) return -1;
    /* Accept a returned cli.lua table alongside the standalone Config global. */
    if (lua_istable(L, 1)) {
        lua_getglobal(L, "Config");
        if (lua_isnil(L, -1)) {
            lua_pushvalue(L, 1);
            lua_setglobal(L, "Config");
        }
        lua_pop(L, 1);
    }
    return 0;
}

/* conf.h owns the Lua state and calls luaL_dofile immediately after openlibs. */
#undef luaL_dofile
#define luaL_dofile gui_dofile
#define INCLUDE_CONF_IMPLEMENTATION
#include <conf.h>
#undef luaL_dofile

bool n2t_gui_valid_font_size(double size);

void n2t_gui_config_free(n2t_gui_config *cfg)
{
    free(cfg->connect_uri);
    free(cfg->session_name);
    free(cfg->font_path);
    free(cfg->title);
    free(cfg->config_path);
    *cfg = (n2t_gui_config){0};
}

int n2t_gui_config_defaults(n2t_gui_config *cfg)
{
    *cfg = (n2t_gui_config){
        .resize_policy = N2T_RESIZE_POLICY_ACTIVE_CLIENT,
        .width = 1280, .height = 800, .font_size = N2T_GUI_DEFAULT_FONT_SIZE,
        .title = strdup("n2t"),
        .theme = n2t_gui_theme(n2t_theme_env(), getenv("N2T_GUI_COLORS")),
    };
    return cfg->title ? 0 : -1;
}

static int replace_string(char **dst, const char *src)
{
    if (!src) return 0;
    char *copy = strdup(src);
    if (!copy) return -1;
    free(*dst);
    *dst = copy;
    return 0;
}

static int set_policy(n2t_gui_config *cfg, const char *name)
{
    if (!strcmp(name, "active")) cfg->resize_policy = N2T_RESIZE_POLICY_ACTIVE_CLIENT;
    else if (!strcmp(name, "min")) cfg->resize_policy = N2T_RESIZE_POLICY_MIN;
    else if (!strcmp(name, "fixed")) cfg->resize_policy = N2T_RESIZE_POLICY_FIXED_SCALED;
    else return -1;
    return 0;
}

static bool valid_uint(double n)
{
    return n >= 0 && n <= UINT32_MAX && (uint32_t)n == n;
}

static int read_color(Conf conf, const char *section, const char *name, uint32_t *color)
{
    double n;
    int rc = Conf_get_num(conf, &n, "Config.%s.%s", section, name);
    if (rc == CONF_UNDEF) return 0;
    if (rc == CONF_OK) {
        if (!valid_uint(n)) return -1;
        *color = (uint32_t)n;
        return 0;
    }

    const char *s;
    if (Conf_get_str(conf, &s, "Config.%s.%s", section, name) != CONF_OK)
        return -1;
    if (*s == '#') ++s;
    size_t len = strlen(s);
    if ((len != 6 && len != 8) || strspn(s, "0123456789abcdefABCDEF") != len)
        return -1;
    uint32_t hex = (uint32_t)strtoul(s, NULL, 16);
    *color = len == 6 ? (hex << 8) | 0xffu : hex;
    return 0;
}

static int read_theme(Conf conf, n2t_theme *t)
{
    int len;
    int rc = Conf_get_len(conf, &len, "Config.theme");
    if (rc == CONF_UNDEF) return 0;
    if (rc != CONF_OK) return -1;
    for (unsigned i = 0; i < 16; ++i) {
        char name[7];
        snprintf(name, sizeof name, "base%02x", i);
        if (read_color(conf, "theme", name, &t->base[i])) return -1;
        if (i >= 10) {
            snprintf(name, sizeof name, "base%02X", i);
            if (read_color(conf, "theme", name, &t->base[i])) return -1;
        }
    }
    n2t_theme_apply_base(t);
    struct { const char *name; uint32_t *value; } slots[] = {
        {"bg", &t->bg}, {"fg", &t->fg}, {"cursor", &t->cursor},
        {"border", &t->border}, {"accent", &t->accent}, {"selection", &t->selection},
        {"status_bg", &t->status_bg}, {"status_fg", &t->status_fg},
        {"tab_bg", &t->tab_bg}, {"tab_active", &t->tab_active},
        {"tab_inactive", &t->tab_inactive}, {"tab_fg", &t->tab_fg}, {"tab_pin", &t->tab_pin},
    };
    for (size_t i = 0; i < sizeof slots / sizeof slots[0]; ++i)
        if (read_color(conf, "theme", slots[i].name, slots[i].value)) return -1;
    return 0;
}

static int read_gui_colors(Conf conf, n2t_theme *t)
{
    *t = n2t_gui_theme(*t, getenv("N2T_GUI_COLORS"));
    struct { const char *name; uint32_t *value; } slots[] = {
        {"bg", &t->bg}, {"fg", &t->fg}, {"accent", &t->accent},
        {"status_bg", &t->status_bg}, {"status_fg", &t->status_fg},
        {"readonly_badge", &t->readonly_badge},
    };
    for (size_t i = 0; i < sizeof slots / sizeof slots[0]; ++i)
        if (read_color(conf, "gui.colors", slots[i].name, slots[i].value)) return -1;
    return 0;
}

static int set_font_size(n2t_gui_config *cfg, double n)
{
    if (!n2t_gui_valid_font_size(n)) return -1;
    cfg->font_size = (float)n;
    return 0;
}

static int read_gui(Conf conf, n2t_gui_config *cfg)
{
    struct { const char *name; char **value; } strings[] = {
        {"connect_uri", &cfg->connect_uri}, {"session_name", &cfg->session_name},
        {"font_path", &cfg->font_path}, {"title", &cfg->title},
    };
    const char *s;
    int rc;
    for (size_t i = 0; i < sizeof strings / sizeof strings[0]; ++i) {
        rc = Conf_get_str(conf, &s, "Config.gui.%s", strings[i].name);
        if (rc == CONF_UNDEF) continue;
        if (rc != CONF_OK || replace_string(strings[i].value, s)) return -1;
    }
    rc = Conf_get_str(conf, &s, "Config.gui.resize_policy");
    if (rc != CONF_UNDEF && (rc != CONF_OK || set_policy(cfg, s))) return -1;

    int b;
    rc = Conf_get_bool(conf, &b, "Config.gui.read_only");
    if (rc == CONF_OK) cfg->read_only = b;
    else if (rc != CONF_UNDEF) return -1;

    double n;
    rc = Conf_get_num(conf, &n, "Config.gui.surface_id");
    if (rc == CONF_OK && valid_uint(n)) cfg->surface_id = (uint32_t)n;
    else if (rc != CONF_UNDEF) return -1;

    rc = Conf_get_num(conf, &n, "Config.gui.width");
    if (rc == CONF_OK && valid_uint(n) && n > 0 && n <= INT_MAX) cfg->width = (int)n;
    else if (rc != CONF_UNDEF) return -1;
    rc = Conf_get_num(conf, &n, "Config.gui.height");
    if (rc == CONF_OK && valid_uint(n) && n > 0 && n <= INT_MAX) cfg->height = (int)n;
    else if (rc != CONF_UNDEF) return -1;

    rc = Conf_get_num(conf, &n, "Config.gui.font_size");
    if (rc != CONF_UNDEF && (rc != CONF_OK || set_font_size(cfg, n))) return -1;
    return 0;
}

int n2t_gui_config_load_lua(n2t_gui_config *cfg, const char *path)
{
    Conf conf;
    if (!path || Conf_open(&conf, path) != CONF_OK) return -1;
    int failed = read_gui(conf, cfg) || read_theme(conf, &cfg->theme) ||
                 read_gui_colors(conf, &cfg->theme) || replace_string(&cfg->config_path, path);
    Conf_close(conf);
    return failed ? -1 : 0;
}

static int parse_uint(const char *s, uint32_t *value)
{
    char *end;
    if (!isdigit((unsigned char)*s)) return -1;
    errno = 0;
    unsigned long n = strtoul(s, &end, 10);
    if (errno || *end || n > UINT32_MAX) return -1;
    *value = (uint32_t)n;
    return 0;
}

static int parse_dimension(const char *s, int *value)
{
    uint32_t n;
    if (parse_uint(s, &n) || !n || n > INT_MAX) return -1;
    *value = (int)n;
    return 0;
}

int n2t_gui_config_parse_args(n2t_gui_config *cfg, int argc, char **argv)
{
    const char *config, *uri, *session, *surface, *readonly, *policy;
    const char *width, *height, *font, *size, *title, *measure;
    flag_program(.help = "Attach to an n2t surface");
    flag_add(&config, "--config", .nargs = 1, .help = "Lua configuration file");
    flag_add(&uri, "--connect", .nargs = 1, .help = "Server URI");
    flag_add(&session, "--session", .nargs = 1, .help = "Session name");
    flag_add(&surface, "--surface", .nargs = 1, .help = "Surface ID (0 for session root)");
    flag_add(&readonly, "--read-only", .help = "Attach as spectator");
    flag_add(&policy, "--resize-policy", .nargs = 1, .help = "active, min or fixed");
    flag_add(&width, "--width", .nargs = 1, .help = "Window width");
    flag_add(&height, "--height", .nargs = 1, .help = "Window height");
    flag_add(&font, "--font-path", "--font", .nargs = 1, .help = "Monospace font file");
    flag_add(&measure, "--measure-font", .help = "Print cell width and height in pixels and exit");
    flag_add(&size, "--font-size", .nargs = 1, .help = "Font size");
    flag_add(&title, "--title", .nargs = 1, .help = "Window title");

    int result = -1;
    if (flag_parse(&argc, &argv)) goto done;
    if (argc > 1) {
        fprintf(stderr, "Unexpected argument: %s\n", argv[1]);
        goto done;
    }
    if (config && n2t_gui_config_load_lua(cfg, config)) goto done;
    if (replace_string(&cfg->connect_uri, uri) ||
        replace_string(&cfg->session_name, session) ||
        replace_string(&cfg->font_path, font) ||
        replace_string(&cfg->title, title)) goto done;
    cfg->cli_font_path = font != NULL;
    cfg->cli_font_size = size != NULL;
    cfg->measure_font = measure != NULL;
    if (readonly) cfg->read_only = true;
    if (policy && set_policy(cfg, policy)) goto done;
    if (surface && parse_uint(surface, &cfg->surface_id)) goto done;
    if (width && parse_dimension(width, &cfg->width)) goto done;
    if (height && parse_dimension(height, &cfg->height)) goto done;
    if (size) {
        char *end;
        double n = strtod(size, &end);
        if (*end || set_font_size(cfg, n)) goto done;
    }
    if (!cfg->measure_font && !cfg->connect_uri) {
        char path[N2T_SOCKET_PATH_CAP];
        if (n2t_default_socket_path(path, sizeof path) < 0) goto done;
        if (asprintf(&cfg->connect_uri, "unix://%s", path) < 0) {
            cfg->connect_uri = NULL;
            goto done;
        }
    }
    result = 0;
done:
    flag_free();
    return result;
}
