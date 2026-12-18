#include "n2t_pubsub.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* Keep each client's subscriptions contiguous for allocation-free fan-out. */
typedef struct n2t_subscription {
    struct n2t_subscription *next;
    uint32_t client_id;
    size_t len;
    char topic[];
} subscription;

void n2t_pubsub_init(n2t_pubsub *ps)
{
    ps->head = NULL;
}

static void drop(subscription **link)
{
    subscription *old = *link;
    *link = old->next;
    free(old);
}

void n2t_pubsub_free(n2t_pubsub *ps)
{
    while (ps->head)
        drop(&ps->head);
}

static subscription **client_group(n2t_pubsub *ps, uint32_t id)
{
    subscription **link = &ps->head;
    while (*link && (*link)->client_id != id)
        link = &(*link)->next;
    return link;
}

static int check_topic(const char *topic, size_t len)
{
    if (!topic || !len)
        return -EINVAL;
    return len > N2T_PUBSUB_MAX_TOPIC_LEN ? -EMSGSIZE : 0;
}

static int equal(const subscription *s, const char *topic, size_t len)
{
    return s->len == len && !memcmp(s->topic, topic, len);
}

int n2t_pubsub_subscribe(n2t_pubsub *ps, uint32_t id, const char *topic, size_t len)
{
    int err = check_topic(topic, len);
    if (err)
        return err;

    subscription **link = client_group(ps, id);
    size_t count = 0;
    while (*link && (*link)->client_id == id) {
        if (equal(*link, topic, len))
            return 0;
        ++count;
        link = &(*link)->next;
    }
    if (count >= N2T_PUBSUB_MAX_SUBSCRIPTIONS)
        return -ENOSPC;

    subscription *s = malloc(sizeof(*s) + len);
    if (!s)
        return -ENOMEM;
    s->client_id = id;
    s->len = len;
    memcpy(s->topic, topic, len);
    s->next = *link;
    *link = s;
    return 0;
}

int n2t_pubsub_unsubscribe(n2t_pubsub *ps, uint32_t id, const char *topic, size_t len)
{
    int err = check_topic(topic, len);
    if (err)
        return err;

    subscription **link = client_group(ps, id);
    while (*link && (*link)->client_id == id) {
        if (equal(*link, topic, len)) {
            drop(link);
            break;
        }
        link = &(*link)->next;
    }
    return 0;
}

void n2t_pubsub_remove_client(n2t_pubsub *ps, uint32_t id)
{
    subscription **link = client_group(ps, id);
    while (*link && (*link)->client_id == id)
        drop(link);
}

static int matches(const subscription *s, const char *topic, size_t len)
{
    if (s->len < 3 || memcmp(s->topic + s->len - 2, ".*", 2))
        return equal(s, topic, len);

    size_t prefix = s->len - 1; /* includes the dot */
    return len > prefix && !memcmp(s->topic, topic, prefix) &&
           !memchr(topic + prefix, '.', len - prefix);
}

int n2t_pubsub_collect_recipients(const n2t_pubsub *ps, const char *topic,
                                  size_t len, uint32_t sender, int include_sender,
                                  uint32_t *out_ids, size_t cap, size_t *out_count)
{
    if (!out_count || (cap && !out_ids))
        return -EINVAL;
    *out_count = 0;
    int err = check_topic(topic, len);
    if (err)
        return err;

    const subscription *s = ps->head;
    while (s) {
        uint32_t id = s->client_id;
        int found = 0;
        do {
            found = found || matches(s, topic, len);
            s = s->next;
        } while (s && s->client_id == id);
        if (found && (include_sender || id != sender)) {
            if (*out_count < cap)
                out_ids[*out_count] = id;
            ++*out_count;
        }
    }
    return *out_count > cap ? -ENOBUFS : 0;
}
