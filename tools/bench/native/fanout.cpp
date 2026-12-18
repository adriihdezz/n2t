#include "wire.hpp"
#include <sys/ioctl.h>
namespace
{
int full_pipe(int fd, int limit)
{
    int capacity = checked(fcntl(fd, F_GETPIPE_SZ));
    require(capacity < limit, "pipe too large to guarantee blocked replay");
    while (true) {
        int queued;
        checked(ioctl(fd, FIONREAD, &queued));
        if (capacity == queued)
            return capacity;
        remaining(deadline);
        usleep(1000);
    }
}
J fanout(string binary, bool blocked, bool large)
{
    Id w = large ? LW : W, h = large ? LH : H;
    Rect full{0, 0, w, h};
    Rig rig(binary, true, 0, 0, large, 4);
    auto &p = rig.peers[0];
    auto v = &rig.peers[1];
    auto &legs = rig.legs;
    p.ready(plugin, w, h);
    Id session = p.session("fanout");
    for (int i = 0; i < 3; i++) {
        v[i].ready(viewer, w, h);
        v[i].send(n2t_session_attach{0}, session);
        v[i].barrier();
    }
    Id id = p.surface(session, w, h);
    Image expected(w, h);
    vector<Image> frames(3, expected);
    Num offsets[3]{};
    int probes = 0;
    uint64_t seq = 0;
    auto sync = [&](int i) {
        v[i].barrier();
        offsets[i] = legs[3 + 2 * i].count();
        probes++;
    };
    auto publish = [&](Rect rect) {
        Tile t(rect, ++seq);
        expected.render(t.msg());
        send_all(p.wr, t.request(id, seq));
    };
    auto read_frame = [&](int i, uint64_t n, const Image &image) {
        auto f = receive(v[i], id, n, frames[i], Mode::snapshot);
        require(frames[i].pixels == image.pixels,
                "viewer " + to_string(i) + " stale pixels at commit " + to_string(n));
        return f.tiles;
    };
    auto ack = [&](int i) {
        v[i].send(n2t_frame_ack{seq, 1}, id);
        sync(i);
    };
    for (int i = 0; i < 3; i++)
        v[i].barrier(true);
    publish(full);
    for (int i = 0; i < 3; i++) {
        read_frame(i, seq, expected);
        ack(i);
    }
    J rounds = arr();
    for (int fast = 0; fast < 3; fast++) {
        int late = (fast + 1) % 3, skip = (fast + 2) % 3;
        probes = 0;
        J rows = arr();
        Num traffic[8];
        for (int i = 0; i < 8; i++)
            traffic[i] = legs[i].count();
        auto &stalled = legs[3 + 2 * skip];
        if (blocked)
            stalled.pause(true);
        if (large)
            rig.cpu.boundary();
        publish(blocked ? full : Rect{0, 0, 32, 24});
        auto first = seq;
        optional<Image> retained;
        auto record = [&](int i, string role) {
            if (role == "deferred" || role == "skipped") {
                sync(i);
                v[i].send(n2t_frame_ack{first, 1}, id);
            }
            bool old = role == "blocked";
            auto n = old ? first : seq;
            int tiles = read_frame(i, n, old ? *retained : expected);
            J row = obj({{"viewer", i},
                         {"role", role},
                         {"commit", Json::UInt64(n)},
                         {"bytes", legs[3 + 2 * i].count() - offsets[i]}});
            if (large) {
                row["tiles"] = tiles;
                require(!old || tiles > 1, "expected multi-tile replay");
            }
            rows.append(row);
        };
        for (int i = 0; i < 3; i++)
            if (!blocked || i != skip)
                record(i, blocked ? "full" : "live");
        ack(fast);
        int capacity = 0;
        if (blocked) {
            retained = expected;
            capacity = full_pipe(stalled.src, large ? 1 << 20 : frame_bytes(w, h));
        }
        v[skip].send(key(4 + fast), id);
        p.expect_key(4 + fast, id);
        publish({int(w) - 32, int(h) - 24, 32, 24});
        record(fast, "live");
        record(late, "deferred");
        ack(fast);
        ack(late);
        publish(patch);
        record(fast, "live");
        record(late, "resumed");
        if (blocked) {
            require(stalled.count() == offsets[skip], "stalled pipe drained");
            stalled.pause(false);
            record(skip, "blocked");
        }
        record(skip, "skipped");
        for (int i = 0; i < 3; i++)
            ack(i);
        publish({0, int(h) - 24, 32, 24});
        for (int i = 0; i < 3; i++) {
            record(i, i == skip ? "resumed" : "live");
            ack(i);
        }
        Num elapsed = large ? rig.cpu.boundary() : 0;
        for (int i = 0; i < 8; i++)
            traffic[i] = legs[i].count() - traffic[i];
        Num up = traffic[2] + traffic[4] + traffic[6] - probes * encode(n2t_ping{1234}).size();
        Num down = traffic[3] + traffic[5] + traffic[7] - probes * encode(n2t_pong{1234}).size();
        Num sum = 0;
        for (auto &r : rows)
            sum += r["bytes"].asInt64();
        require(down == sum, "unaccounted viewer traffic");
        require(up == Num(encode(key(4)).size() + rows.size() * encode(n2t_frame_ack{1, 1}).size()),
                "unexpected viewer input or ACK traffic");
        require(traffic[1] == Num(encode(key(4)).size()), "unexpected plugin input traffic");
        auto row = obj({{"plugin_to_server", traffic[0]},
                        {"server_to_plugin", traffic[1]},
                        {"viewer_to_server", up},
                        {"server_to_viewer", down},
                        {"frames", rows}});
        if (blocked)
            row["full_pipe_bytes"] = capacity;
        if (large)
            row["server_cpu_ns"] = elapsed;
        rounds.append(row);
    }
    rig.finish();
    return rounds;
}
} // namespace
int fanout_main(int argc, char **argv)
{
    Args a(argc, argv, "PIPE_SERVER [options]", "check-damage blocked large-replay", "");
    valid(a.pos.size() == 1, "expected pipe-server binary");
    bool large = a.has("large-replay"), blocked = large || a.has("blocked");
    deadline = now() + 15;
    auto results = fanout(fs::canonical(a.pos[0]), blocked, large);
    cout << json(results);
    if (a.has("check-damage")) {
        int delta = frame_bytes(32, 24), full = large ? frame_bytes(LW, LH, 4) : frame_bytes(W, H),
            snapshot = full + metadata_size();
        map<string, int> sizes = {
            {"live", delta}, {"resumed", delta}, {"full", full}, {"blocked", full}};
        J failures = arr();
        for (auto &r : results) {
            int first = large ? frame_bytes(LW, LH) : blocked ? full : delta;
            require(r["plugin_to_server"].asInt() == first + 3 * delta,
                    "unexpected plugin output traffic");
            for (auto &row : r["frames"]) {
                auto role = row["role"].asString();
                int n = row["bytes"].asInt();
                if (n > snapshot || (sizes.count(role) && sizes[role] != n))
                    failures.append(row);
            }
        }
        if (failures.size())
            throw runtime_error(to_string(failures.size()) + " unexpected damage sizes, first " +
                                json(failures[0]));
    }
    return 0;
}
