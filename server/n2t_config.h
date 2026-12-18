#ifndef N2T_CONFIG_H
#define N2T_CONFIG_H

#include "n2t_proto.h"
#include <stdbool.h>

typedef struct n2t_server_config {
    char *unix_path;
    char *tcp_bind, *ws_bind;
    uint16_t tcp_port, ws_port;
    char *crypto_key_path, *psk_hex;
    bool default_read_only;
    enum n2t_resize_policy default_resize_policy;
    uint32_t max_clients, max_surfaces, max_payload_len;
    char *config_path;
    uint32_t max_sessions;
} n2t_server_config;

/* Initialize fresh storage once. All strings belong to cfg.
 * parse_args loads --config (or the detected config) before CLI overrides.
 * On negative errno, free cfg before retrying. */
int n2t_server_config_defaults(n2t_server_config *cfg);
int n2t_server_config_load_lua(n2t_server_config *cfg, const char *path);
int n2t_server_config_parse_args(n2t_server_config *cfg, int argc, char **argv);
void n2t_server_config_free(n2t_server_config *cfg);

#endif
