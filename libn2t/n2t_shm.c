#define _GNU_SOURCE
#include "n2t_shm.h"
#include "n2t_platform.h"
#include "platform_internal.h"

#include <errno.h>
#include <sys/mman.h>
#include <unistd.h>

int n2t_shm_seal_shrink(int fd)
{
    return n2t_plat_prevent_buffer_shrink(fd);
}

int n2t_shm_attach(int fd, size_t size, int writable, n2t_shm *out)
{
    return n2t_plat_map_shared_buffer(fd, size, writable, out);
}

int n2t_shm_create(size_t size, n2t_shm *out)
{
    if (!out)
        return -EINVAL;
    int rc = n2t_check_buffer_size(size);
    if (rc < 0)
        return rc;
    int fd = n2t_plat_open_shared_buffer();
    if (fd < 0)
        return -errno;
    do {
        rc = ftruncate(fd, (off_t)size);
    } while (rc < 0 && errno == EINTR);
    if (rc < 0) {
        rc = -errno;
    } else {
        (void)n2t_shm_seal_shrink(fd);
        rc = n2t_shm_attach(fd, size, 1, out);
    }
    if (rc < 0)
        close(fd);
    return rc;
}

void n2t_shm_destroy(n2t_shm *shm)
{
    if (!shm)
        return;
    if (shm->size) {
        munmap(shm->data, shm->size);
        close(shm->fd);
    }
    *shm = (n2t_shm){ .fd = -1 };
}

int n2t_shm_snapshot_fd(size_t size)
{
    return n2t_plat_create_snapshot(size);
}

int n2t_shm_publish(int fd)
{
    return n2t_plat_seal_snapshot(fd);
}

int n2t_shm_check_snapshot(int fd, size_t size)
{
    return n2t_plat_is_sealed_snapshot(fd, size);
}
