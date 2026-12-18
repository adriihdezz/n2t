#include "n2t_ring.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int n2t_buf_init(n2t_buf *b, size_t limit)
{
    if (!b) return -EINVAL;
    *b = (n2t_buf){ .limit = limit };
    return 0;
}

void n2t_buf_free(n2t_buf *b)
{
    if (!b) return;
    free(b->data);
    *b = (n2t_buf){0};
}

void n2t_buf_clear(n2t_buf *b)
{
    b->off = b->len = 0;
}

void n2t_buf_compact(n2t_buf *b)
{
    if (b->off) {
        memmove(b->data, b->data + b->off, b->len);
        b->off = 0;
    }
}

int n2t_buf_reserve(n2t_buf *b, size_t extra)
{
    if (!b) return -EINVAL;
    if (extra > b->limit - b->len) return -EMSGSIZE;
    size_t need = b->len + extra;
    if (need <= b->cap - b->off) return 0;
    if (need > b->cap) {
        size_t cap = b->cap;
        if (!cap) cap = b->limit < 256 ? b->limit : 256;
        while (cap < need)
            cap = cap > b->limit / 2 ? b->limit : cap * 2;
        uint8_t *p = realloc(b->data, cap);
        if (!p) return -ENOMEM;
        b->data = p;
        b->cap = cap;
    } else if (b->cap < b->limit && b->len > b->cap - b->cap / 8) {
        /* Short writes near capacity can otherwise move the entire backlog
         * on every refill. Buy some tail space if the limit permits. This
         * growth is optional, since compaction alone satisfies the request. */
        size_t extra_cap = b->cap / 4;
        if (extra_cap > b->limit - b->cap) extra_cap = b->limit - b->cap;
        uint8_t *p = realloc(b->data, b->cap + extra_cap);
        if (p) {
            b->data = p;
            b->cap += extra_cap;
            if (need <= b->cap - b->off) return 0;
        }
    }
    n2t_buf_compact(b);
    return 0;
}

int n2t_buf_write(n2t_buf *b, const void *src, size_t len)
{
    if (!src && len) return -EINVAL;
    int rc = n2t_buf_reserve(b, len);
    if (rc < 0) return rc;
    if (len) memcpy(b->data + b->off + b->len, src, len);
    b->len += len;
    return 0;
}

const uint8_t *n2t_buf_peek(const n2t_buf *b)
{
    return b->len ? b->data + b->off : NULL;
}

size_t n2t_buf_len(const n2t_buf *b)
{
    return b->len;
}

int n2t_buf_consume(n2t_buf *b, size_t len)
{
    if (!b || len > b->len) return -EINVAL;
    b->len -= len;
    b->off = b->len ? b->off + len : 0;
    return 0;
}
