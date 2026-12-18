#include "n2t_draw.h"

#include <errno.h>
#include <math.h>

enum { PREFIX = 4 }; /* Wire byte count of the commands field. */

static int check_text(n2t_string text)
{
    const uint8_t *p = (const uint8_t *)text.data;
    if (text.len && !p) return -EINVAL;
    for (size_t i = 0; i < text.len;) {
        unsigned c = p[i++];
        if (c < 0x80) continue;
        if (c < 0xc2 || c > 0xf4) return -EINVAL;
        unsigned count = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (count > text.len - i) return -EINVAL;
        /* Exclude overlong sequences, surrogates and values above U+10FFFF. */
        if ((c == 0xe0 && p[i] < 0xa0) || (c == 0xed && p[i] >= 0xa0) ||
            (c == 0xf0 && p[i] < 0x90) || (c == 0xf4 && p[i] >= 0x90))
            return -EINVAL;
        for (unsigned j = 0; j < count; ++j)
            if ((p[i++] & 0xc0) != 0x80) return -EINVAL;
    }
    return 0;
}

static int check_text_run(const n2t_draw_text_run *t)
{
    if (!isfinite(t->x) || !isfinite(t->y) || !isfinite(t->size) || t->size > 256)
        return -EINVAL;
    return check_text(t->text);
}

static int check_line(const n2t_draw_line *l)
{
    if (!isfinite(l->x1) || !isfinite(l->y1) || !isfinite(l->x2) || !isfinite(l->y2) ||
        !isfinite(l->width) || l->width < 0)
        return -EINVAL;
    return 0;
}

static int check_radius(float radius)
{
    return isfinite(radius) ? 0 : -EINVAL;
}

static int check_clip_push(size_t depth)
{
    return depth < 256 ? 0 : -E2BIG;
}

static int check_cells(n2t_bytes cells)
{
    /* The first 14 wire bytes are unrestricted. Only the length-prefixed
     * grapheme needs validation, so avoid materializing each n2t_cell. */
    enum { CELL_HEADER = 18 };
    if (cells.len && !cells.data) return -EINVAL;
    while (cells.len) {
        if (cells.len < CELL_HEADER) return -ENOBUFS;
        const uint8_t *p = cells.data + CELL_HEADER - 4;
        uint32_t len = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        if (len > N2T_MAX_PAYLOAD_LEN - CELL_HEADER) return -EMSGSIZE;
        if (len > cells.len - CELL_HEADER) return -ENOBUFS;
        const char *text = (const char *)cells.data + CELL_HEADER;
        if (check_text((n2t_string){text, len}) < 0) return -EINVAL;
        cells.data += CELL_HEADER + len;
        cells.len -= CELL_HEADER + len;
    }
    return 0;
}

int n2t_draw_builder_init(n2t_draw_builder *b)
{
    if (!b) return -EINVAL;
    b->depth = 0;
    n2t_buf_init(&b->buf, N2T_MAX_PAYLOAD_LEN);
    return n2t_buf_write(&b->buf, (uint8_t[PREFIX]){0}, PREFIX);
}

void n2t_draw_builder_free(n2t_draw_builder *b)
{
    if (b) n2t_buf_free(&b->buf);
}

void n2t_draw_builder_reset(n2t_draw_builder *b)
{
    b->buf.len = PREFIX;
    b->depth = 0;
}

int n2t_draw_builder_finish(n2t_draw_builder *b, n2t_bytes *payload)
{
    if (!b || !payload || b->depth || b->buf.len < PREFIX) return -EINVAL;
    /* Backfill the little-endian length without copying the commands. */
    uint32_t len = (uint32_t)(b->buf.len - PREFIX);
    for (unsigned i = 0; i < PREFIX; ++i)
        b->buf.data[i] = (uint8_t)(len >> (8 * i));
    *payload = (n2t_bytes){ b->buf.data, (uint32_t)b->buf.len };
    return 0;
}

/* Fixed wire sizes include the command header and any slice length. */
#define APPEND(name, fixed, extra, validate, change)                         \
int n2t_draw_builder_##name(n2t_draw_builder *b, const n2t_draw_##name *cmd) \
{                                                                           \
    if (!b || !cmd) return -EINVAL;                                         \
    size_t bytes = (extra);                                                 \
    if (bytes > N2T_MAX_PAYLOAD_LEN - (fixed)) return -EMSGSIZE;             \
    bytes += (fixed);                                                       \
    if (bytes > N2T_MAX_PAYLOAD_LEN - b->buf.len) return -EMSGSIZE;          \
    int rc = (validate);                                                    \
    if (rc < 0) return rc;                                                  \
    rc = n2t_buf_reserve(&b->buf, bytes);                                    \
    if (rc < 0) return rc;                                                  \
    rc = n2t_encode_draw_##name(b->buf.data + b->buf.len, bytes, cmd);       \
    if (rc < 0) return rc;                                                  \
    b->buf.len += (size_t)rc;                                               \
    b->depth += (change);                                                   \
    return 0;                                                               \
}

APPEND(fill_rect, 26, 0, 0, 0)
APPEND(rounded_rect, 30, 0, check_radius(cmd->radius), 0)
APPEND(line, 30, 0, check_line(cmd), 0)
APPEND(cell_grid_delta, 22, cmd->cells.len, check_cells(cmd->cells), 0)
APPEND(text_run, 30, cmd->text.len, check_text_run(cmd), 0)
APPEND(blit_surface, 34, 0, 0, 0)
APPEND(clip_push, 22, 0, check_clip_push(b->depth), 1)
APPEND(clip_pop, 6, 0, b->depth ? 0 : -EINVAL, -1)
APPEND(clear, 10, 0, 0, 0)
#undef APPEND

int n2t_draw_iter_init_commands(n2t_draw_iter *it, n2t_bytes commands)
{
    if (!it || (commands.len && !commands.data)) return -EINVAL;
    if (commands.len > N2T_MAX_PAYLOAD_LEN - PREFIX) return -EMSGSIZE;
    *it = (n2t_draw_iter){ commands.data, commands.len, 0 };
    return 0;
}

int n2t_draw_iter_init(n2t_draw_iter *it, const void *payload, size_t len)
{
    if (len > N2T_MAX_PAYLOAD_LEN) return -EMSGSIZE;
    n2t_draw_list list;
    int n = n2t_decode_draw_list(&list, payload, len);
    if (n < 0) return n;
    if ((size_t)n != len) return -EINVAL;
    return n2t_draw_iter_init_commands(it, list.commands);
}

int n2t_draw_iter_next(n2t_draw_iter *it, n2t_draw_command *cmd)
{
    if (!it || !cmd) return -EINVAL;
    if (!it->remaining) return it->depth ? -EINVAL : 0;
    n2t_draw_command out = {0};
    int n = n2t_decode_draw_header(&out.header, it->next, it->remaining);
    if (n < 0) return n;
    if (out.header.body_len > it->remaining - N2T_DRAW_HEADER_SIZE)
        return -ENOBUFS;
    size_t len = N2T_DRAW_HEADER_SIZE + out.header.body_len;
    switch (out.header.opcode) {
    case N2T_DRAW_FILL_RECT:
        n = n2t_decode_draw_fill_rect(&out.body.fill_rect, it->next, len);
        break;
    case N2T_DRAW_ROUNDED_RECT:
        n = n2t_decode_draw_rounded_rect(&out.body.rounded_rect, it->next, len);
        break;
    case N2T_DRAW_LINE:
        n = n2t_decode_draw_line(&out.body.line, it->next, len);
        break;
    case N2T_DRAW_CELL_GRID_DELTA:
        n = n2t_decode_draw_cell_grid_delta(&out.body.cell_grid_delta, it->next, len);
        break;
    case N2T_DRAW_TEXT_RUN:
        n = n2t_decode_draw_text_run(&out.body.text_run, it->next, len);
        break;
    case N2T_DRAW_BLIT_SURFACE:
        n = n2t_decode_draw_blit_surface(&out.body.blit_surface, it->next, len);
        break;
    case N2T_DRAW_CLIP_PUSH:
        n = n2t_decode_draw_clip_push(&out.body.clip_push, it->next, len);
        break;
    case N2T_DRAW_CLIP_POP:
        n = n2t_decode_draw_clip_pop(&out.body.clip_pop, it->next, len);
        break;
    case N2T_DRAW_CLEAR:
        n = n2t_decode_draw_clear(&out.body.clear, it->next, len);
        break;
    default:
        return -EINVAL;
    }
    if (n < 0) return n;
    if ((size_t)n != len) return -EINVAL;
    switch (out.header.opcode) {
    case N2T_DRAW_CELL_GRID_DELTA:
        n = check_cells(out.body.cell_grid_delta.cells);
        break;
    case N2T_DRAW_ROUNDED_RECT:
        n = check_radius(out.body.rounded_rect.radius);
        break;
    case N2T_DRAW_LINE:
        n = check_line(&out.body.line);
        break;
    case N2T_DRAW_TEXT_RUN:
        n = check_text_run(&out.body.text_run);
        break;
    case N2T_DRAW_CLIP_PUSH:
        n = check_clip_push(it->depth);
        if (!n) ++it->depth;
        break;
    case N2T_DRAW_CLIP_POP:
        if (!it->depth) return -EINVAL;
        --it->depth;
        break;
    }
    if (n < 0) return n;
    it->next += len;
    it->remaining -= len;
    *cmd = out;
    return 1;
}
