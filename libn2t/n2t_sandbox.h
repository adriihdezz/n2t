#ifndef N2T_SANDBOX_H
#define N2T_SANDBOX_H

#include "n2t_platform.h"

static inline int n2t_sandbox_apply(int file, bool prompt)
{
    return n2t_plat_restrict_helper_access(file, prompt);
}

/* Stack a final policy once the user has selected a readable file. */
static inline int n2t_sandbox_prompt(void)
{
    return n2t_sandbox_apply(-1, true);
}

static inline int n2t_sandbox_readonly_fd(int file)
{
    return n2t_sandbox_apply(file, false);
}

static inline int n2t_sandbox_no_fs(void)
{
    return n2t_sandbox_readonly_fd(-1);
}

#endif
