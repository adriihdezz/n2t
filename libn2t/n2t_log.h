#ifndef N2T_LOG_H
#define N2T_LOG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum n2t_log_level {
    N2T_LOG_INFO,
    N2T_LOG_WARN,
    N2T_LOG_ERROR
} n2t_log_level;

/* Initialize at startup before installing handlers or starting threads.
 * n2t_log_crash_init() configures the alternate signal stack for the calling thread only.
 * Both initializers return 0 on success and -1 on failure. */
int n2t_log_init(const char *component);
int n2t_log_crash_init(void);
const char *n2t_log_path(void); /* Active file, or NULL when disabled. */
/* After fork() in a multithreaded process, the child must not log before exec(). */
void n2t_log_msg(n2t_log_level level, const char *fmt, ...);
void n2t_log_write_raw(const char *component, const char *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
