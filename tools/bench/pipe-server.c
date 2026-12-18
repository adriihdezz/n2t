/* Benchmark-only entry point for preconnected stdio peers. */
#include "n2t_server.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

static n2t_server *server;

static void stop(int sig)
{
    (void)sig;
    n2t_server_stop(server);
}

int main(int argc, char **argv)
{
    n2t_server_config cfg = {0};
    if (argc < 5 || argc % 2 == 0 || n2t_server_config_defaults(&cfg))
        return 1;
    server = n2t_server_create(&cfg);
    n2t_server_config_free(&cfg);
    if (!server || signal(SIGPIPE, SIG_IGN) == SIG_ERR || signal(SIGTERM, stop) == SIG_ERR)
        return 1;
    for (int i = 1; i < argc; i += 2) {
        n2t_transport *t = n2t_transport_stdio_open(atoi(argv[i]), atoi(argv[i + 1]));
        if (!t || n2t_server_add_client(server, t, N2T_CONN_RAW))
            return 1;
    }
    puts("ready");
    fflush(stdout);
    int rc = n2t_server_run(server);
    signal(SIGTERM, SIG_IGN);
    n2t_server_destroy(server);
    return rc != 0;
}
