#ifndef N2T_STAT_INTERNAL_H
#define N2T_STAT_INTERNAL_H

#include "n2t_platform.h"
#include "platform_internal.h"

static inline bool n2t_timespec_equal(struct timespec a, struct timespec b)
{
    return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}

static inline bool n2t_stat_unchanged(const struct stat *a, const struct stat *b)
{
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino && a->st_size == b->st_size &&
           n2t_timespec_equal(n2t_plat_file_mtime(a), n2t_plat_file_mtime(b));
}

#endif
