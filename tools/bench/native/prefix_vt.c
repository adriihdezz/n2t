#include "../../../plugins/term/vt_render.h"
#include <stdio.h>
#include <string.h>

static int line(n2t_vt *vt, int i)
{
    char s[128];
    int n = snprintf(s, sizeof s, "%d  \033[32mPASS\033[0m  tests/native/case_%d.c  elapsed %d ms\r\n",
                     i, i * 7919, i * 17 % 101);
    return n2t_vt_feed(vt, (const uint8_t *)s, n);
}

int prefix_vt(const char *workload, void *ctx, void (*save)(void *, n2t_bytes))
{
    const char keys[] = "git log --oneline --decorate --graph --all --max-count=50";
    int cols = 100, rows = 32;
    n2t_theme theme = n2t_theme_gogh();
    n2t_vt *vt = n2t_vt_create(cols, rows, 1000, NULL, &theme);
    if (!vt) return -1;
    n2t_draw_builder draw = {0};
    int rc = n2t_draw_builder_init(&draw);
    for (int i = 1; !rc && i < rows; ++i)
        rc = line(vt, i);
    for (size_t i = 0; !rc && i < sizeof keys; ++i) {
        if (i && !strcmp(workload, "typing"))
            rc = n2t_vt_feed(vt, (const uint8_t *)&keys[i - 1], 1);
        if (i && !strcmp(workload, "scrolling"))
            for (int j = 0; !rc && j < 4; ++j)
                rc = line(vt, rows + (i - 1) * 4 + j);
        if (i && !strcmp(workload, "resize")) {
            int step = (i - 1) % 16 < 8 ? -1 : 1;
            cols += step;
            rows += step;
            rc = n2t_vt_resize(vt, cols, rows);
        }
        n2t_draw_builder_reset(&draw);
        uint32_t bg;
        n2t_bytes data;
        if (!rc && n2t_vt_background(vt, &bg) < 0) rc = -1;
        if (!rc) rc = n2t_draw_builder_clear(&draw, &(n2t_draw_clear){bg});
        if (!rc) rc = n2t_vt_build_frame(vt, &draw, bg, 8, 16, cols * 8, rows * 16);
        if (!rc) rc = n2t_draw_builder_finish(&draw, &data);
        if (!rc) save(ctx, data);
    }
    n2t_draw_builder_free(&draw);
    n2t_vt_destroy(vt);
    return rc;
}
