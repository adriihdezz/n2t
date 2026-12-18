#ifndef N2T_PASTE_H
#define N2T_PASTE_H

#include "n2t_management_internal.h"

/* A committed paste must fit one length-prefixed TEXT_INPUT. */
#define N2T_PASTE_MAX (N2T_MAX_PAYLOAD_LEN - 4u)

static inline bool n2t_paste_valid(const char *text, size_t len)
{
    return text && len && len <= N2T_PASTE_MAX && n2t_valid_text((n2t_string){text, len});
}

#endif
