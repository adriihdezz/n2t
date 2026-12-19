#include "n2t_server.h"
#include "n2t_log.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

static n2t_server *server;

static void stop_server(int sig)
{
    (void)sig;
    n2t_server_stop(server);
}

int n2t_server_main(int argc, char **argv)
{
    n2t_server_config cfg = {0};
    int rc = n2t_server_config_defaults(&cfg);
    /* parse_args loads the detected or explicit Lua file before overrides. */
    if (!rc)
        rc = n2t_server_config_parse_args(&cfg, argc, argv);
    n2t_log_init("n2t-server");
    n2t_log_crash_init();
    if (!rc && !(server = n2t_server_create(&cfg)))
        rc = -errno;
    n2t_server_config_free(&cfg);
    struct sigaction action = {.sa_handler = stop_server};
    sigemptyset(&action.sa_mask);
    if (!rc && (signal(SIGPIPE, SIG_IGN) == SIG_ERR || sigaction(SIGTERM, &action, NULL) ||
                sigaction(SIGINT, &action, NULL)))
        rc = -errno;
    if (!rc)
        rc = n2t_server_listen(server);
    if (!rc)
        rc = n2t_server_run(server);
    signal(SIGTERM, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    n2t_server_destroy(server);
    if (rc) {
        n2t_log_msg(N2T_LOG_ERROR, "%s", strerror(-rc));
        fprintf(stderr, "n2t-server: %s\n", strerror(-rc));
    }
    return rc ? 1 : 0;
}
