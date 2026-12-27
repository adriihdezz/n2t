#ifndef N2T_PTY_H
#define N2T_PTY_H
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    int master_fd;
    pid_t pid; /* zero once reaped */
    int status;
    bool reaped;
} n2t_pty;

/* Negative errno on failure. Plain spawn inherits N2T_SURFACE_ID or uses 0. */
int n2t_pty_spawn(const char *cwd, const char *shell, char *const argv[],
                  uint16_t cols, uint16_t rows, n2t_pty *out);
int n2t_pty_spawn_surface(const char *cwd, const char *shell, char *const argv[],
                          uint16_t cols, uint16_t rows, uint16_t cw, uint16_t ch,
                          uint32_t surface, n2t_pty *out);
int n2t_pty_resize(n2t_pty *p, uint16_t cols, uint16_t rows, uint16_t cw, uint16_t ch);
ssize_t n2t_pty_read(n2t_pty *p, void *data, size_t len);
ssize_t n2t_pty_write(n2t_pty *p, const void *data, size_t len);
bool n2t_pty_status(n2t_pty *p, uint8_t *exit_code, uint8_t *signal);
bool n2t_pty_alive(n2t_pty *p);
void n2t_pty_close(n2t_pty *p);
#endif
