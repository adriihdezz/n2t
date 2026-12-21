#include "n2t_frame_internal.h"

#include <errno.h>
#include <string.h>

static int validate_header(const n2t_header *h)
{
    const unsigned codecs = N2T_FLAG_COMPRESSED_LZ4 | N2T_FLAG_COMPRESSED_ZSTD;
    const unsigned allowed = codecs | N2T_FLAG_ZSTD_PREFIX | N2T_FLAG_HAS_FD | N2T_FLAG_END_OF_FRAME;
    unsigned compression = h->flags & codecs;
    if (strcmp(n2t_opcode_name(h->opcode), "UNKNOWN") == 0) return -EINVAL;
    if (h->flags & ~allowed) return -EINVAL;
    if ((h->flags & N2T_FLAG_ZSTD_PREFIX) &&
        (h->opcode != N2T_OP_DRAW_LIST || compression != N2T_FLAG_COMPRESSED_ZSTD))
        return -EINVAL;
    if (compression == codecs) return -EINVAL;
    if (compression && h->opcode != N2T_OP_RASTER_TILE &&
        !(h->opcode == N2T_OP_DRAW_LIST && compression == N2T_FLAG_COMPRESSED_ZSTD))
        return -EINVAL;
    if (((h->flags & N2T_FLAG_HAS_FD) != 0) !=
        (h->opcode == N2T_OP_SHM_ATTACH || h->opcode == N2T_OP_GPU_LINK))
        return -EINVAL;
    return 0;
}

int n2t_frame_reader_init(n2t_frame_reader *r, size_t limit)
{
    if (!r) return -EINVAL;
    r->next_header = 0;
    return n2t_buf_init(&r->buf, limit);
}

void n2t_frame_reader_free(n2t_frame_reader *r)
{
    if (r) n2t_buf_free(&r->buf);
}

int n2t_frame_reader_feed(n2t_frame_reader *r, const void *data, size_t len)
{
    if (!r || (!data && len)) return -EINVAL;
    n2t_buf *b = &r->buf;
    int rc = n2t_buf_reserve(b, len);
    if (rc < 0) return rc;
    if (len) memcpy(b->data + b->off + b->len, data, len);
    return n2t_frame_reader_commit(r, len);
}

int n2t_frame_reader_commit(n2t_frame_reader *r, size_t len)
{
    n2t_buf *b = &r->buf;
    size_t end = b->len + len;
    /* Skip bodies, including the missing tail of an incomplete frame. */
    size_t pos = r->next_header;
    while (pos <= end && end - pos >= N2T_HEADER_SIZE) {
        n2t_header h;
        int rc = n2t_decode_header(&h, b->data + b->off + pos, N2T_HEADER_SIZE);
        if (rc >= 0) rc = validate_header(&h);
        if (rc < 0) return rc;
        size_t frame_len = N2T_HEADER_SIZE + h.payload_len;
        if (frame_len > b->limit || frame_len > SIZE_MAX - pos) return -EMSGSIZE;
        pos += frame_len;
    }
    b->len = end;
    r->next_header = pos;
    return 0;
}

int n2t_frame_reader_pop(n2t_frame_reader *r, n2t_header *header,
                         const uint8_t **payload, size_t *payload_len)
{
    if (!r || !header || !payload || !payload_len) return -EINVAL;
    if (r->buf.len < N2T_HEADER_SIZE) return 0;
    const uint8_t *p = n2t_buf_peek(&r->buf);
    n2t_header h;
    int rc = n2t_decode_header(&h, p, N2T_HEADER_SIZE);
    if (rc < 0) return rc;
    size_t total = N2T_HEADER_SIZE + h.payload_len;
    if (r->buf.len < total) return 0;
    *header = h;
    *payload = p + N2T_HEADER_SIZE;
    *payload_len = h.payload_len;
    r->next_header -= total;
    n2t_buf_consume(&r->buf, total);
    return 1;
}

int n2t_frame_writer_init(n2t_frame_writer *w, size_t limit)
{
    return w ? n2t_buf_init(&w->buf, limit) : -EINVAL;
}

void n2t_frame_writer_free(n2t_frame_writer *w)
{
    if (w) n2t_buf_free(&w->buf);
}

int n2t_frame_writer_append(n2t_frame_writer *w, uint16_t opcode, uint16_t flags,
                            uint32_t target_id, const void *payload, size_t len)
{
    if (!w || (!payload && len)) return -EINVAL;
    if (len > N2T_MAX_PAYLOAD_LEN) return -EMSGSIZE;
    n2t_header h = { (uint32_t)len, opcode, flags, target_id };
    uint8_t header[N2T_HEADER_SIZE];
    int rc = validate_header(&h);
    if (rc < 0) return rc;
    rc = n2t_encode_header(header, sizeof header, &h);
    if (rc < 0) return rc;
    rc = n2t_buf_reserve(&w->buf, sizeof header + len);
    if (rc < 0) return rc;
    uint8_t *dst = w->buf.data + w->buf.off + w->buf.len;
    memcpy(dst, header, sizeof header);
    if (len) memcpy(dst + sizeof header, payload, len);
    w->buf.len += sizeof header + len;
    return 0;
}
