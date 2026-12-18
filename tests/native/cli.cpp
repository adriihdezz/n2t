#include "smoke.hpp"
#include "n2t_client.h"
#include <cerrno>
#include <csignal>
#include <sys/stat.h>

namespace smoke
{
static string required(const char *key)
{
    CHECK(getenv(key));
    return getenv(key);
}

// Installed as n2t-gui in isolated CLI tests. Signal readiness only after a real frame.
void viewer(const Args &args)
{
    auto option = [&](string key) {
        auto pos = std::find(args.begin(), args.end(), key);
        CHECK(pos != args.end() && ++pos != args.end());
        return *pos;
    };
    bool ro = std::find(args.begin(), args.end(), "--read-only") != args.end();
    bool ssh = getenv("EXIT_REASON");
    auto name = option("--session");
    auto uri = option("--connect");
    string control;
    if (ssh) {
        CHECK(args.at(0) == "--connect" && args.at(2) == "--session" && args.at(3) == name);
        CHECK(uri == "ssh://n2t-smoke" || uri.rfind("ssh://n2t-smoke/n2t _view ", 0) == 0);
    } else {
        CHECK(uri == "unix://" ||
              uri.rfind("unix://" + required("XDG_RUNTIME_DIR") + "/n2t-manager-", 0) == 0);
        CHECK(name == required("N2T_TARGET"));
        CHECK(required("N2T_PROGRAM") == "term" && required("N2T_HOST").empty());
        control = required("SMOKE_CONTROL");
        Row details;
        details["read_only"] = ro;
        for (auto key : {"N2T_PREFIX", "N2T_TARGET", "N2T_TAB_SOCKET", "N2T_TABS"})
            if (getenv(key))
                details[key] = getenv(key);
        write_file(control + ".env", details.toStyledString());
    }
    std::unique_ptr<n2t_client, decltype(&n2t_client_destroy)> client(
        n2t_client_connect_uri(uri.c_str(), nullptr), n2t_client_destroy);
    auto c = client.get();
    CHECK(c);
    CHECK(!n2t_client_handshake(c, ssh && ro ? N2T_CLIENT_ROLE_SPECTATOR : N2T_CLIENT_ROLE_VIEWER,
                                N2T_CAP_DRAW_LIST | (ssh ? 0 : N2T_CAP_SHARING),
                                ssh ? "ssh-smoke" : "smoke"));
    n2t_header h{};
    const uint8_t *data;
    size_t size;
    auto receive = [&] {
        int fd = -1;
        CHECK(n2t_client_step(c, 5000) == 1);
        CHECK(n2t_client_poll_frame(c, &h, &data, &size, &fd) == 1);
        CHECK(fd == -1 && h.opcode != N2T_OP_ERROR);
    };
    CHECK(!n2t_client_session_list(c));
    receive();
    n2t_session_list_reply reply{};
    CHECK(h.opcode == N2T_OP_SESSION_LIST_REPLY &&
          n2t_decode_session_list_reply(&reply, data, size) == int(size));
    auto list = reply.sessions;
    n2t_session_info session{};
    for (;;) {
        int n = n2t_decode_session_info(&session, list.data, list.len);
        CHECK(n > 0);
        if (string(session.name.data, session.name.len) == name)
            break;
        CHECK(!ssh);
        list.data += n;
        list.len -= n;
    }
    CHECK(!n2t_client_session_attach(c, session.session_id, ro));
    do {
        receive();
    } while (h.opcode != N2T_OP_FRAME_COMMIT);
    n2t_frame_commit commit{};
    CHECK(n2t_decode_frame_commit(&commit, data, size) == int(size));
    CHECK(!n2t_client_frame_ack(c, h.target_id, commit.sequence, 1));
    CHECK(!n2t_client_flush(c, 5000));
    string reason;
    if (ssh) {
        CHECK(!n2t_client_session_detach(c, session.session_id));
        CHECK(!n2t_client_flush(c, 5000));
        client.reset();
        reason = required("EXIT_REASON");
        std::cout << session.session_id << (ro ? " True " : " False ") << reason << "\n";
    } else {
        write_file(control + ".ready");
        wait_for([&] { return fs::exists(control) && !(reason = read_file(control)).empty(); },
                 "viewer command", 30);
        if (reason == "crash")
            raise(SIGKILL);
    }
    write_file(required("N2T_CLOSE_FILE"), reason);
}

struct View {
    Process &proc;
    string control;
    Row details() { return json(read_file(control + ".env")); }
    void close(string reason = "close")
    {
        write_file(control, reason);
        CHECK((proc.wait(5) != 0) == (reason == "crash"));
    }
};
struct Local : Fixture {
    Path socket = root / "n2t.sock";
    Local()
    {
        env = environment(root);
        install_cli();
        for (auto name : {"n2t-server", "n2t-term"})
            fs::create_symlink(build / name, root / name);
    }
    View open(const Args &args)
    {
        auto path = (cwd / to_string(children.size())).string();
        env["SMOKE_CONTROL"] = path;
        auto &p = launch(args);
        env.erase("SMOKE_CONTROL");
        wait_for(
            [&] {
                p.alive();
                return fs::exists(path + ".ready");
            },
            "terminal frame", 10);
        return {p, path};
    }
    vector<Path> history_files()
    {
        vector<Path> history;
        for (auto &dir : fs::directory_iterator(root))
            if (dir.path().filename().string().find("n2t-manager-") == 0 && dir.is_directory())
                for (auto &item : fs::directory_iterator(dir))
                    if (item.path().filename().string().find("writer-") == 0 ||
                        item.path().filename().string().find("reader-") == 0)
                        history.push_back(item.path());
        return history;
    }
    void unavailable(const Args &args, string message = "no closed app viewer")
    {
        auto result = run(cli + args, env, cwd, 5, false);
        if (!result.status || !has(result.err, message))
            fail("expected " + message + ", received " + result.err);
    }
};
void cli_tests()
{
    test("failed launches release new rooms", [] {
        Local f;
        auto &server = f.start({f.root / "n2t-server", "--socket", f.socket, "--max-sessions", "3"});
        wait_for([&] { return fs::is_socket(f.socket); }, "capped server");
        server.alive();
        for (string mode : {"temporary", "persistent", "detach"}) {
            f.unavailable({"term", "--" + mode, "--name", mode, "--shell", "/bin/false"},
                          "term exited during startup");
            CHECK(f.sessions().empty());
        }
        f.command({"term", "--detach", "--name", "fresh"});
        auto row = f.term(0, true, "fresh");
        auto first = f.open({"attach", "fresh"});
        auto second = f.open({"attach", row["id"].asString(), "--read-only"});
        f.unavailable({"term", "--detach", "--name", "fresh"}, "session already exists");
        f.unavailable({"term", "--detach", "--name", "other", "--shell", "/bin/false"},
                      "term exited during startup");
        CHECK(f.term(2, true, "fresh")["launch_id"] == row["launch_id"]);
        second.close();
        first.close();
        f.command({"stop", "fresh"});
        f.unavailable({"term", "--detach", "--name", "fresh", "--shell", "/bin/false"},
                      "term exited during startup");
        f.command({"term", "--detach", "--name", "fresh"});
        auto next = f.term(0, true, "fresh");
        CHECK(next["id"] == row["id"] && next["launch_id"] != row["launch_id"]);
        f.command({"term", "--detach", "--name", "second"});
        f.command({"term", "--detach", "--name", "third"});
        f.unavailable({"term", "--detach", "--name", "fourth"},
                      "n2t-server error " + to_string(-ENOSPC));
        CHECK(f.sessions().size() == 3);
    });
    test("cold start and last close", [] {
        Local f;
        CHECK(f.command({"server", "status"}) == "stopped");
        CHECK(f.sessions().empty() && !fs::exists(f.socket));
        auto first = f.open({"term"});
        CHECK(f.command({"server", "status"}) == "running" && fs::is_socket(f.socket));
        auto row = f.term(1, false);
        auto second = f.open({"attach", row["id"].asString(), "--read-only"});
        f.term(2, false, row["name"].asString());
        first.close();
        f.term(1, false, row["name"].asString());
        second.close();
        CHECK(f.sessions().empty());
    });
    test("UTF-8 session names", [] {
        Local f;
        f.env["LC_ALL"] = "C";
        for (auto bad : {"", "  ", "a\tb", "a\nb", "\xc3", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80"})
            f.unavailable({"term", "--detach", "--name", bad}, "invalid session name");
        f.unavailable({"term", "--detach", "--name", "123"}, "reserved for IDs");
        string name = "café 猫 🚀";
        auto view = f.open({"term", "--name", name});
        CHECK(json(view.details()["N2T_TABS"].asString())[0] == name);
        view.close();
        auto row = f.term(0, true, name);
        CHECK(has(f.command({"list"}), name));
        f.open({"attach", name}).close();
        f.command({"pin", name, "--name", "東京"});
        CHECK(f.term(0, true, "東京")["id"] == row["id"]);
        f.command({"stop", "東京"});
        CHECK(f.sessions().empty());
    });
    test("named reconnect and stop", [] {
        Local f;
        f.open({"term", "--name", "work"}).close();
        auto row = f.term(0, true, "work");
        auto view = f.open({"attach", "work"});
        CHECK(f.term(1, true, "work")["id"] == row["id"]);
        view.close();
        f.term(0, true, "work");
        f.command({"stop", row["id"].asString()});
        CHECK(f.sessions().empty());
    });
    test("detach and pin", [] {
        Local f;
        f.open({"term"}).close("detach");
        auto row = f.term(0, true);
        auto view = f.open({"attach", row["name"].asString()});
        f.command({"unpin", row["name"].asString()});
        f.term(1, false);
        f.command({"pin", row["id"].asString()});
        view.close();
        f.term(0, true);
    });
    test("crash grace", [] {
        Local f;
        f.open({"term", "--timeout", "3"}).close("crash");
        auto row = f.term(0, false);
        CHECK(row["expires_in"].isUInt64() && row["expires_in"].asUInt64() <= 3);
        CHECK(has(f.command({"list"}), "s left)"));
        auto view = f.open({"attach", row["name"].asString()});
        CHECK(!f.single().isMember("expires_in"));
        sleep_for(3200ms);
        CHECK(f.term(1, false)["id"] == row["id"]);
        auto start = Clock::now();
        view.close("crash");
        f.term(0, false);
        wait_for([&] { return f.sessions().empty(); }, "temporary terminal survived grace", 6);
        CHECK(Clock::now() - start >= 3s);
    });
    test("crash with another viewer open", [] {
        Local f;
        auto first = f.open({"term", "--timeout", "3"});
        auto row = f.term(1, false);
        auto second = f.open({"attach", row["name"].asString(), "--read-only"});
        f.term(2, false);
        first.close("crash");
        f.term(1, false);
        sleep_for(3200ms);
        second.proc.alive();
        CHECK(f.term(1, false)["launch_id"] == row["launch_id"]);
        second.close();
        CHECK(f.sessions().empty());
    });
    test("shutdown", [] {
        Local f;
        f.command({"term", "--detach", "--name", "service"});
        f.term(0, true, "service");
        CHECK(f.command({"shutdown"}) == "stopped");
        CHECK(f.command({"server", "status"}) == "stopped");
        CHECK(f.sessions().empty() && !fs::exists(f.socket));
    });
}
void continue_tests()
{
    test("no history", [] {
        Local f;
        f.unavailable({"-c"});
        CHECK(!fs::exists(f.socket));
        auto view = f.open({"term"});
        f.unavailable({"--continue"});
        view.close("crash");
        f.unavailable({"-c"});
        f.unavailable({"-c", "picker"}, "cannot be combined");
    });
    test("spectator close does not record relaunch", [] {
        Local f;
        auto view = f.open({"term", "--temporary", "--read-only"});
        CHECK(view.details()["read_only"] == true);
        view.close();
        CHECK(f.sessions().empty());
        CHECK(f.history_files().empty());
        f.unavailable({"--continue"});
    });
    test("relaunch after restart", [] {
        Local f;
        auto shell = f.root / "test-shell";
        write_file(shell, "#!/bin/sh\npwd >> \"$HOME/dirs\"\nexec /bin/sh\n", true);
        auto view = f.open({"term", "--name", "one", "--temporary", "--prefix", "M-a", "--shell", shell,
                            "--timeout", "9"});
        auto original = f.term(1, false);
        f.command({"pin", "one", "--name", "renamed"});
        f.command({"unpin", "renamed"});
        view.close();
        CHECK(f.sessions().empty());
        auto history = f.history_files();
        CHECK(history.size() == 1);
        struct stat st{};
        CHECK(!stat(history[0].c_str(), &st) && (st.st_mode & 0777) == 0600);
        auto record = read_file(history[0]);
        auto data = reinterpret_cast<const uint8_t *>(record.data());
        n2t_session_history_reply row{};
        int pos = n2t_decode_session_history_reply(&row, data, record.size());
        CHECK(pos > 0 && row.kind == N2T_HISTORY_KIND_RELAUNCH && row.mode == N2T_VIEW_MODE_WRITER);
        CHECK(string(row.prefix.data, row.prefix.len) == "M-a");
        n2t_session_launch relaunch{};
        CHECK(n2t_decode_session_launch(&relaunch, data + pos, record.size() - pos) ==
              int(record.size()) - pos);
        CHECK(relaunch.grace_seconds == 9);
        f.command({"shutdown"});
        f.cwd = f.root / "other";
        fs::create_directory(f.cwd);
        auto resumed = f.open({"--continue"});
        f.cwd = f.root;
        CHECK(resumed.details()["read_only"] == false && resumed.details()["N2T_PREFIX"] == "M-a");
        CHECK(lines(read_file(f.root / "dirs")) == Args{f.root, f.root});
        CHECK(f.term(1, false, "renamed")["launch_id"] != original["launch_id"]);
        resumed.close();
        CHECK(f.sessions().empty());
    });
    test("live and stop", [] {
        Local f;
        f.open({"term", "--name", "work"}).close();
        auto first = f.term(0, true);
        auto view = f.open({"-c"});
        CHECK(f.term(1, true)["launch_id"] == first["launch_id"]);
        f.command({"stop", "work"});
        view.close();
        f.command({"term", "--detach", "--name", "work"});
        f.unavailable({"--continue"}, "no longer running");
        f.term(0, true, "work");
    });
    test("host scope", [] {
        Local f;
        f.open({"term", "--name", "local"}).close();
        write_file(f.root / "ssh", "#!/bin/sh\nexec n2t _rpc\n", true);
        f.env["PATH"] = f.root.string() + ":" + f.env["PATH"];
        f.unavailable({"--host", "dev", "-c"});
        f.unavailable({"--continue", "--host", "other"});
    });
    test("group detach", [] {
        Local f;
        auto view = f.open({"term", "--name", "first"});
        f.env["N2T_TAB_SOCKET"] = view.details()["N2T_TAB_SOCKET"].asString();
        f.command({"term", "--name", "second"});
        f.env.erase("N2T_TAB_SOCKET");
        f.unavailable({"-c"});
        view.close("detach");
        auto resumed = f.open({"--continue"});
        auto info = resumed.details();
        CHECK(info["N2T_TARGET"] == "second");
        CHECK(json(info["N2T_TABS"].asString()) == json(R"(["first","second"])"));
        CHECK(viewers(f.sessions()) == vector<int>{1, 1});
        resumed.close();
    });
}
} // namespace smoke
