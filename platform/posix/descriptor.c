#define _GNU_SOURCE
#include "n2t_platform.h"
#include "platform_internal.h"
#include "n2t_fd_internal.h"

int n2t_plat_open_pipe(int pair[2], bool nonblock)
{
#ifdef N2T_HAVE_PIPE2_ACCEPT4
    return pipe2(pair, O_CLOEXEC | (nonblock ? O_NONBLOCK : 0));
#else
    return pipe(pair) < 0 ? -1 : n2t_configure_pair(pair, nonblock);
#endif
}

int n2t_plat_accept_connection(int listener, bool nonblock)
{
#if defined(N2T_HAVE_PIPE2_ACCEPT4) && defined(SOCK_CLOEXEC) && defined(SOCK_NONBLOCK)
    return accept4(listener, NULL, NULL, SOCK_CLOEXEC | (nonblock ? SOCK_NONBLOCK : 0));
#else
    return n2t_configure_socket(accept(listener, NULL, NULL), nonblock);
#endif
}
