#ifndef N2T_TMP_INTERNAL_H
#define N2T_TMP_INTERNAL_H

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

static inline const char *n2t_prefix_tmp_dir(char prefix_tmp[PATH_MAX])
{
    const char *prefix = getenv("PREFIX");
    if (prefix && *prefix == '/') {
        int n = snprintf(prefix_tmp, PATH_MAX, "%s/tmp", prefix);
        struct stat st;
        if (n > 0 && n < PATH_MAX && !stat(prefix_tmp, &st) && S_ISDIR(st.st_mode))
            return prefix_tmp;
    }
    return NULL;
}

static inline const char *n2t_tmp_dir(char prefix_tmp[PATH_MAX])
{
    const char *tmp = getenv("TMPDIR");
    if (tmp && *tmp == '/')
        return tmp;
    tmp = n2t_prefix_tmp_dir(prefix_tmp);
    return tmp ? tmp : "/tmp";
}

#endif
