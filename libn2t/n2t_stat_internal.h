#ifndef N2T_STAT_INTERNAL_H
#define N2T_STAT_INTERNAL_H

#include <sys/stat.h>

#ifdef __APPLE__
#define st_mtim st_mtimespec
#define st_ctim st_ctimespec
#endif

#endif
