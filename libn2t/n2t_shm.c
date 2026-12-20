#define _GNU_SOURCE
#include "n2t_shm.h"
#include "n2t_fd_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int check_size(size_t size)
{
    if (!size)
        return -EINVAL;
    if ((off_t)size < 0 || (size_t)(off_t)size != size)
        return -EOVERFLOW;
    return 0;
}

static int anonymous_fd(void)
{
#if defined(__linux__) && defined(MFD_ALLOW_SEALING)
    int memfd = n2t_memfd_create("n2t-shm", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (memfd >= 0 || (errno != ENOSYS && errno != EINVAL &&
                       errno != EPERM && errno != EACCES))
        return memfd;
#endif
#ifdef __APPLE__
    /* The scene reads damage with pread, which needs a regular file on Darwin. */
    return n2t_tmpfd("n2t-shm");
#elif defined(__ANDROID__)
    FILE *file = tmpfile();
    if (!file)
        return -1;
    int fd = fcntl(fileno(file), F_DUPFD_CLOEXEC, 3);
    int saved = errno;
    fclose(file);
    errno = saved;
    return fd;
#else
    /* O_EXCL handles concurrent creators, including threads in this process. */
    for (unsigned i = 0; i < 128; ++i) {
        char name[25];
        snprintf(name, sizeof name, "/n2t-%u-%u", (unsigned)getpid(), i);
        int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
        if (fd < 0) {
            if (errno == EEXIST)
                continue;
            return -1;
        }
        if (shm_unlink(name) == 0)
            return fd;
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    errno = EEXIST;
    return -1;
#endif
}

int n2t_shm_seal_shrink(int fd)
{
#if defined(__linux__) && defined(F_SEAL_SHRINK)
    int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0)
        return errno == EINVAL ? -ENOTSUP : -errno;
    if (!(seals & F_SEAL_SHRINK) && fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK) < 0)
        return -errno;
    return 0;
#else
    (void)fd;
    return -ENOTSUP;
#endif
}

int n2t_shm_attach(int fd, size_t size, int writable, n2t_shm *out)
{
    if (!out)
        return -EINVAL;
    int rc = check_size(size);
    if (rc < 0)
        return rc;
    struct stat st;
    if (fstat(fd, &st) < 0)
        return -errno;
    if (!S_ISREG(st.st_mode) || st.st_size < (off_t)size)
        return -EINVAL;
    int prot = PROT_READ | (writable ? PROT_WRITE : 0);
    void *data = mmap(NULL, size, prot, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED)
        return -errno;
    int flags = fcntl(fd, F_GETFD);
    if (flags < 0 || (!(flags & FD_CLOEXEC) &&
                      fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0)) {
        rc = -errno;
        munmap(data, size);
        return rc;
    }
    *out = (n2t_shm){ .fd = fd, .data = data, .size = size };
    return 0;
}

int n2t_shm_create(size_t size, n2t_shm *out)
{
    if (!out)
        return -EINVAL;
    int rc = check_size(size);
    if (rc < 0)
        return rc;
    int fd = anonymous_fd();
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

#if defined(__linux__) && defined(MFD_ALLOW_SEALING) && defined(F_SEAL_WRITE)
#define SNAPSHOT_SEALS (F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW)
#endif

int n2t_shm_snapshot_fd(size_t size)
{
#ifdef SNAPSHOT_SEALS
    int rc = check_size(size);
    if (rc) return rc;
    int fd = n2t_memfd_create("n2t-replay", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -errno;
    if (!ftruncate(fd, (off_t)size)) return fd;
    rc = -errno;
    close(fd);
    return rc;
#else
    (void)size;
    return -ENOTSUP;
#endif
}

int n2t_shm_publish(int fd)
{
#ifdef SNAPSHOT_SEALS
    return fcntl(fd, F_ADD_SEALS, SNAPSHOT_SEALS) < 0 ? -errno : 0;
#else
    (void)fd;
    return -ENOTSUP;
#endif
}

int n2t_shm_check_snapshot(int fd, size_t size)
{
#ifdef SNAPSHOT_SEALS
    int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0) return -errno;
    if ((seals & SNAPSHOT_SEALS) != SNAPSHOT_SEALS) return -EPERM;
    struct stat st;
    if (fstat(fd, &st)) return -errno;
    return S_ISREG(st.st_mode) && st.st_size == (off_t)size ? 0 : -EINVAL;
#else
    (void)fd;
    (void)size;
    return -ENOTSUP;
#endif
}
