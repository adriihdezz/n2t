#ifndef N2T_GUI_UPLOAD_H
#define N2T_GUI_UPLOAD_H

#include "n2t_transport.h"
#include <SDL3/SDL.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>

enum { UPLOAD_MAX = 25 * 1024 * 1024 };

typedef struct {
    n2t_transport *ssh;
    char directory[sizeof "/tmp/n2t.XXXXXXXXXX"];
    unsigned serial;
    char name[256];
    Uint8 *data;
    size_t size, sent, received;
    Uint64 deadline;
    bool target_lost;
    SDL_Scancode consumed;
    SDL_Keycode pending_text;
} gui_upload;

/* One private directory per viewer. The command never contains user data.
 * Wait for a receipt before sending another header or the empty quit line. */
static const char upload_command[] =
    "sh -c 'set -eC; umask 077; d=$(mktemp -d /tmp/n2t.XXXXXXXXXX); "
    "cleanup() { rm -rf -- \"$d\"; }; trap cleanup 0; trap \"exit 1\" HUP INT TERM; "
    "chmod 700 \"$d\"; "
    "while read -r size name && [ -n \"$size\" ]; do "
    "f=$d/$name; head -c \"$size\" > \"$f\"; "
    "[ \"$(wc -c < \"$f\")\" -eq \"$size\" ] || exit 1; "
    "printf \"%s\\n\" \"$d\"; done'";

static bool shell_quote(char *dst, size_t cap, const char *src)
{
    if (cap < 3) return false;
    *dst++ = '\'';
    cap -= 3;
    for (; *src; ++src) {
        size_t n = *src == '\'' ? 4 : 1;
        if (n > cap) return false;
        memcpy(dst, n == 4 ? "'\\''" : src, n);
        dst += n;
        cap -= n;
    }
    *dst++ = '\'';
    *dst = 0;
    return true;
}

static void upload_name(gui_upload *u, const char *base)
{
    int prefix = snprintf(u->name, sizeof u->name, "%u-", ++u->serial);
    char *p = u->name + prefix;
    SDL_strlcpy(p, base, sizeof u->name - prefix);
    for (; *p; ++p)
        if (!SDL_isalnum((unsigned char)*p) && !strchr("._-", *p)) *p = '_';
}

static void upload_close(gui_upload *u)
{
    if (!u->ssh) return;
    if (!u->deadline && n2t_transport_write(u->ssh, "\n", 1) == 1) {
        struct pollfd fd = {n2t_transport_get_fd(u->ssh), POLLIN, 0};
        poll(&fd, 1, 500);
    }
    n2t_transport_destroy(u->ssh);
    u->ssh = NULL;
}

static bool upload_start(gui_upload *u, const char *host)
{
    if (!u->ssh) u->ssh = n2t_transport_ssh_spawn(host, upload_command);
    if (!u->ssh) return false;
    char header[288];
    int n = snprintf(header, sizeof header, "%zu %s\n", u->size, u->name);
    u->sent = u->received = 0;
    u->deadline = SDL_GetTicks() + 30000;
    return n2t_transport_write(u->ssh, header, n) == n;
}

/* Nonblocking SSH pipes. Never type arbitrary stdout into the terminal. */
static int upload_step(gui_upload *u)
{
    if (SDL_GetTicks() >= u->deadline) return -ETIMEDOUT;
    if (u->sent < u->size) {
        ssize_t n = n2t_transport_write(u->ssh, u->data + u->sent, u->size - u->sent);
        if (n == -EAGAIN) return 0;
        if (n <= 0) return -EIO;
        u->sent += n;
        u->deadline = SDL_GetTicks() + 30000;
        return 0;
    }
    ssize_t n = n2t_transport_read(u->ssh, u->directory + u->received, sizeof u->directory - u->received);
    if (n == -EAGAIN) return 0;
    if (n <= 0) return -EIO;
    u->received += n;
    if (u->received < sizeof u->directory) return 0;
    if (memcmp(u->directory, "/tmp/n2t.", 9) || u->directory[u->received - 1] != '\n') return -EPROTO;
    for (size_t i = 9; i < u->received - 1; ++i)
        if (!SDL_isalnum((unsigned char)u->directory[i])) return -EPROTO;
    u->directory[u->received - 1] = 0;
    return 1;
}
#endif
