#include "common.hpp"
namespace
{
struct Mode {
    Strings cases, fields, sources;
    string harness, wrappers, method;
    bool input, upgrade;
    Mode(bool in, bool up) : input(in), upgrade(up)
    {
        for (auto &name : split("transport crypto ws frame ring compress draw"))
            sources.push_back("libn2t/n2t_" + name + ".c");
        if (in || up)
            sources.push_back("libn2t/n2t_client.c");
        if (in) {
            cases = split("key64 pipe64 full_pipe64 split_full_pipe64 split_drain_pipe64");
            fields = split("readv writev write_eagain written_bytes pending writes_before_read "
                           "bytes_before_read prefilled_bytes reads_at_first_write");
            harness = "inputbench.c";
            wrappers = "-Wl,--wrap=readv,--wrap=writev";
            method = "Uncapped Linux stdio writev. One ready key, step through poll_frame. Fresh "
                     "socket pair, empty pipes or prefilled output pipe. Count writes before first "
                     "readv attempt. Require candidate read first, output pending and write "
                     "progress or EAGAIN on the full pipe. split_full_pipe64 limits readv to one "
                     "byte and requires fewer writes than reads. split_drain_pipe64 drains the "
                     "prefill once on the next read after a blocked write and requires output "
                     "progress before the final read. reads_at_first_write counts readv attempts "
                     "at first successful writev, zero without progress.";
        } else if (up) {
            cases = split("ready whole tail1 tail2 tail3 chunks48 short_read bytewise");
            fields = split(
                "request_bytes header_bytes consumed_bytes chunks readv recv poll peek_eagain");
            harness = "upgradebench.c";
            wrappers = "-Wl,--wrap=poll,--wrap=readv,--wrap=recv,--wrap=n2t_transport_tcp_connect,-"
                       "-wrap=n2t_transport_tcp_dial";
            method = "Time connect_uri with AF_UNIX stdio substituted for TCP dial. Includes "
                     "nonce, request, peer parsing, response construction and delivery on read "
                     "waits or before the first read in ready. Whole response, final 1/2/3 header "
                     "bytes split off, 48-byte or single-byte header chunks, or whole with readv "
                     "capped at the boundary before the final CRLF. Last chunk includes a "
                     "WebSocket binary frame carrying an n2t PONG. Require external readability "
                     "and exact delivery outside timing. Count setup readv, recv and poll "
                     "including failures. peek_eagain counts empty nonblocking peeks. Allow four "
                     "calls per chunk, three if ready, six for the forced short read.";
        } else {
            cases = split("upgrade key0 key64 pipe64");
            fields = split("input_bytes readv poll writev recv peek peek_bytes write_eagain "
                           "written_bytes pending");
            harness = "sdkbench.c";
            wrappers = "-Wl,--wrap=poll,--wrap=readv,--wrap=writev,--wrap=recv";
            method =
                "Linux SDK stdio over preloaded AF_UNIX stream socketpairs for upgrade/key0/key64 "
                "and two pipes for pipe64. Timed linker wrappers count libc calls including "
                "failures. peek is a subset of recv. Limit writev to 1024 bytes. Upgrade times "
                "exchange only, including request send and accept verification, excluding TCP, "
                "DNS, HTTP generation and network delay. Zero-byte request writes count as errors. "
                "Keys time one 10 ms step through poll_frame with 0/65535 text bytes queued. No "
                "peer drain. Pending output is discarded.";
        }
    }
    void build(fs::path dir, fs::path output)
    {
        Strings cmd{"cc", "-O2", "-Ilibn2t", "-Iprotocol", here / harness};
        cmd.insert(cmd.end(), sources.begin(), sources.end());
        cmd.insert(cmd.end(),
                   {"protocol/n2t_proto.c", "-lsodium", "-llz4", "-lzstd", wrappers, "-o", output});
        command(cmd, dir);
    }
};
struct Sample {
    string status;
    Num ns;
    map<string, Num> counts;
    bool failed(const string &name, bool upgrade)
    {
        if (status != "ok")
            return true;
        auto reads = counts.at("readv");
        if (upgrade) {
            auto header = counts.at("header_bytes"), recv = counts.at("recv"),
                 polls = counts.at("poll");
            Num chunks = name == "chunks48"   ? (header + 47) / 48
                         : name == "bytewise" ? header
                         : name == "ready" || name == "whole" || name == "short_read" ? 1
                                                                                      : 2;
            auto budget = 4 * chunks + (name == "ready" ? -1 : name == "short_read" ? 2 : 0);
            return !counts.at("request_bytes") || !header ||
                   counts.at("consumed_bytes") != header || counts.at("chunks") != chunks ||
                   (name != "ready" && !polls) || !(reads + recv) || reads + recv + polls > budget;
        }
        auto writes = counts.at("writev"), blocked = counts.at("write_eagain"),
             written = counts.at("written_bytes"), prior = counts.at("writes_before_read"),
             prefilled = counts.at("prefilled_bytes"), first = counts.at("reads_at_first_write");
        bool progress = written > 0;
        if (name == "full_pipe64" || name == "split_full_pipe64")
            progress = prefilled > 0 && blocked == writes && !written &&
                       (name != "split_full_pipe64" || writes < reads);
        if (name == "split_drain_pipe64")
            progress = prefilled > 0 && blocked > 0 && written > 0 && 1 < first && first < reads;
        return !reads || prior || !writes || !counts.at("pending") || !progress;
    }
};
J measure(fs::path tmp, const Mode &m)
{
    map<string, map<string, vector<Sample>>> rows;
    map<string, string> raw;
    for (int block = 0; block < 10; block++)
        for (int i : {0, 1}) {
            string name = (i ^ (block % 2)) ? "after" : "before";
            auto output = command({tmp / name, "55"});
            istringstream lines(output);
            string line;
            size_t index = 0;
            while (getline(lines, line)) {
                auto f = split(line);
                require(f.size() == 3 + m.fields.size() && f[0] == m.cases[index % m.cases.size()],
                        "unexpected SDK row " + line);
                if (index++ < 5 * m.cases.size())
                    continue;
                raw[name] += line;
                if (!lines.eof())
                    raw[name] += "\n";
                Sample s{f[1], stoll(f[2]), {}};
                for (size_t j = 0; j < m.fields.size(); j++)
                    s.counts[m.fields[j]] = stoll(f[3 + j]);
                if (f[0] == "upgrade" && s.status == "ok" && !s.counts.at("written_bytes"))
                    s.status = "error";
                rows[name][f[0]].push_back(move(s));
            }
            require(index == 55 * m.cases.size(), "unexpected SDK sample count");
        }
    J run;
    for (auto &build : rows) {
        run["samples_sha256"][build.first] = sha(raw[build.first]);
        for (auto &item : build.second) {
            require(item.second.size() == 500, "missing SDK samples");
            auto &r = run[build.first][item.first];
            for (auto &k : split("ok timeout no_delivery error"))
                r[k] = 0;
            vector<double> times;
            map<string, double> sums;
            int failures = 0;
            for (auto &s : item.second) {
                require(r.isMember(s.status), "unknown SDK status");
                r[s.status] = r[s.status].asInt() + 1;
                if (m.input || m.upgrade)
                    failures += s.failed(item.first, m.upgrade);
                if (s.status == "ok") {
                    times.push_back(s.ns);
                    for (auto &f : s.counts)
                        sums[f.first] += f.second;
                }
            }
            if (!times.empty()) {
                r["median_us"] = median(times) / 1000;
                r["p95_us"] = ::rank(times, 95) / 1000;
                for (auto &kv : sums)
                    r[kv.first] = kv.second / times.size();
            }
            if (m.input || m.upgrade)
                r[m.input ? "input_failures" : "upgrade_failures"] = failures;
        }
    }
    return run;
}
} // namespace
int sdk_main(int argc, char **argv)
{
    Args a(argc, argv, "BASELINE_DIR OUTPUT.json [CANDIDATE_DIR] [options]",
           "check-upgrade check-input", "");
    valid(a.pos.size() == 2 || a.pos.size() == 3,
          "expected BASELINE_DIR OUTPUT.json [CANDIDATE_DIR]");
    Mode mode(a.has("check-input"), a.has("check-upgrade"));
    valid(!mode.input || !mode.upgrade, "choose one check");
    J report =
        obj({{"method", mode.method},
             {"attempts_per_case", 500},
             {"write_cap_bytes", mode.input || mode.upgrade ? J() : J(1024)},
             {"queued_text_bytes", mode.upgrade ? 0 : 65535},
             {"step_timeout_ms", mode.upgrade ? 0 : 10},
             {"statistics", "Successful attempts only. Mean counts, bytes and pending fraction. "
                            "Nearest rank p95. Ten alternating blocks of 50 after five warmups. "
                            "Two runs per executable. Sample hashes cover retained stdout lines in "
                            "order per build and run, including status and elapsed ns."}});
    istringstream cc(command({"cc", "--version"}));
    string compiler;
    getline(cc, compiler);
    report["compiler"] = compiler;
    Temp tmp;
    for (string name : {"before", "after"}) {
        auto exe = tmp.path / name;
        mode.build(name == "before"    ? fs::absolute(a.pos[0])
                   : a.pos.size() == 3 ? fs::absolute(a.pos[2])
                                       : root,
                   exe);
        report["executable_sha256"][name] = sha(file(exe));
    }
    auto first = measure(tmp.path, mode);
    for (auto &k : first.getMemberNames())
        report[k] = first[k];
    report["repeat"] = measure(tmp.path, mode);
    auto output = json(report);
    save(a.pos[1], output);
    cout << output;
    for (const J *run : {&report, &report["repeat"]})
        for (auto &name : mode.cases) {
            auto &r = (*run)["after"][name];
            if (r["input_failures"].asInt() || r["upgrade_failures"].asInt() ||
                (name == "upgrade" && r["ok"].asInt() != 500))
                return 1;
        }
    return 0;
}
