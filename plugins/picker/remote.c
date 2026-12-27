#define _GNU_SOURCE
#include "remote.h"
#include "n2t_fd_internal.h"
#include "n2t_io_internal.h"
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

static void offline(picker_search *s, picker_host *h)
{
    size_t len = strlen(s->offline);
    snprintf(s->offline + len, sizeof s->offline - len, "%s[%s]", len ? " " : "Offline ", h->name);
}

static pid_t lookup(picker_host *h, const char *cli)
{
    if (!h->rows) return -1;
    int fd = fileno(h->rows);
    if (ftruncate(fd, 0) || lseek(fd, 0, SEEK_SET) < 0) return -1;
    pid_t pid = fork();
    if (!pid) {
        int null = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (setpgid(0, 0) || null < 0 || dup2(null, 0) < 0 || dup2(fd, 1) < 0 || dup2(null, 2) < 0)
            _exit(1);
        execlp(cli, cli, "_picker_list", h->name, (char *)NULL);
        _exit(1);
    }
    if (pid > 0) setpgid(pid, pid);
    return pid;
}

/* Stay outside Landlock. The picker can only repeat the original host list. */
static void searches(picker_search *s, int control, const char *cli)
{
    struct pollfd poller = {control, POLLIN, 0};
    for (;;) {
        int64_t end = deadline(5000);
        pid_t jobs[PICKER_HOST_LIMIT];
        for (size_t i = 0; i < s->count; i++) jobs[i] = lookup(s->hosts + i, cli);
        size_t pending = s->count;
        bool closed = false;
        while (!closed) {
            int rc = poll(&poller, 1, pending ? 30 : -1);
            if (rc < 0 && errno == EINTR) continue;
            if (rc) break;
            for (size_t i = 0; i < s->count; i++) {
                if (!jobs[i]) continue;
                int status;
                pid_t pid = jobs[i] < 0 ? -1 : waitpid(jobs[i], &status, WNOHANG);
                if (!pid) {
                    if (!remaining(end)) kill(-jobs[i], SIGKILL);
                    continue;
                }
                if (jobs[i] > 0 && pid < 0 && errno == EINTR) continue;
                jobs[i] = 0;
                --pending;
                int8_t result = i + 1;
                if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status)) result = -result;
                if (send(control, &result, 1, N2T_SEND_FLAGS) != 1) closed = true;
            }
        }
        for (size_t i = 0; i < s->count; i++) {
            if (jobs[i] <= 0) continue;
            kill(-jobs[i], SIGKILL);
            while (waitpid(jobs[i], NULL, 0) < 0 && errno == EINTR) {}
        }
        char command;
        if (closed || read(control, &command, 1) != 1 || send(control, "", 1, N2T_SEND_FLAGS) != 1)
            _exit(0);
    }
}

void picker_search_start(picker_search *s)
{
    const char *hosts = getenv("N2T_PICKER_HOSTS"), *cli = getenv("N2T_CLI");
    if (!hosts || !*hosts) return;
    if (!cli || !*cli) cli = "n2t";
    char *rest = s->names = strdup(hosts);
    while (rest && s->count < PICKER_HOST_LIMIT) {
        char *host = strsep(&rest, ",");
        if (!*host) continue;
        picker_host *h = s->hosts + s->count++;
        h->name = host;
        int fd = n2t_tmpfd("picker");
        if (fd >= 0 && !(h->rows = fdopen(fd, "r+"))) close(fd);
    }
    if (!s->count) return;
    int pair[2];
    if (!n2t_socketpair(SOCK_STREAM, pair, false)) {
        s->pid = fork();
        if (!s->pid) {
            close(pair[0]);
            searches(s, pair[1], cli);
        }
        close(pair[1]);
        if (s->pid > 0) {
            s->control = pair[0];
            s->pending = s->count;
            return;
        }
        close(pair[0]);
    }
    for (size_t i = 0; i < s->count; i++) offline(s, s->hosts + i);
}

void picker_search_refresh(picker_search *s)
{
    if (s->pid <= 0) return;
    s->offline[0] = 0;
    for (size_t i = 0; i < s->count; i++) s->hosts[i].ready = false;
    ssize_t n;
    do {
        n = send(s->control, "R", 1, N2T_SEND_FLAGS);
    } while (n < 0 && errno == EINTR);
    if (n == 1) {
        ++s->resets;
        s->pending = s->count;
    } else {
        s->pending = 0;
        for (size_t i = 0; i < s->count; i++) offline(s, s->hosts + i);
    }
}

int picker_search_step(picker_search *s, picker_ui *p, bool restore)
{
    if (restore) {
        for (size_t i = 0; i < s->count; i++) {
            picker_host *h = s->hosts + i;
            if (!h->ready) continue;
            rewind(h->rows);
            int rc = picker_merge(p, h->rows);
            if (rc) return rc;
        }
    }
    while (s->pending) {
        int8_t result;
        ssize_t n = recv(s->control, &result, 1, MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
        if (n != 1) {
            s->pending = 0;
            p->message = "Remote search unavailable";
            p->changed = true;
            break;
        }
        /* A zero separates batches. Discard replies already queued when F5 was pressed. */
        if (s->resets) {
            if (!result) --s->resets;
            continue;
        }
        if (!result || (size_t)abs(result) > s->count) return -EPROTO;
        picker_host *h = s->hosts + abs(result) - 1;
        --s->pending;
        if (result < 0) {
            offline(s, h);
            p->changed = true;
            continue;
        }
        h->ready = true;
        rewind(h->rows);
        int rc = picker_merge(p, h->rows);
        if (rc) return rc;
    }
    return 0;
}

void picker_search_close(picker_search *s)
{
    if (s->pid > 0) {
        close(s->control);
        while (waitpid(s->pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    for (size_t i = 0; i < s->count; ++i)
        if (s->hosts[i].rows) fclose(s->hosts[i].rows);
    free(s->names);
}
