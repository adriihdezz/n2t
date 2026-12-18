#ifndef N2T_TERM_OUTPUT_H
#define N2T_TERM_OUTPUT_H
#include "n2t_client.h"
#include "term_input.h"

typedef struct {
    n2t_draw_builder draw;
    int64_t deadline, sync_deadline, blink_deadline;
    bool dirty, force;
} n2t_term_frame;

int n2t_term_submit_frame(n2t_client *client, uint32_t surface, n2t_term *t,
                          n2t_term_frame *f, int64_t now, bool retry, bool final);

/* A title replaces the previous one. While the transport is backed up,
 * leave the latest value in the VT and retry after the queue drains.
 * On exit include it in the final flush even if older data is pending. */
static inline int n2t_term_queue_title(n2t_client *client, uint32_t surface,
                                       const char *title, bool *pending, bool final)
{
    if (!*pending || (!final && n2t_client_want_write(client))) return 0;
    int rc = n2t_client_surface_title(client, surface, title);
    if (!rc) *pending = false;
    return rc;
}
#endif
