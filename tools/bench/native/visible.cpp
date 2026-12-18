#include "common.hpp"
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <pwd.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <termios.h>

static int responder()
{
    termios t{};
    checked(tcgetattr(0, &t));
    cfmakeraw(&t);
    checked(tcsetattr(0, TCSAFLUSH, &t));
    save("ready", "");
    for (bool red = false;; red = !red) {
        send_all(1,
                 red ? "\033[?25l\033[48;2;255;0;0m\033[2J" : "\033[?25l\033[48;2;0;255;0m\033[2J");
        char key;
        if (read(0, &key, 1) != 1 || key != (red ? 'g' : 'r'))
            return 1;
    }
}

static pid_t start(Strings args, int output = STDERR_FILENO)
{
    auto pid = checked(fork());
    if (!pid) {
        vector<char *> av;
        for (auto &s : args)
            av.push_back(s.data());
        av.push_back(nullptr);
        if (dup2(output, 1) >= 0)
            execvp(av[0], av.data());
        perror(av[0]);
        _exit(127);
    }
    return pid;
}

static Display *private_display()
{
    // FamilyWild, empty address and display number, MIT cookie for this server only.
    string auth("\xff\xff\0\0\0\0\0\x12"
                "MIT-MAGIC-COOKIE-1\0\x10",
                28);
    char cookie[16];
    require(getrandom(cookie, sizeof cookie, 0) == sizeof cookie, "cookie generation failed");
    save("auth", auth.append(cookie, sizeof cookie));
    // Pick a free display >= 100 so Xvfb -displayfd never probes :0 and collides with Xwayland.
    string chosen;
    for (int num = 100; num < 1000; num++) {
        string lock = "/tmp/.X" + to_string(num) + "-lock";
        string sock = "/tmp/.X11-unix/X" + to_string(num);
        if (access(lock.c_str(), F_OK) != 0 && access(sock.c_str(), F_OK) != 0) {
            chosen = ":" + to_string(num);
            break;
        }
    }
    require(!chosen.empty(), "no free Xvfb display");
    Pipe pipe;
    auto pid = start({"Xvfb", chosen, "-displayfd", "1", "-nolisten", "tcp", "-auth",
                      getenv("XAUTHORITY"), "-screen", "0", "1024x768x24"},
                     pipe.wr);
    pipe.wr.reset();
    string name = ":";
    char c;
    while (read_some(pipe.rd, &c, 1) && c != '\n')
        name += c;
    require(name.size() > 1 && name.find_first_not_of("0123456789", 1) == string::npos,
            "Xvfb failed");
    checked(setenv("DISPLAY", name.c_str(), 1));
    auto d = XOpenDisplay(name.c_str());
    require(d, "cannot open Xvfb");
    ucred peer{};
    socklen_t len = sizeof peer;
    checked(getsockopt(ConnectionNumber(d), SOL_SOCKET, SO_PEERCRED, &peer, &len));
    require(peer.pid == pid && peer.uid == getuid(), "unexpected X11 peer");
    return d;
}

static void ssh_fixture(string dir)
{
    auto pw = getpwuid(getuid());
    require(pw, "unknown user");
    for (auto key : {"host", "user"}) {
        auto pid = start({"ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", key});
        int status;
        checked(waitpid(pid, &status, 0));
        require(!status, "ssh-keygen failed");
    }
    fs::create_symlink(bin / "n2t-bridge", "bridge");
    fs::create_symlink(fs::canonical("/proc/self/exe"), "ssh");
    save("known_hosts", "visible " + file("host.pub"));
    save("sshd.conf",
         "HostKey " + dir + "/host\nAuthorizedKeysFile " + dir + "/user.pub\nAllowUsers " +
             pw->pw_name +
             "\nAuthenticationMethods publickey\nUsePAM no\nStrictModes no\nLogLevel "
             "ERROR\nDisableForwarding yes\nPermitTTY no\nPermitUserRC no\nForceCommand " +
             dir + "/bridge --socket " + dir + "/sock\n");
    string sshd = access("/usr/sbin/sshd", X_OK) == 0 ? "/usr/sbin/sshd" : "/usr/bin/sshd";
    save("ssh.conf", "User " + string(pw->pw_name) + "\nProxyCommand " + sshd + " -i -e -f " + dir +
                         "/sshd.conf\nIdentityFile " + dir + "/user\nUserKnownHostsFile " + dir +
                         "/known_hosts\nGlobalKnownHostsFile none\nStrictHostKeyChecking "
                         "yes\nIdentityAgent none\nIdentitiesOnly yes\nBatchMode yes\n");
    checked(setenv("PATH", (dir + ":/usr/bin:/bin").c_str(), 1));
}

static J idle_viewer(pid_t gui)
{
    struct Counters {
        Num ns, switches;
    };
    auto snapshot = [gui] {
        map<fs::path, Counters> tasks;
        for (auto &entry : fs::directory_iterator("/proc/" + to_string(gui) + "/task")) {
            auto path = entry.path();
            auto &c = tasks[path];
            require(bool(ifstream(path / "schedstat") >> c.ns), "missing GUI schedstat");
            ifstream status(path / "status");
            string key;
            while (status >> key && key != "voluntary_ctxt_switches:")
                status.ignore(65536, '\n');
            require(bool(status >> c.switches), "missing GUI voluntary switches");
        }
        return tasks;
    };
    this_thread::sleep_for(chrono::seconds(3));
    auto before = snapshot();
    double start = now();
    this_thread::sleep_for(chrono::seconds(10));
    auto after = snapshot();
    double seconds = now() - start;
    Num ns = 0, switches = 0;
    require(before.size() == after.size(), "GUI thread count changed");
    for (auto &[path, c] : after) {
        auto it = before.find(path);
        require(it != before.end() && c.ns >= it->second.ns && c.switches >= it->second.switches,
                "GUI thread or counters changed unexpectedly");
        ns += c.ns - it->second.ns;
        switches += c.switches - it->second.switches;
    }
    return obj({{"seconds", seconds},
                {"cpu_ms", ns / 1e6},
                {"cpu_pct_one_core", ns / 1e7 / seconds},
                {"voluntary_switches", switches},
                {"voluntary_switches_per_s", switches / seconds}});
}

static void trial(string mode, int n, string dir)
{
    checked(clearenv());
    require(freopen("/dev/null", "r", stdin), "cannot detach stdin");
    for (auto key : {"HOME", "TMPDIR", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME"})
        checked(setenv(key, dir.c_str(), 1));
    checked(setenv("PATH", "/usr/bin:/bin", 1));
    checked(setenv("XAUTHORITY", (dir + "/auth").c_str(), 1));
    checked(setenv("SDL_VIDEO_DRIVER", "x11", 1));
    checked(setenv("SDL_RENDER_DRIVER", "software", 1));
    fs::current_path(dir);
    auto d = private_display();
    Window rootwin = DefaultRootWindow(d), target = rootwin;
    bool direct = mode == "baseline";
    pid_t gui = -1;
    auto paint = [&](unsigned color) {
        auto gc = DefaultGC(d, 0);
        XSetForeground(d, gc, color);
        XFillRectangle(d, rootwin, gc, 510, 382, 4, 4);
    };
    if (direct) {
        XSelectInput(d, rootwin, KeyPressMask);
        paint(0xff00);
    } else {
        string uri = "unix://" + dir + "/sock";
        start({bin / "n2t-server", "--socket", dir + "/sock"});
        while (!fs::is_socket("sock")) {
            remaining(deadline);
            usleep(10000);
        }
        fs::create_symlink(fs::canonical("/proc/self/exe"), "responder");
        start({bin / "n2t-term", "--connect", uri, "--session", "visible", "--shell",
               dir + "/responder"});
        while (!fs::exists("ready")) {
            remaining(deadline);
            usleep(10000);
        }
        if (mode == "ssh") {
            ssh_fixture(dir);
            uri = "ssh://visible";
        }
        gui = start({bin / "n2t-gui", "--connect", uri, "--session", "visible", "--width", "800",
                     "--height", "480"});
    }
    auto pixel = [&]() {
        auto img = XGetImage(d, rootwin, 512, 384, 1, 1, AllPlanes, ZPixmap);
        require(img, "XGetImage failed");
        auto rgb = XGetPixel(img, 0, 0);
        XDestroyImage(img);
        return rgb;
    };
    double end = now() + 8;
    while (pixel() != 0xff00) {
        remaining(end);
        usleep(10000);
    }
    if (!direct) {
        int x, y;
        XTranslateCoordinates(d, rootwin, rootwin, 512, 384, &x, &y, &target);
        require(target, "no viewer");
    }
    XSetInputFocus(d, target, RevertToParent, CurrentTime);
    XSync(d, False);
    J result = obj({{"mode", mode}, {"warmup", 6}});
    if (mode == "idle")
        result["gui_idle"] = idle_viewer(gui);
    vector<double> samples;
    J raw(Json::arrayValue);
    for (int i = 0; i < n + 6; i++) {
        unsigned color = i % 2 ? 0xff00 : 0xff0000;
        auto code = XKeysymToKeycode(d, i % 2 ? XK_g : XK_r);
        require(code && pixel() == (color ^ 0xffff00), "unexpected pre-key pixel");
        if (mode == "idle")
            usleep(300000 + (i * 7919) % 30000);
        double t = now();
        require(XTestFakeKeyEvent(d, code, True, 0) && XTestFakeKeyEvent(d, code, False, 0),
                "XTest failed");
        XFlush(d);
        if (direct) {
            XEvent e;
            XMaskEvent(d, KeyPressMask, &e);
            require(e.type == KeyPress && e.xkey.keycode == code, "wrong key");
            paint(color);
        }
        while (pixel() != color) {
            remaining(t + 2);
            usleep(100);
        }
        double ms = (now() - t) * 1000;
        if (i == 0 && mode == "idle")
            result["first_key_ms"] = ms;
        if (i >= 6) {
            samples.push_back(ms);
            raw.append(ms);
        }
        // Sweep the phase relative to periodic redraws.
        if (mode != "idle")
            usleep(10000 + (i * 7919) % 20000);
    }
    if (gui > 0) {
        kill(gui, SIGTERM);
        checked(waitpid(gui, nullptr, 0));
    }
    XCloseDisplay(d);
    result["samples_ms"] = raw;
    result["median_ms"] = median(samples);
    result["p95_ms"] = ::rank(samples, 95);
    result["p99_ms"] = ::rank(samples, 99);
    result["max_ms"] = ::rank(samples, 100);
    cout << json(result) << flush;
}

static volatile sig_atomic_t interrupted;
static void cancel(int)
{
    interrupted = 1;
}

int main(int argc, char **argv)
try {
    auto name = fs::path(argv[0]).filename();
    if (name == "responder")
        return responder();
    if (name == "ssh") {
        execl("/usr/bin/ssh", "ssh", "-F", "ssh.conf", "-T", "visible", "n2t-bridge", nullptr);
        return 127;
    }
    Args args(argc, argv, "baseline|local|idle|ssh [--samples N]", "", "samples");
    int n = args.integer("samples", 100);
    valid(args.pos.size() == 1 &&
              (args.pos[0] == "local" || args.pos[0] == "baseline" || args.pos[0] == "idle" ||
               args.pos[0] == "ssh") &&
              n >= 1 && n <= 500,
          "expected baseline|local|idle|ssh and 1..500 samples");
    bin = fs::canonical("/proc/self/exe").parent_path().parent_path();
    require(access("/proc/thread-self/children", R_OK) == 0, "Linux procfs required");
    signal(SIGCHLD, SIG_DFL);
    checked(prctl(PR_SET_CHILD_SUBREAPER, 1));
    for (int sig : {SIGINT, SIGTERM, SIGHUP})
        signal(sig, cancel);
    Temp tmp;
    deadline = now() + 45;
    if (args.pos[0] == "idle")
        deadline += 13 + (n + 6) * 0.330;
    auto worker = checked(fork());
    if (!worker) {
        for (int sig : {SIGINT, SIGTERM, SIGHUP})
            signal(sig, SIG_DFL);
        auto dir = exchange(tmp.path, {}); // Only the supervisor removes the directory.
        trial(args.pos[0], n, dir);
        return 0;
    }
    int status = 1;
    double end = deadline + 5;
    while (!interrupted && now() < end && !checked(waitpid(worker, &status, WNOHANG)))
        usleep(10000);
    // PTY and sshd children can leave their process group. Only signal our own unreaped children.
    double stop = now();
    for (;;) {
        int child;
        ifstream children("/proc/thread-self/children");
        while (children >> child)
            kill(child, now() - stop < 1 ? SIGTERM : SIGKILL);
        pid_t result;
        while ((result = waitpid(-1, nullptr, WNOHANG)) > 0) {
        }
        if (result < 0 && errno == ECHILD)
            break;
        require(now() - stop < 3, "cleanup timed out");
        usleep(10000);
    }
    require(!status && !interrupted, "trial failed, interrupted or timed out");
    return 0;
} catch (const exception &e) {
    cerr << e.what() << "\n";
    return 1;
}
