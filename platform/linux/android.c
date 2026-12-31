#include "n2t_platform.h"
#include "platform_internal.h"

#ifdef __ANDROID__
#include "n2t_tmp_internal.h"

#include <errno.h>
#include <string.h>
#include <unistd.h>

const char *n2t_socket_fallback_dir(char *prefix_tmp)
{
    const char *tmp = getenv("TMPDIR");
    return tmp && *tmp == '/' ? tmp : n2t_prefix_tmp_dir(prefix_tmp);
}

int n2t_plat_resolve_ssh(char *path, size_t cap)
{
    if (!path || !cap)
        return -EINVAL;
    const char *env = getenv("PATH");
    if (!env) env = "/bin:/usr/bin";
    for (const char *p = env;; ) {
        const char *sep = strchr(p, ':');
        size_t len = sep ? (size_t)(sep - p) : strlen(p);
        const char *dir = len ? p : ".";
        size_t dlen = len ? len : 1;
        if (dlen + sizeof "/ssh" <= cap) {
            memcpy(path, dir, dlen);
            memcpy(path + dlen, "/ssh", sizeof "/ssh");
            struct stat st;
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, X_OK) == 0)
                return 0;
        }
        if (!sep) return -ENOENT;
        p = sep + 1;
    }
}
#endif
