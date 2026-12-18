#ifndef N2T_PUBSUB_H
#define N2T_PUBSUB_H

#include <stddef.h>
#include <stdint.h>

#define N2T_PUBSUB_MAX_TOPIC_LEN 256u
#define N2T_PUBSUB_MAX_SUBSCRIPTIONS 128u /* per client */

/* One broker per session. Topics are counted bytes, copied on subscribe.
 * A trailing .* matches one nonempty component only after a nonempty
 * prefix. Standalone .* is literal.
 * Status functions return 0 or negative errno. */
typedef struct n2t_pubsub {
    struct n2t_subscription *head;
} n2t_pubsub;

void n2t_pubsub_init(n2t_pubsub *ps);
void n2t_pubsub_free(n2t_pubsub *ps);
int n2t_pubsub_subscribe(n2t_pubsub *ps, uint32_t client_id,
                         const char *topic, size_t topic_len);
int n2t_pubsub_unsubscribe(n2t_pubsub *ps, uint32_t client_id,
                           const char *topic, size_t topic_len);
void n2t_pubsub_remove_client(n2t_pubsub *ps, uint32_t client_id);

/* Each matching subscriber appears once. On -ENOBUFS the first cap IDs
 * are written and out_count reports the full required capacity. */
int n2t_pubsub_collect_recipients(const n2t_pubsub *ps, const char *topic,
                                  size_t topic_len, uint32_t sender_client_id,
                                  int include_sender, uint32_t *out_ids,
                                  size_t cap, size_t *out_count);

#endif
