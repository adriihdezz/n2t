#include "relay.hpp"
#include "n2t_proto.h"
#include <pwd.h>
#include <sched.h>
#include <sys/stat.h>
namespace
{
struct Case {
    string workload, link, mode;
};
vector<Case> cases(bool ssh)
{
    vector<Case> all;
    for (string workload : {"terminal", "nvim", "raster"})
        for (string link : {"local", "wan"}) {
            if (ssh && link == "local")
                continue;
            auto modes = workload != "raster" ? split("draw framebuffer")
                         : link == "local"    ? split("dirty-raw shm")
                                              : split("dirty-zstd full-zstd");
            for (auto &mode : modes)
                all.push_back({workload, ssh ? "ssh-wan" : link, mode});
        }
    return all;
}
string getenv_or(string k, string d = "")
{
    auto v = getenv(k.c_str());
    return v ? v : d;
}
string which(string name)
{
    if (name.find('/') != string::npos) {
        valid(!access(name.c_str(), X_OK) && fs::is_regular_file(name),
              "executable not found: " + name);
        return fs::absolute(name);
    }
    istringstream paths(getenv_or("PATH"));
    string part;
    while (getline(paths, part, ':')) {
        auto p = fs::path(part) / name;
        if (!access(p.c_str(), X_OK) && fs::is_regular_file(p))
            return fs::absolute(p);
    }
    throw invalid_argument("executable not found: " + name);
}
string first_line(string s)
{
    return trim(s.substr(0, s.find('\n')));
}
const Strings packages = split("sdl3 sdl3-ttf liblz4 libzstd libsodium");
const string cipher = "chacha20-poly1305@openssh.com";
struct Setup {
    Temp temp;
    fs::path work = temp.path, built = work / "build", ghost = root / "build/ghostty-vt", font,
             output;
    string nvim = "nvim", sshd, ssh_client;
    int jobs = 4, actions = 30, warmup = 6, repeats = 3;
    double rtt = 40, rate = 20;
    bool ssh = false;
    Setup()
    {
        for (auto &k : split("MAKEFLAGS MAKEOVERRIDES MFLAGS GNUMAKEFLAGS N2T_THEME N2T_LIVE_CONFIG"))
            unsetenv(k.c_str());
        for (auto &k :
             split("XDG_CONFIG_HOME XDG_DATA_HOME XDG_STATE_HOME XDG_CACHE_HOME XDG_RUNTIME_DIR")) {
            auto path = work / k;
            fs::create_directory(path);
            checked(chmod(path.c_str(), 0700));
            setenv(k.c_str(), path.c_str(), 1);
        }
        for (auto &kv : Env{{"LC_ALL", "C"},
                            {"TZ", "UTC"},
                            {"TERM", "xterm-256color"},
                            // Match the archived producer grid so the viewer keeps the 14 px font.
                            {"N2T_TERM_CELL_W", "10"},
                            {"N2T_TERM_CELL_H", "18"},
                            {"TMPDIR", work},
                            {"NVIM_LOG_FILE", work / "nvim.log"}})
            setenv(kv.first.c_str(), kv.second.c_str(), 1);
        fs::create_symlink(bin / "native", work / "nvim-clean");
    }
    void build(bool pipes = false)
    {
        ghost = fs::absolute(ghost);
        require(fs::is_regular_file(ghost / "lib/libghostty-vt.so") &&
                    fs::is_regular_file(ghost / "include/ghostty/vt.h"),
                "libghostty-vt required under " + ghost.string() + ", pass --ghostty-prefix");
        fs::create_directory_symlink(ghost, work / "ghostty-vt");
        Strings cmd{"make",
                    "--no-print-directory",
                    "-s",
                    "-j",
                    to_string(jobs),
                    "BUILD_DIR=" + built.string(),
                    "TEST_DIR=" + (work / "tests").string(),
                    "GHOSTTY=" + ghost.string(),
                    "CC=cc",
                    "CFLAGS=-O2 -g"};
        if (pipes)
            cmd.insert(cmd.end(),
                       {"-f", "Makefile", "-f", here / "text-pipes.mk", built / "pipe-server"});
        else
            cmd.push_back(built / "n2t-server");
        cmd.insert(cmd.end(), {built / "n2t-term", built / "n2t-nvim", built / "peer"});
        if (ssh)
            cmd.push_back(built / "n2t");
        cerr << command(cmd, root);
    }
    J environment()
    {
        J env = obj({{"platform", platform()},
                     {"clock_ticks_per_second", Num(sysconf(_SC_CLK_TCK))},
                     {"font", font.string()},
                     {"font_sha256", sha(file(font))},
                     {"ghostty_vt_sha256", sha(file(ghost / "lib/libghostty-vt.so"))},
                     {"nvim", first_line(command({nvim, "--version"}))},
                     {"cc", first_line(command({"cc", "--version"}))},
                     {"typst", trim(command({"typst", "--version"}))},
                     {"compiler", __VERSION__}});
        cpu_set_t set;
        checked(sched_getaffinity(0, sizeof set, &set));
        for (int i = 0; i < CPU_SETSIZE; i++)
            if (CPU_ISSET(i, &set))
                env["cpu_affinity"].append(i);
        ifstream cpu("/proc/cpuinfo");
        string line;
        env["cpu_model"] = J();
        while (getline(cpu, line))
            if (line.rfind("model name", 0) == 0) {
                env["cpu_model"] = trim(line.substr(line.find(':') + 1));
                break;
            }
        for (auto &name : packages)
            env["packages"][name] = trim(command({"pkg-config", "--modversion", name}));
        for (auto &entry : fs::directory_iterator(built)) {
            string name = entry.path().filename();
            if (name == "peer" || name == "n2t" || name.rfind("n2t-", 0) == 0)
                env["executable_sha256"][name] = sha(file(entry.path()));
        }
        env["executable_sha256"]["terminal"] = sha(file(bin / "terminal"));
        if (ssh) {
            for (string kind : {"host", "user"})
                command({"ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", work / kind});
            save(work / "known_hosts", "p72-ssh " + file(work / "host.pub"));
            env["ssh"] = trim(command({ssh_client, "-V"}, {}, {}, true));
            env["sshd_sha256"] = sha(file(sshd));
            env["ssh_cipher"] = cipher;
        }
        return env;
    }
    Env configure_ssh(fs::path dir)
    {
        auto user = getpwuid(getuid());
        require(user, "cannot identify current user");
        string common = " --socket " + dir.string() + "/", bridge = (built / "n2t").string() + " bridge";
        save(dir / "sshd.conf",
             "HostKey " + work.string() + "/host\nAuthorizedKeysFile " + work.string() +
                 "/user.pub\nAllowUsers " + user->pw_name +
                 "\nAuthenticationMethods publickey\nUsePAM no\nStrictModes no\nDisableForwarding "
                 "yes\nPermitTTY no\nPermitUserRC no\nMaxSessions 1\nForceCommand " +
                 bridge + common + "tap.sock\n");
        save(dir / "ssh.conf", "Host p72-ssh\nUser " + string(user->pw_name) + "\nProxyCommand " +
                                   bridge + common + "proxy.sock\nIdentityFile " + work.string() +
                                   "/user\nUserKnownHostsFile " + work.string() +
                                   "/known_hosts\nGlobalKnownHostsFile none\nStrictHostKeyChecking "
                                   "yes\nUpdateHostKeys no\nIdentityAgent none\nIdentitiesOnly "
                                   "yes\nCompression no\nCiphers " +
                                   cipher + "\n");
        fs::create_symlink(bin / "native", dir / "ssh");
        return {{"PATH", dir.string() + ":" + getenv_or("PATH")},
                {"BENCH_SSH", ssh_client},
                {"BENCH_SSH_CONF", dir / "ssh.conf"}};
    }
};
struct Wire {
    string pending;
    Num total = 0;
    map<pair<int, uint64_t>, Num> marks;
    void record(string_view data)
    {
        pending += data;
        size_t pos = 0;
        while (pending.size() - pos >= 12) {
            n2t_header h{};
            auto b = (const uint8_t *)pending.data() + pos;
            require(n2t_decode_header(&h, b, 12) == 12, "bad WAN header");
            auto size = 12 + h.payload_len;
            if (pending.size() - pos < size)
                break;
            total += size;
            pos += size;
            if (h.opcode == N2T_OP_FRAME_COMMIT || h.opcode == N2T_OP_FRAME_ACK) {
                require(h.target_id && h.payload_len >= 8, "invalid n2t frame boundary");
                uint64_t seq = 0;
                for (int i = 0; i < 8; i++)
                    seq |= uint64_t(b[12 + i]) << (8 * i);
                marks[{h.opcode, seq}] = total;
            }
        }
        pending.erase(0, pos);
    }
};
struct Wan {
    fs::path socket_path;
    FD listener, tap;
    string uri;
    double rtt, rate;
    Child *daemon;
    Wire up, down;
    Direction legs[4];
    Wan(fs::path path, Setup &a, Child *ssh)
        : socket_path(path), rtt(a.rtt), rate(a.rate), daemon(ssh)
    {
        if (daemon) {
            tap = local(path.parent_path() / "tap.sock", true);
            listener = local(path.parent_path() / "proxy.sock", true);
            uri = "ssh://p72-ssh/bench";
        } else {
            int port;
            listener = FD(listen_tcp(port));
            uri = "tcp://127.0.0.1:" + to_string(port);
        }
    }
    void connect()
    {
        auto client = accept_one(listener);
        int i = 0;
        if (daemon) {
            legs[0].start(duplicate(client), move(daemon->in), rtt, rate, 4096);
            legs[1].start(move(daemon->out), move(client), rtt, rate, 4096);
            client = accept_one(tap);
            i = 2;
        }
        auto server = local(socket_path);
        legs[i].record = [&](string_view data) { up.record(data); };
        if (!daemon)
            legs[1].record = [&](string_view data) { down.record(data); };
        legs[i].start(duplicate(client), duplicate(server), daemon ? 0 : rtt, daemon ? 0 : rate,
                      4096);
        legs[i + 1].start(move(server), move(client), daemon ? 0 : rtt, daemon ? 0 : rate, 4096);
    }
    pair<Num, Num> boundary(uint64_t seq, bool raster)
    {
        double end = now() + 40;
        while (true) {
            pollfd extra{listener, POLLIN, 0};
            require(!checked(poll(&extra, 1, 0)), "unexpected second WAN client");
            {
                scoped_lock guard(legs[0].lock, legs[1].lock, legs[2].lock, legs[3].lock);
                for (auto &d : legs)
                    d.check();
                auto a = up.marks.find({raster ? N2T_OP_FRAME_COMMIT : N2T_OP_FRAME_ACK, seq}),
                     b = down.marks.find({N2T_OP_FRAME_COMMIT, seq});
                if (a != up.marks.end()) {
                    if (daemon)
                        return {legs[0].total, legs[1].total};
                    if (raster)
                        return {a->second, down.total};
                    if (b != down.marks.end())
                        return {a->second, b->second};
                }
            }
            remaining(end);
            usleep(100);
        }
    }
};
using Roles = map<string, Child *>;
struct Usage {
    Roles roles;
    map<string, Tree> start;
    map<string, Num> peaks;
    Num total_peak = 0;
    mutex lock;
    condition_variable changed;
    bool done = false;
    future<void> monitor;
    explicit Usage(Roles r) : roles(r)
    {
        for (auto &kv : roles)
            start[kv.first] = tree(kv.second->pid);
        sample(start);
        monitor = async(launch::async, [this] {
            unique_lock guard(lock);
            while (!changed.wait_for(guard, chrono::milliseconds(20), [this] { return done; }))
                sample(snapshot());
        });
    }
    map<string, Tree> snapshot()
    {
        map<string, Tree> trees;
        for (auto &kv : roles)
            trees[kv.first] = tree(kv.second->pid);
        return trees;
    }
    void sample(const map<string, Tree> &trees)
    {
        Num total = 0;
        for (auto &kv : trees) {
            auto &base = start.at(kv.first);
            Num rss = 0;
            require(!kv.second.empty() && kv.second.size() == base.size(),
                    kv.first + " process tree changed during measurement");
            for (auto &proc : kv.second) {
                require(base.count(proc.first),
                        kv.first + " process tree changed during measurement");
                rss += proc.second.second;
            }
            total += rss;
            auto &peak = peaks[kv.first];
            peak = max(peak, rss);
        }
        total_peak = max(total_peak, total);
    }
    void stop()
    {
        {
            lock_guard g(lock);
            done = true;
        }
        changed.notify_all();
    }
    ~Usage() { stop(); }
    J finish()
    {
        auto end = snapshot();
        stop();
        monitor.get();
        sample(end);
        double total = 0;
        J result;
        for (auto &kv : end) {
            Num ticks = 0;
            for (auto &proc : kv.second)
                ticks += proc.second.first - start.at(kv.first).at(proc.first).first;
            double ms = 1000. * ticks / sysconf(_SC_CLK_TCK);
            total += ms;
            result["roles"][kv.first] = obj({{"cpu_ms", ms}, {"peak_rss_bytes", peaks[kv.first]}});
        }
        result["cpu_ms"] = total;
        result["peak_rss_bytes"] = total_peak;
        return result;
    }
};
Strings fields(Child &child, string kind, size_t count)
{
    auto line = child.line();
    auto parts = split(line);
    require(parts.size() == count && parts[0] == kind,
            "expected " + kind + " from pid " + to_string(child.pid) + ", got " + line);
    return parts;
}
J action(Child &v, int seq)
{
    if (seq)
        send_all(v.in, "\n");
    auto parts = fields(v, "frame", 5);
    require(stoi(parts[1]) == seq, "expected frame " + to_string(seq));
    return obj({{"sequence", seq},
                {"commit_sequence", Json::UInt64(stoull(parts[4]))},
                {"latency_ns", Num(stoll(parts[2]))},
                {"rgba_fnv1a64", parts[3]}});
}
void quit(Child &v)
{
    send_all(v.in, "q");
    deadline = now() + 40;
    v.wait();
    deadline = 1e100;
}
Strings producer(Setup &a, string workload, string uri, string session, fs::path path,
                 fs::path fixture)
{
    bool term = workload == "terminal";
    Strings cmd{a.built / (term ? "n2t-term" : "n2t-nvim"),
                "--connect",
                uri,
                "--session",
                session,
                "--width",
                "640",
                "--height",
                "432",
                "--cell-w",
                "10",
                "--cell-h",
                "18"};
    if (term)
        cmd.insert(cmd.end(), {"--shell", fixture, "--cwd", path});
    else
        cmd.insert(cmd.end(), {"--nvim", a.work / "nvim-clean", "--no-cwd-sync"});
    return cmd;
}
Env editor(Setup &a, fs::path fixture = here / "editor.lua")
{
    return {{"BENCH_NVIM", a.nvim}, {"BENCH_EDITOR", fixture}};
}
J trial(Setup &a, Case c, int rep, fs::path path)
{
    auto [workload, link, mode] = c;
    cerr << "Trial " << rep << "  " << workload << " / " << link << " / " << mode << "\n";
    fs::create_directory(path);
    auto sock = path / "n2t.sock", peer = a.built / "peer", cfg = path / "server.lua";
    string uri = "unix://" + sock.string();
    save(cfg, "Config = { server = {} }\n");
    vector<unique_ptr<Child>> children;
    Roles roles;
    auto spawn = [&](string role, Strings cmd, Env env = Env{}) {
        children.push_back(
            make_unique<Child>(cmd, path, env, vector<int>{}, path / (role + ".log")));
        return roles[role] = children.back().get();
    };
    auto server = spawn("server", {a.built / "n2t-server", "--config", cfg, "--socket", sock});
    wait_socket(sock, *server);
    Env remote;
    Child *daemon = nullptr;
    if (a.ssh) {
        remote = a.configure_ssh(path);
        daemon = spawn("sshd", {a.sshd, "-i", "-e", "-f", path / "sshd.conf"});
    }
    unique_ptr<Wan> wan;
    if (link != "local")
        wan = make_unique<Wan>(sock, a, daemon);
    bool raster = workload == "raster";
    auto v = spawn("viewer",
                   {peer, "viewer", wan && !raster ? wan->uri : uri,
                    mode == "draw" ? "draw" : "pixels", workload, a.font},
                   raster ? Env{} : remote);
    if (wan && !raster)
        wan->connect();
    auto source = fields(*v, "session", 2)[1];
    if (mode == "framebuffer") {
        auto fb = spawn("framebuffer", {peer, "framebuffer", uri, source, workload, a.font});
        source = fields(*fb, "session", 2)[1];
    }
    if (raster) {
        spawn("producer", {peer, "raster", wan ? wan->uri : uri, source, mode}, remote);
        if (wan)
            wan->connect();
    } else
        spawn("producer", producer(a, workload, uri, source, path, bin / "terminal"), editor(a));
    J warm;
    for (int i = 0; i <= a.warmup; i++)
        warm = action(*v, i);
    auto boundary = [&](const J &sample) {
        return wan ? wan->boundary(sample["commit_sequence"].asUInt64(), raster) : pair<Num, Num>{};
    };
    auto before = boundary(warm);
    Usage usage(roles);
    J samples = arr();
    for (int i = 1; i <= a.actions; i++)
        samples.append(action(*v, i + a.warmup));
    auto after = boundary(samples[a.actions - 1]);
    auto metrics = usage.finish();
    J wire;
    if (wan) {
        require(after.first > before.first && after.second > before.second,
                "missing traffic in one direction");
        wire = obj({{"toward_server", after.first - before.first},
                    {"from_server", after.second - before.second}});
    }
    quit(*v);
    return obj({{"workload", workload},
                {"link", link},
                {"mode", mode},
                {"repeat", rep},
                {"samples", samples},
                {"usage", metrics},
                {a.ssh ? "ssh_stream_bytes" : "wan_stream_bytes", wire}});
}
using References = map<string, Strings>;
Strings reference(Setup &a, int warm, int count)
{
    auto refs =
        split(command({a.built / "peer", "raster-reference", to_string(warm), to_string(count)}));
    require(int(refs.size()) == count, "incorrect raster reference length");
    return refs;
}
void check_frames(const J &row, References &refs)
{
    auto workload = row["workload"].asString();
    string name = workload + "/" + row["link"].asString() + "/" + row["mode"].asString();
    Strings hashes;
    for (auto &sample : row["samples"])
        hashes.push_back(sample["rgba_fnv1a64"].asString());
    auto &ref = refs.emplace(workload, hashes).first->second;
    require(hashes.size() == ref.size(), "unexpected frame count for " + name);
    for (size_t i = 0; i < ref.size(); i++)
        require(hashes[i] == ref[i], "RGBA mismatch for " + name + " at measured action " +
                                         to_string(i + 1) + ": " + hashes[i] + " != " + ref[i]);
    require(adjacent_find(hashes.begin(), hashes.end()) == hashes.end(),
            "consecutive identical RGBA frames for " + name);
}
J measure(Setup &a, vector<Case> order, function<J(Setup &, Case, int, fs::path)> run = trial)
{
    References refs{{"raster", reference(a, a.warmup, a.actions)}};
    J runs = arr();
    for (int rep = 1; rep <= a.repeats; rep++) {
        int i = 0;
        for (auto &c : order) {
            auto row = run(a, c, rep, a.work / ("r" + to_string(rep) + "-" + to_string(i++)));
            check_frames(row, refs);
            runs.append(row);
        }
        rotate(order.begin(), order.begin() + 1, order.end());
    }
    return runs;
}
string typst(const J &data)
{
    auto &s = data["settings"];
    bool ssh = s.get("ssh", false).asBool();
    int actions = s["actions"].asInt();
    ostringstream out;
    out << R"(#set page(paper: "a4", flipped: true, margin: 15mm)
#set text(size: 9pt)
= n2t P7.2 )"
        << (ssh ? "SSH " : "") << "benchmark\n"
        << s["repeats"].asInt() << " runs per case with " << actions << " measured actions and "
        << s["warmup"].asInt() << " warm-up actions per run. Viewport 640 × 432. Emulated RTT "
        << s["rtt_ms"].asDouble() << " ms and rate " << s["mbps"].asDouble()
        << " Mbit/s per direction.\n\nLatency spans SDK input submission to a complete headless "
           "RGBA frame. ";
    if (ssh)
        out << "CPU and sampled RSS cover workload processes and both SSH endpoints. WAN bytes "
               "count the encrypted OpenSSH stream in both directions between workload boundaries. "
               "SSH control traffic can cross a measurement boundary.";
    else
        out << "CPU and sampled RSS cover server, viewer, producer and any framebuffer adapter. "
               "WAN bytes count forwarded stream payload including n2t framing, excluding TCP/IP "
               "headers.";
    out << R"(

#table(columns: 9, align: (left, left, left, right, right, right, right, right, right),
  table.header([Workload], [Link], [Mode], [p50 ms], [p95 ms], [CPU ms/action], [Peak RSS MiB], [To server B/action], [From server B/action]),
)";
    for (auto &c : cases(ssh)) {
        vector<double> times, cpu;
        double rss = 0;
        Num to = 0, from = 0;
        for (auto &r : data["runs"]) {
            if (r["workload"] != c.workload || r["link"] != c.link || r["mode"] != c.mode)
                continue;
            for (auto &sample : r["samples"])
                times.push_back(sample["latency_ns"].asDouble() / 1e6);
            cpu.push_back(r["usage"]["cpu_ms"].asDouble() / actions);
            rss = max(rss, r["usage"]["peak_rss_bytes"].asDouble());
            auto &wire = r[ssh ? "ssh_stream_bytes" : "wan_stream_bytes"];
            to += wire["toward_server"].asInt64();
            from += wire["from_server"].asInt64();
        }
        auto count = [&](Num n) {
            return c.link == "local" ? string("—")
                                     : to_string(llrint(double(n) / cpu.size() / actions));
        };
        out << "  [" << c.workload << "], [" << c.link << "], [" << c.mode << "], [" << fixed
            << setprecision(3) << ::rank(times, 50) << "], [" << ::rank(times, 95) << "], ["
            << setprecision(2) << median(cpu) << "], [" << rss / 1048576 << "], [" << count(to)
            << "], [" << count(from) << "],\n";
    }
    out << R"()

Latency percentiles pool action samples across runs. CPU is the median run value. RSS is the largest sampled process-tree sum. Stream bytes are the mean per action.

Text cases place the viewer across the link. Raster cases place the producer across the link to measure upload traffic while the viewer stays local. Per-action samples, run totals, per-role CPU and RSS, and environment metadata are recorded in the accompanying JSON.
)";
    return out.str();
}
void publish(Setup &a, const J &data)
{
    string title = a.ssh ? "p7.2-ssh-benchmark" : "p7.2-benchmark";
    auto typ = a.work / (title + ".typ");
    save(typ, typst(data));
    save(a.work / (title + ".json"), json(data));
    command({"typst", "compile", "--root", a.work, typ, a.work / (title + ".pdf")});
    if (a.output.empty()) {
        string p = "/tmp/n2t-bench-results-XXXXXX";
        require(mkdtemp(p.data()), "mkdtemp failed");
        a.output = p;
    }
    fs::create_directories(a.output);
    for (string ext : {".json", ".typ", ".pdf"}) {
        string name = title + ext;
        auto stage = a.output / ("." + name + ".XXXXXX");
        auto path = stage.string();
        FD f(mkstemp(path.data()));
        try {
            send_all(f, file(a.work / name));
            checked(fchmod(f, 0644));
            fs::rename(path, a.output / name);
        } catch (...) {
            fs::remove(path);
            throw;
        }
    }
    cout << "Results written to " << a.output.string() << "\n";
}
J draw(Setup &a, string workload, int count, fs::path fixture)
{
    Pipe links[4];
    vector<int> fds = {links[0].rd, links[1].wr, links[2].rd, links[3].wr};
    Strings args{a.built / "pipe-server"};
    for (int fd : fds)
        args.push_back(to_string(fd));
    Child daemon(args, a.work, {}, fds, a.work / "server.log");
    fields(daemon, "ready", 1);
    auto uri = [&](int i) {
        return "pipes:" + to_string(links[i + 1].rd) + "," + to_string(links[i].wr);
    };
    Child v({a.built / "peer", "viewer", uri(0), "draw", workload, a.font}, a.work, {},
            {links[1].rd, links[0].wr}, a.work / "viewer.log");
    auto session = fields(v, "session", 2)[1];
    Child plugin(producer(a, workload, uri(2), session, a.work, fixture), a.work,
                 editor(a, fixture), {links[3].rd, links[2].wr}, a.work / "producer.log");
    for (auto &pipe : links) {
        pipe.rd.reset();
        pipe.wr.reset();
    }
    J frames = arr();
    for (int i = 0; i <= count; i++)
        frames.append(action(v, i));
    quit(v);
    return frames;
}
} // namespace
int wrapper_main(int argc, char **argv)
{
    bool ssh = fs::path(argv[0]).filename() == "ssh";
    Strings cmd = ssh ? Strings{getenv_or("BENCH_SSH"), "-F", getenv_or("BENCH_SSH_CONF")}
                      : Strings{getenv_or("BENCH_NVIM"),
                                "-u",
                                getenv_or("BENCH_EDITOR"),
                                "-i",
                                "NONE",
                                "-n",
                                "--noplugin"};
    for (int i = 1; i < argc; i++)
        cmd.push_back(argv[i]);
    vector<char *> av;
    for (auto &s : cmd)
        av.push_back(s.data());
    av.push_back(nullptr);
    checked(execv(av[0], av.data()));
    return 127;
}
int run_main(int argc, char **argv)
{
    Args args(argc, argv, "[options]", "ssh",
              "actions warmup repeats rtt-ms mbps jobs nvim font ghostty-prefix output sshd");
    valid(args.pos.empty(), "unexpected positional arguments");
    Setup a;
    a.actions = args.integer("actions", 30);
    a.warmup = args.integer("warmup", 6);
    a.repeats = args.integer("repeats", 3);
    a.rtt = args.real("rtt-ms", 40);
    a.rate = args.real("mbps", 20);
    a.jobs = args.integer("jobs", min(4L, max(1L, sysconf(_SC_NPROCESSORS_ONLN))));
    valid(a.actions > 0 && a.warmup >= 0 && Num(a.actions) + a.warmup < 100000 && a.repeats > 0 &&
              a.jobs > 0 && a.rtt >= 0 && a.rtt <= 2000 && a.rate >= .5 && a.rate <= 10000,
          "require positive actions/repeats/jobs, actions+warmup < 100000, RTT between 0 and 2000 "
          "ms and rate between 0.5 and 10000 Mbit/s");
    a.nvim = which(args.get("nvim", "nvim"));
    a.ghost = args.get("ghostty-prefix", a.ghost);
    a.font = args.has("font") ? args.get("font")
                              : trim(command({"fc-match", "-f", "%{file}", "monospace"}));
    valid(fs::is_regular_file(a.font) && !access(a.font.c_str(), R_OK),
          "a readable monospace font is required");
    a.font = fs::canonical(a.font);
    a.ssh = args.has("ssh");
    if (args.has("output"))
        a.output = fs::absolute(args.get("output"));
    else if (a.ssh)
        a.output = "/tmp/n2t-bench-ssh";
    if (a.ssh) {
        a.ssh_client = which("ssh");
        which("ssh-keygen");
        a.sshd = which(args.get("sshd", fs::exists("/usr/sbin/sshd") ? "/usr/sbin/sshd" : "sshd"));
    }
    a.build();
    J settings = obj({{"actions", a.actions},
                      {"warmup", a.warmup},
                      {"repeats", a.repeats},
                      {"rtt_ms", a.rtt},
                      {"mbps", a.rate}});
    if (a.ssh)
        settings["ssh"] = true;
    J data = obj({{"schema", 1},
                  {"settings", settings},
                  {"environment", a.environment()},
                  {"runs", measure(a, cases(a.ssh))}});
    publish(a, data);
    return 0;
}
void test_p72()
{
    bool text = getenv_or("P72_TEXT") == "1";
    Setup a;
    a.ghost = getenv_or("BENCH_GHOSTTY", a.ghost);
    a.build(text);
    auto data = load(archive / "p7.2-benchmark.json");
    int warm = data["settings"]["warmup"].asInt(), actions = data["settings"]["actions"].asInt();
    References live, refs;
    if (text) {
        a.nvim = which("nvim");
        a.font = fs::absolute(getenv_or("P72_FONT", data["environment"]["font"].asString()));
        require(sha(file(a.font)) == data["environment"]["font_sha256"].asString(),
                "archived font mismatch");
        for (string name : {"terminal", "nvim"}) {
            bool term = name == "terminal";
            auto frames =
                draw(a, name, warm + actions, term ? bin / "terminal" : here / "editor.lua");
            for (int i = warm + 1; i <= warm + actions; i++)
                live[name].push_back(frames[i]["rgba_fnv1a64"].asString());
            auto source = file(term ? here / "native/terminal.c" : here / "editor.lua");
            string old = term ? "frame * 4 + row" : "format(frame, frame)";
            auto pos = source.find(old);
            require(pos != string::npos, "missing corruption fixture");
            source.replace(pos, old.size(), term ? "row" : "format(frame, 0)");
            auto fixture = a.work / (term ? "terminal.c" : "editor.lua");
            save(fixture, source);
            if (term) {
                command({"cc", fixture, "-o", a.work / "corrupt"});
                fixture = a.work / "corrupt";
            }
            ostringstream logs;
            auto prev = cerr.rdbuf(logs.rdbuf());
            try {
                expect_error("expected frame", [&] { draw(a, name, 1, fixture); });
            } catch (...) {
                cerr.rdbuf(prev);
                cerr << logs.str();
                throw;
            }
            cerr.rdbuf(prev);
            require(logs.str().find(name + " action 1 text mismatch") != string::npos,
                    "missing text mismatch " + logs.str());
        }
    } else
        cerr << "SKIP live text replay and corruption checks (set P72_TEXT=1)\n";
    for (string stem : {"p7.2-benchmark", "p7.2-ssh-benchmark"}) {
        auto doc = load(archive / (stem + ".json"));
        auto &s = doc["settings"];
        int n = s["actions"].asInt();
        refs["raster"] = reference(a, s["warmup"].asInt(), n);
        if (text)
            require(s["warmup"].asInt() == warm &&
                        doc["environment"]["font_sha256"].asString() == sha(file(a.font)),
                    "archive settings");
        multiset<tuple<string, string, string, int>> expected, actual;
        for (auto &c : cases(s.get("ssh", false).asBool()))
            for (int i = 1; i <= s["repeats"].asInt(); i++)
                expected.emplace(c.workload, c.link, c.mode, i);
        for (auto &r : doc["runs"]) {
            actual.emplace(r["workload"].asString(), r["link"].asString(), r["mode"].asString(),
                           r["repeat"].asInt());
            require(int(r["samples"].size()) == n, "archive count");
            check_frames(r, refs);
            if (live.count(r["workload"].asString()))
                check_frames(r, live);
        }
        require(expected == actual, "archive cases");
        auto rows = [](string text) {
            istringstream input(text);
            string line;
            Strings lines;
            while (getline(input, line))
                if (line.rfind("  [", 0) == 0)
                    lines.push_back(line);
            return lines;
        };
        require(rows(typst(doc)) == rows(file(archive / (stem + ".typ"))),
                "archived table " + stem);
    }
    a.actions = 3;
    a.warmup = 1;
    a.repeats = 1;
    auto stale = reference(a, 0, 3);
    vector<Case> raster;
    for (auto &c : cases(false))
        if (c.workload == "raster")
            raster.push_back(c);
    expect_error("RGBA mismatch for raster/local/dirty-raw at measured action 1:", [&] {
        measure(a, raster, [&](Setup &, Case c, int, fs::path) {
            auto row = obj({{"workload", c.workload}, {"link", c.link}, {"mode", c.mode}});
            for (auto &hash : stale)
                row["samples"].append(obj({{"rgba_fnv1a64", hash}}));
            return row;
        });
    });
}
