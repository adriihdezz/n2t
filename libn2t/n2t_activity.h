#ifndef N2T_ACTIVITY_H
#define N2T_ACTIVITY_H

#include <stdbool.h>

/* The producer publishes one byte. Desktop watchers also get the launch UUID. */
#define N2T_ACTIVITY_TOPIC "term.activity"
/* The focused desktop manager echoes the launch UUID and state it saw. */
#define N2T_ACTIVITY_ACK "term.activity.ack"
typedef enum {
    N2T_ACTIVITY_IDLE,
    N2T_ACTIVITY_WORKING,
    N2T_ACTIVITY_ATTENTION,
    N2T_ACTIVITY_DONE,
    N2T_ACTIVITY_ERROR
} n2t_activity;

static inline bool n2t_needs_attention(n2t_activity state)
{
    return state == N2T_ACTIVITY_ATTENTION || state == N2T_ACTIVITY_DONE ||
           state == N2T_ACTIVITY_ERROR;
}

#endif
