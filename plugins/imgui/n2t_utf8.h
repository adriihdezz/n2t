#ifndef N2T_UTF8_H
#define N2T_UTF8_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <utf8proc/utf8proc.h>

static inline int n2t_utf8_decode(const char *s, size_t len, utf8proc_int32_t *cp)
{
    return utf8proc_iterate((const utf8proc_uint8_t *)s, len > 4 ? 4 : len, cp);
}

static inline bool n2t_utf8_valid(const char *s, size_t len)
{
    for (size_t i = 0; i < len;) {
        utf8proc_int32_t cp;
        int n = n2t_utf8_decode(s + i, len - i, &cp);
        if (n <= 0) return false;
        i += n;
    }
    return true;
}

/* Return bytes in one extended grapheme. Invalid bytes occupy one replacement cell. */
static inline size_t n2t_utf8_next(const char *s, size_t len, int *cells)
{
    if (cells) *cells = len ? 1 : 0;
    if (!len) return 0;
    if ((unsigned char)*s < 128 && *s != '\r' && (len == 1 || (unsigned char)s[1] < 128))
        return 1;
    utf8proc_int32_t cp, state = 0;
    int n = n2t_utf8_decode(s, len, &cp);
    if (n <= 0) return 1;
    size_t i = n;
    int width = utf8proc_charwidth(cp);
    while (i < len) {
        utf8proc_int32_t next;
        n = n2t_utf8_decode(s + i, len - i, &next);
        if (n <= 0 || utf8proc_grapheme_break_stateful(cp, next, &state)) break;
        /* Emoji presentation, keycaps and regional-indicator pairs use two cells. */
        if (next == 0xfe0f || next == 0x20e3 || (next >= 0x1f1e6 && next <= 0x1f1ff) ||
            utf8proc_charwidth(next) == 2)
            width = 2;
        i += n;
        cp = next;
    }
    if (cells && width > 1) *cells = width;
    return i;
}

static inline size_t n2t_utf8_prev(const char *s, size_t offset)
{
    size_t prev = 0;
    for (size_t i = 0; i < offset;) {
        prev = i;
        i += n2t_utf8_next(s + i, offset - i, NULL);
    }
    return prev;
}

static inline int n2t_utf8_width(const char *s, size_t len)
{
    int width = 0;
    for (size_t i = 0; i < len;) {
        int cells;
        i += n2t_utf8_next(s + i, len - i, &cells);
        if (width > INT_MAX - cells) return INT_MAX;
        width += cells;
    }
    return width;
}

static inline size_t n2t_utf8_fit(const char *s, size_t len, int columns)
{
    size_t i = 0;
    while (i < len && columns > 0) {
        int cells;
        size_t n = n2t_utf8_next(s + i, len - i, &cells);
        if (cells > columns) break;
        columns -= cells;
        i += n;
    }
    return i;
}

/* Search keys never replace the original label or filesystem path. */
static inline char *n2t_utf8_search_key(const char *s)
{
    utf8proc_uint8_t *key = NULL;
    if (utf8proc_map((const utf8proc_uint8_t *)s, 0, &key,
                     (utf8proc_option_t)(UTF8PROC_NULLTERM | UTF8PROC_STABLE |
                                        UTF8PROC_COMPOSE | UTF8PROC_CASEFOLD)) < 0)
        return NULL;
    return (char *)key;
}

/* Compare whole scalars so a fuzzy match cannot span fragments of unrelated characters. */
static inline bool n2t_utf8_subsequence(const char *s, const char *query)
{
    while (*query) {
        utf8proc_int32_t target, cp;
        int n = utf8proc_iterate((const utf8proc_uint8_t *)query, -1, &target);
        if (n <= 0) return false;
        query += n;
        do {
            if (!*s) return false;
            n = utf8proc_iterate((const utf8proc_uint8_t *)s, -1, &cp);
            if (n <= 0) return false;
            s += n;
        } while (cp != target);
    }
    return true;
}

#endif
