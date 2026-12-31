#define _GNU_SOURCE
#include "n2t_platform.h"
#include "platform_internal.h"

#ifdef __linux__
#include "memfd_internal.h"
#include <sys/stat.h>

#ifdef N2T_HAVE_MEMFD
int n2t_plat_open_temporary_buffer(const char *name)
{
    return n2t_memfd_create(name, MFD_CLOEXEC);
}

int n2t_plat_open_shared_buffer(void)
{
#ifdef MFD_ALLOW_SEALING
    int memfd = n2t_memfd_create("n2t-shm", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (memfd >= 0 || (errno != ENOSYS && errno != EINVAL &&
                       errno != EPERM && errno != EACCES))
        return memfd;
#endif
    return n2t_open_shared_fallback();
}
#endif

#ifdef N2T_HAVE_SHRINK_SEAL
int n2t_plat_prevent_buffer_shrink(int fd)
{
    int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0)
        return errno == EINVAL ? -ENOTSUP : -errno;
    if (!(seals & F_SEAL_SHRINK) && fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK) < 0)
        return -errno;
    return 0;
}
#endif

#ifdef N2T_SNAPSHOT_SEALS
int n2t_plat_create_snapshot(size_t size)
{
    int rc = n2t_check_buffer_size(size);
    if (rc) return rc;
    int fd = n2t_memfd_create("n2t-replay", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -errno;
    if (!ftruncate(fd, (off_t)size)) return fd;
    rc = -errno;
    close(fd);
    return rc;
}

int n2t_plat_seal_snapshot(int fd)
{
    return fcntl(fd, F_ADD_SEALS, N2T_SNAPSHOT_SEALS) < 0 ? -errno : 0;
}

int n2t_plat_is_sealed_snapshot(int fd, size_t size)
{
    int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0) return -errno;
    if ((seals & N2T_SNAPSHOT_SEALS) != N2T_SNAPSHOT_SEALS) return -EPERM;
    struct stat st;
    if (fstat(fd, &st)) return -errno;
    return S_ISREG(st.st_mode) && st.st_size == (off_t)size ? 0 : -EINVAL;
}
#endif
#endif
