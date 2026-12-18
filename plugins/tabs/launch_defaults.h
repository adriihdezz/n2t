#ifndef N2T_LAUNCH_DEFAULTS_H
#define N2T_LAUNCH_DEFAULTS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t launch_timeout(void)
{
    const char *s = getenv("N2T_LAUNCH_TIMEOUT");
    if (!s || !*s || s[strspn(s, "0123456789")]) return 30;
    unsigned long long seconds = strtoull(s, NULL, 10);
    return seconds <= UINT32_MAX ? (uint32_t)seconds : 30;
}

static inline bool launch_persistent(const char *program, bool fallback)
{
    const char *value = getenv("N2T_REMOTE_PERSISTENT");
    if (!value || !*value) {
        char key[sizeof "N2T_PERSISTENT_" + 63];
        if (snprintf(key, sizeof key, "N2T_PERSISTENT_%s", program) >= (int)sizeof key)
            return fallback;
        value = getenv(key);
    }
    return value ? !strcmp(value, "1") : fallback;
}

#endif
