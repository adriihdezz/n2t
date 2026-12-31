#ifndef N2T_SHM_H
#define N2T_SHM_H

#include <stddef.h>

typedef struct n2t_shm {
    int fd;
    void *data;
    size_t size;
} n2t_shm;

/* Return 0 or negative errno. Use an unused output object. Attach sets
 * FD_CLOEXEC and takes ownership of fd on success only. Destroy releases
 * both mapping and fd. */
int n2t_shm_create(size_t size, n2t_shm *out);
int n2t_shm_attach(int fd, size_t size, int writable, n2t_shm *out);
void n2t_shm_destroy(n2t_shm *shm);

/* Create attempts this automatically. For untrusted fds require success
 * BEFORE attach so the size check cannot race a later truncation.
 * POSIX shm may lack sealing and requires a trusted peer. */
int n2t_shm_seal_shrink(int fd);

/* Fresh zero-filled fd for pwrite, then seal before sending. */
int n2t_shm_snapshot_fd(size_t size);
int n2t_shm_publish(int fd);
int n2t_shm_check_snapshot(int fd, size_t size);

#endif
