#ifndef N2T_RING_H
#define N2T_RING_H

#include <stddef.h>
#include <stdint.h>

typedef struct n2t_buf {
    uint8_t *data;
    size_t off, len, cap, limit;
} n2t_buf;

/* Lazy allocation. Mutators return zero or negative errno. Reserve guarantees
 * extra contiguous bytes after the unread range. Write sources must be disjoint.
 * Peek borrows the unread range until the next mutation, NULL when empty. */
int n2t_buf_init(n2t_buf *b, size_t limit);
void n2t_buf_free(n2t_buf *b);
int n2t_buf_reserve(n2t_buf *b, size_t extra);
int n2t_buf_write(n2t_buf *b, const void *src, size_t len);
const uint8_t *n2t_buf_peek(const n2t_buf *b);
int n2t_buf_consume(n2t_buf *b, size_t len);
size_t n2t_buf_len(const n2t_buf *b);
void n2t_buf_clear(n2t_buf *b);
void n2t_buf_compact(n2t_buf *b);

#endif
