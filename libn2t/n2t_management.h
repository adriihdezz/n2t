#ifndef N2T_MANAGEMENT_H
#define N2T_MANAGEMENT_H

#include "n2t_proto.h"
#include <stdbool.h>

#define N2T_MANAGEMENT_CAPS                                                                        \
    (N2T_CAP_CATALOG | N2T_CAP_SESSION_LIST | N2T_CAP_SESSION_WATCH | N2T_CAP_SESSION_VIEW |       \
     N2T_CAP_SESSION_LAUNCH | N2T_CAP_SESSION_MANAGE | N2T_CAP_SESSION_HISTORY |                 \
     N2T_CAP_TERM_AUTOMATION)

enum { N2T_CAPTURE_LINES = 10000, N2T_CAPTURE_BYTES = 65536 };

typedef union {
    n2t_session_capture_reply session_capture_reply;
    n2t_catalog_reply catalog_reply;
    n2t_session_snapshot session_snapshot;
    n2t_session_view_reply session_view_reply;
    n2t_session_released session_released;
    n2t_session_result session_result;
    n2t_session_history_reply session_history_reply;
    n2t_mgmt_error mgmt_error;
    n2t_session_event session_event;
} n2t_management_reply;

#endif
