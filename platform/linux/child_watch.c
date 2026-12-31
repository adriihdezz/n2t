#define _GNU_SOURCE
#include "platform_internal.h"

#include <unistd.h>

#ifdef N2T_HAVE_CHILD_WATCH
int n2t_open_child_watch(int child)
{
    return syscall(SYS_pidfd_open, child, 0);
}

int n2t_signal_child_watch(int fd, int sig)
{
    return syscall(SYS_pidfd_send_signal, fd, sig, NULL, 0);
}
#endif
