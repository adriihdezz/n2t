#include "common.hpp"
extern "C" {
#include "n2t_client.h"
#include "n2t_frame.h"

// poll_frame replaces the compressed header with the decoded size and flags.
static n2t_header wire;
int __real_n2t_frame_reader_pop(n2t_frame_reader *, n2t_header *, const uint8_t **, size_t *);
int __wrap_n2t_frame_reader_pop(n2t_frame_reader *r, n2t_header *h, const uint8_t **p, size_t *n)
{
    int rc = __real_n2t_frame_reader_pop(r, h, p, n);
    if (rc == 1)
        wire = *h;
    return rc;
}
}

static void check_grid(const uint8_t *p, size_t n, const string &expected)
{
    n2t_draw_iter it;
    require(!n2t_draw_iter_init(&it, p, n), "bad draw");
    string grid(24 * 64, '\0');
    n2t_draw_command cmd;
    int rc;
    while ((rc = n2t_draw_iter_next(&it, &cmd)) == 1) {
        if (cmd.header.opcode == N2T_DRAW_CLEAR)
            grid.assign(grid.size(), ' ');
        if (cmd.header.opcode != N2T_DRAW_CELL_GRID_DELTA)
            continue;
        auto cells = cmd.body.cell_grid_delta.cells;
        while (cells.len) {
            n2t_cell cell;
            int len = n2t_decode_cell(&cell, cells.data, cells.len);
            require(len > 0 && cell.row < 24 && cell.col < 64 && cell.grapheme.len <= 1, "bad cell");
            grid[cell.row * 64 + cell.col] = cell.grapheme.len ? *cell.grapheme.data : ' ';
            cells.data += len;
            cells.len -= len;
        }
    }
    require(!rc && grid == expected, "wrong terminal contents");
}

struct Samples {
    vector<double> ms;
    size_t bytes = 0, compressed = 0;
};

static string trial(bool zstd, Samples &samples)
{
    Temp tmp;
    auto dir = tmp.path, sock = dir / "sock", build = bin.parent_path();
    Env env{{"HOME", dir}, {"TMPDIR", dir}, {"XDG_RUNTIME_DIR", dir}, {"XDG_CONFIG_HOME", dir}};
    Child server({build / "n2t-server", "--socket", sock, "--tcp-bind", "127.0.0.1",
                  "--tcp-port", "7420"}, dir, env);
    wait_socket(sock, server);
    string expected(64 * 24, ' '), fill;
    for (int i = 0; i < 23; ++i) {
        char row[32];
        snprintf(row, sizeof row, "line-%02d:abcdefghijklmnopq", i);
        expected.replace(i * 64, strlen(row), row);
        fill += string(row) + "\r\n";
    }
    expected.replace(23 * 64, 2, ">>");
    env["N2T_BENCH_ECHO"] = fill + ">>";
    Child term({build / "n2t-term", "--connect", "unix://" + sock.string(), "--session", "echo",
                "--width", "640", "--height", "480", "--shell", bin / "terminal"}, dir, env);
    wait_socket(dir / "ready", term);
    usleep(50000); // Let the initial PTY write reach the server before attaching.

    unique_ptr<n2t_client, decltype(&n2t_client_destroy)> client(
        n2t_client_connect_tcp("127.0.0.1", 7420, nullptr), n2t_client_destroy);
    auto c = client.get();
    unsigned caps = N2T_CAP_DRAW_LIST | N2T_CAP_ZSTD | (zstd ? N2T_CAP_DRAW_ZSTD : 0);
    require(c && !n2t_client_handshake(c, N2T_CLIENT_ROLE_VIEWER, caps, "echo") &&
                n2t_client_get_info(c)->caps == caps && !n2t_client_session_attach(c, 1, false),
            "viewer setup failed");
    uint32_t id = 0;
    uint64_t seq = 0;
    string trace, draw;
    for (unsigned i = 0; i <= 33; ++i) {
        size_t bytes = 0;
        double start = 0;
        if (i) {
            unsigned k = (i - 1) % 26;
            char key[] = {char('a' + k), 0};
            expected[23 * 64 + 1 + i] = *key;
            n2t_key_event event{4 + k, 0, N2T_KEY_ACTION_PRESS};
            start = now();
            require(!n2t_client_send_key(c, id, &event) && !n2t_client_send_text(c, id, key),
                    "press failed");
            event.action = N2T_KEY_ACTION_RELEASE;
            require(!n2t_client_send_key(c, id, &event) && !n2t_client_flush(c, 3000), "release failed");
        }
        for (;;) {
            n2t_header h;
            const uint8_t *p;
            size_t n;
            int fd;
            require(n2t_client_step(c, 3000) == 1 &&
                        n2t_client_poll_frame(c, &h, &p, &n, &fd) == 1 && fd == -1 &&
                        wire.opcode == h.opcode && h.opcode != N2T_OP_ERROR, "viewer read failed");
            if (h.opcode == N2T_OP_DRAW_LIST) {
                if (!id)
                    id = h.target_id;
                bool compressed = wire.flags & N2T_FLAG_COMPRESSED_ZSTD;
                require(id && id == h.target_id && !bytes && compressed == zstd &&
                            (zstd ? wire.payload_len < n : wire.payload_len == n), "unexpected draw");
                bytes = wire.payload_len + 2 * N2T_HEADER_SIZE;
                if (i > 3)
                    samples.compressed += compressed;
                draw.assign((const char *)p, n);
                check_grid(p, n, expected);
            } else if (h.opcode == N2T_OP_FRAME_COMMIT) {
                n2t_frame_commit m;
                require(bytes && id == h.target_id && n2t_decode_frame_commit(&m, p, n) == int(n) &&
                            (!i || m.sequence == seq + 1), "unexpected commit");
                double end = now();
                seq = m.sequence;
                if (i)
                    trace.append(draw).append((const char *)p, n);
                if (i > 3) {
                    samples.ms.push_back((end - start) * 1000);
                    samples.bytes += bytes + n;
                }
                require(!n2t_client_frame_ack(c, id, seq, 2) && !n2t_client_flush(c, 3000), "ACK failed");
                break;
            } else
                require(!i, "unexpected frame during echo");
        }
    }
    return trace;
}

int main()
try {
    signal(SIGPIPE, SIG_IGN);
    bin = fs::canonical("/proc/self/exe").parent_path();
    Samples samples[2];
    string reference;
    for (int pair = 0; pair < 5; ++pair)
        for (int z : {0, 1}) {
            auto trace = trial(z, samples[z]);
            if (reference.empty())
                reference = trace;
            require(trace == reference, "decoded draw/commit stream changed");
        }
    cout << "decoded_sha256=" << sha(reference) << '\n';
    for (int z : {0, 1}) {
        auto &s = samples[z];
        cout << "DRAW_ZSTD=" << z << " keys=" << s.ms.size() << " compressed=" << s.compressed
             << " p50_ms=" << ::rank(s.ms, 50) << " p95_ms=" << ::rank(s.ms, 95)
             << " downstream_B/key=" << double(s.bytes) / s.ms.size() << '\n';
    }
} catch (const exception &e) {
    cerr << e.what() << '\n';
    return 1;
}
