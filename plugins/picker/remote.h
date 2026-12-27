#ifndef PICKER_REMOTE_H
#define PICKER_REMOTE_H

#include "picker_ui.h"
#include <sys/types.h>

enum { PICKER_HOST_LIMIT = 32 };

typedef struct {
    const char *name;
    bool ready;
    FILE *rows;
} picker_host;

typedef struct {
    char *names;
    picker_host hosts[PICKER_HOST_LIMIT];
    size_t count, pending, resets;
    pid_t pid;
    int control;
    char offline[512];
} picker_search;

void picker_search_start(picker_search *s);
void picker_search_refresh(picker_search *s);
int picker_search_step(picker_search *s, picker_ui *p, bool restore);
void picker_search_close(picker_search *s);

#endif
