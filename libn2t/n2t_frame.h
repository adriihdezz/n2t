#ifndef N2T_FRAME_H
#define N2T_FRAME_H

#include "n2t_proto.h"
#include "n2t_ring.h"

typedef struct n2t_frame_reader {
    n2t_buf buf;
    size_t next_header;
} n2t_frame_reader;

typedef struct n2t_frame_writer {
    n2t_buf buf;
} n2t_frame_writer;

/* Limits count queued bytes including headers. Feed and append accept the
 * entire input or return negative errno. Inputs must be outside the queue.
 * Pop returns 1 for a frame, 0 for incomplete input, or negative errno.
 * The payload is borrowed until the next reader operation. */
int n2t_frame_reader_init(n2t_frame_reader *r, size_t limit);
void n2t_frame_reader_free(n2t_frame_reader *r);
int n2t_frame_reader_feed(n2t_frame_reader *r, const void *data, size_t len);
int n2t_frame_reader_pop(n2t_frame_reader *r, n2t_header *header,
                         const uint8_t **payload, size_t *payload_len);

int n2t_frame_writer_init(n2t_frame_writer *w, size_t limit);
void n2t_frame_writer_free(n2t_frame_writer *w);
int n2t_frame_writer_append(n2t_frame_writer *w, uint16_t opcode, uint16_t flags,
                            uint32_t target_id, const void *payload, size_t len);
/* Flush with n2t_buf_peek/len on w->buf, then consume only bytes sent. */

#endif
