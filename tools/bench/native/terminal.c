#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static int emit(const char *data, int n)
{
    while (n > 0) {
        ssize_t k = write(1, data, n);
        if (k <= 0)
            return 1;
        data += k;
        n -= k;
    }
    return 0;
}
int main(void)
{
    struct termios t;
    if (tcgetattr(0, &t))
        return 1;
    cfmakeraw(&t);
    if (tcsetattr(0, TCSAFLUSH, &t))
        return 1;
    const char *fill = getenv("N2T_BENCH_ECHO");
    if (fill) {
        if (emit(fill, strlen(fill)))
            return 1;
        FILE *ready = fopen("ready", "wx");
        if (!ready || fclose(ready))
            return 1;
        char key;
        while (read(0, &key, 1) == 1)
            if (emit(&key, 1))
                return 1;
        return 0;
    }
    char buf[1024];
    int n = sprintf(buf, "\033[?25l");
    for (int i = 0; i < 32; i++)
        n += sprintf(buf + n, "boot log %03d ready\r\n", i);
    if (emit(buf, n))
        return 1;
    for (int frame = 0; frame < 100000; frame++) {
        n = 0;
        for (int row = 0; row < 4; row++)
            n += sprintf(buf + n, "B%05d %d worker=%02d job=%06d completed\r\n", frame, row,
                         frame % 13, frame * 4 + row);
        if (emit(buf, n))
            return 1;
        char key;
        do {
            if (read(0, &key, 1) != 1)
                return 0;
        } while (key != '\r');
    }
    return 0;
}
