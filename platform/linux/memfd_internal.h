#ifndef N2T_MEMFD_INTERNAL_H
#define N2T_MEMFD_INTERNAL_H

#include <errno.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifdef MFD_CLOEXEC
static inline int n2t_memfd_create(const char *name, unsigned int flags)
{
#if defined(__ANDROID__) && (!defined(__ANDROID_API__) || __ANDROID_API__ < 30)
#ifdef SYS_memfd_create
    return (int)syscall(SYS_memfd_create, name, flags);
#else
    (void)name;
    (void)flags;
    errno = ENOSYS;
    return -1;
#endif
#else
    return memfd_create(name, flags);
#endif
}
#endif

#endif
