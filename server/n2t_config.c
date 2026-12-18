#define _GNU_SOURCE
#include "n2t_config.h"

#include "n2t_transport.h"

#include <errno.h>
#include <unistd.h>

#define INCLUDE_CONF_IMPLEMENTATION
#include <conf.h>
#include <flag.h>

void n2t_server_config_free(n2t_server_config *cfg)
{
    if (!cfg) return;
    free(cfg->unix_path);
    free(cfg->tcp_bind);
    free(cfg->ws_bind);
    free(cfg->crypto_key_path);
    free(cfg->psk_hex);
    free(cfg->config_path);
    *cfg = (n2t_server_config){0};
}

int n2t_server_config_defaults(n2t_server_config *cfg)
{
    if (!cfg) return -EINVAL;
    *cfg = (n2t_server_config){
        .tcp_port = 7420, .ws_port = 7421,
        .default_resize_policy = N2T_RESIZE_POLICY_ACTIVE_CLIENT,
        .max_clients = 256, .max_surfaces = 1024, .max_sessions = 256,
        .max_payload_len = N2T_MAX_PAYLOAD_LEN
    };
    char socket_path[N2T_SOCKET_PATH_CAP];
    int rc = n2t_default_socket_path(socket_path, sizeof socket_path);
    if (rc < 0) return rc;
    cfg->unix_path = strdup(socket_path);
    if (!cfg->unix_path) return -ENOMEM;

    char *path;
    const char *dir = getenv("XDG_CONFIG_HOME");
    const char *suffix = "/n2t/config.lua";
    if (!dir || !*dir) {
        dir = getenv("HOME");
        suffix = "/.config/n2t/config.lua";
    }
    if (dir && *dir) {
        if (asprintf(&path, "%s%s", dir, suffix) < 0) return -ENOMEM;
        if (access(path, F_OK) == 0)
            cfg->config_path = path;
        else
            free(path);
    }
    return 0;
}

static int replace_string(char **dst, const char *value)
{
    char *copy = strdup(value);
    if (!copy) return -ENOMEM;
    free(*dst);
    *dst = copy;
    return 0;
}

/* The same field definitions drive Lua lookups, flags and range checks. */
enum kind { STRING, PORT, LIMIT, POLICY };
struct option {
    const char *key, *flag, *alias, *help;
    enum kind kind;
    void *dst;
    const char *arg;
};

static int apply_option(struct option *opt, Conf conf)
{
    const char *value = opt->arg;
    const char *expected = "a nonempty string";
    if (opt->kind == PORT || opt->kind == LIMIT) {
        uint32_t max = opt->kind == PORT ? UINT16_MAX : UINT32_MAX;
        uint32_t min = 1;
        if (!strcmp(opt->key, "max_payload_len")) {
            min = 10;
            max = N2T_MAX_PAYLOAD_LEN;
        }
        uint32_t n;
        if (conf) {
            double num;
            int rc = Conf_get_num(conf, &num, "Config.server.%s", opt->key);
            if (rc == CONF_UNDEF) return 0;
            if (rc || !(num >= min && num <= max) || (uint32_t)num != num)
                goto bad_number;
            n = (uint32_t)num;
        } else {
            if (!value) return 0;
            if (!*value || value[strspn(value, "0123456789")]) goto bad_number;
            errno = 0;
            unsigned long v = strtoul(value, NULL, 10);
            if (errno || v < min || v > max) goto bad_number;
            n = (uint32_t)v;
        }
        if (opt->kind == PORT)
            *(uint16_t *)opt->dst = (uint16_t)n;
        else
            *(uint32_t *)opt->dst = n;
        return 0;
bad_number:
        fprintf(stderr, "%s%s expects an integer from %u to %u\n",
                conf ? "Config.server." : "", conf ? opt->key : opt->flag, min, max);
        return -EINVAL;
    }

    if (conf) {
        int rc = Conf_get_str(conf, &value, "Config.server.%s", opt->key);
        if (rc == CONF_UNDEF) return 0;
        if (rc) goto invalid;
    } else if (!value) {
        return 0;
    }
    if (opt->kind == POLICY) {
        enum n2t_resize_policy *policy = opt->dst;
        if (!strcmp(value, "active")) *policy = N2T_RESIZE_POLICY_ACTIVE_CLIENT;
        else if (!strcmp(value, "min")) *policy = N2T_RESIZE_POLICY_MIN;
        else if (!strcmp(value, "fixed")) *policy = N2T_RESIZE_POLICY_FIXED_SCALED;
        else {
            expected = "active, min or fixed";
            goto invalid;
        }
        return 0;
    }
    if (!*value) goto invalid;
    if (!strcmp(opt->key, "psk_hex") &&
        (strlen(value) != 64 || strspn(value, "0123456789abcdefABCDEF") != 64)) {
        expected = "64 hexadecimal digits";
        goto invalid;
    }
    return replace_string(opt->dst, value);

invalid:
    fprintf(stderr, "%s%s expects %s\n", conf ? "Config.server." : "",
            conf ? opt->key : opt->flag, expected);
    return -EINVAL;
}

static int configure(n2t_server_config *cfg, const char *path, int argc, char **argv)
{
#define FIELD(key, flag, alias, help, kind) { #key, flag, alias, help, kind, &cfg->key, NULL }
    struct option options[] = {
        FIELD(unix_path, "--socket", "--unix-path", "Unix socket path", STRING),
        FIELD(tcp_bind, "--tcp-bind", NULL, "TCP listen address", STRING),
        FIELD(tcp_port, "--tcp-port", NULL, "TCP port", PORT),
        FIELD(ws_bind, "--ws-bind", NULL, "WebSocket listen address", STRING),
        FIELD(ws_port, "--ws-port", NULL, "WebSocket port", PORT),
        FIELD(crypto_key_path, "--crypto-key", "--crypto-key-path", "Server key file", STRING),
        FIELD(psk_hex, "--psk-hex", NULL, "32-byte PSK in hex", STRING),
        FIELD(default_resize_policy, "--resize-policy", "--default-resize-policy",
              "active, min or fixed", POLICY),
        FIELD(max_clients, "--max-clients", NULL, "Client limit", LIMIT),
        FIELD(max_sessions, "--max-sessions", NULL, "Persistent session limit", LIMIT),
        FIELD(max_surfaces, "--max-surfaces", NULL, "Surface limit", LIMIT),
        FIELD(max_payload_len, "--max-payload-len", NULL, "Payload limit in bytes", LIMIT)
    };
#undef FIELD
    const size_t count = sizeof options / sizeof options[0];
    const char *file = NULL, *ro = NULL, *rw = NULL;
    int rc = 0;
    if (argv) {
        flag_program(.help = "Run n2t-server");
        flag_add(&file, "--config", "-c", .nargs = 1, .help = "Lua configuration file");
        flag_add(&ro, "--read-only", "--default-read-only", .help = "Start clients read-only");
        flag_add(&rw, "--no-read-only", .help = "Allow multiplayer input");
        for (size_t i = 0; i < count; ++i)
            flag_add(&options[i].arg, options[i].flag, options[i].alias,
                     .nargs = 1, .help = options[i].help);
        if (flag_parse(&argc, &argv) || argc != 1 || (ro && rw)) {
            fprintf(stderr, "Invalid, conflicting or unexpected arguments\n");
            flag_show_help(STDERR_FILENO);
            rc = -EINVAL;
            goto done;
        }
        path = file ? file : cfg->config_path;
    }
    if (path) {
        Conf conf;
        if (Conf_open(&conf, path) != CONF_OK) {
            fprintf(stderr, "Cannot load Lua config %s\n", path);
            rc = -EINVAL;
            goto done;
        }
        int read_only;
        int status = Conf_get_bool(conf, &read_only, "Config.server.default_read_only");
        if (status == CONF_OK)
            cfg->default_read_only = read_only;
        else if (status != CONF_UNDEF) {
            fprintf(stderr, "Config.server.default_read_only expects a boolean\n");
            rc = -EINVAL;
        }
        for (size_t i = 0; !rc && i < count; ++i)
            rc = apply_option(&options[i], conf);
        Conf_close(conf);
        if (!rc && path != cfg->config_path) rc = replace_string(&cfg->config_path, path);
    }
    if (argv && !rc) {
        if (ro || rw) cfg->default_read_only = ro != NULL;
        for (size_t i = 0; !rc && i < count; ++i)
            rc = apply_option(&options[i], NULL);
    }
done:
    if (argv) flag_free();
    return rc;
}

int n2t_server_config_load_lua(n2t_server_config *cfg, const char *path)
{
    if (!cfg || !path) return -EINVAL;
    return configure(cfg, path, 0, NULL);
}

int n2t_server_config_parse_args(n2t_server_config *cfg, int argc, char **argv)
{
    if (!cfg || argc < 1 || !argv) return -EINVAL;
    return configure(cfg, NULL, argc, argv);
}
