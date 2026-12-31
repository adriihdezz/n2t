#include "cli.hpp"
#include "pair.hpp"
#include "version.h"
#include "n2t_log.h"
#include "n2t_proto.h"
#include <cctype>
#include <fstream>
#include <sodium.h>
#include <sstream>
#include <sys/utsname.h>

extern "C" int n2t_server_main(int argc, char **argv);
extern "C" int n2t_bridge_run(const char *path);
extern "C" int n2t_bridge_main(int argc, char **argv);

namespace cli
{
static int bridge_window(const string &key)
{
    if (!hex_id(key, 16))
        throw runtime_error("invalid window");
    auto path = directory("manager") + "/" + key + "/n2t.sock";
    return n2t_bridge_run(path.c_str());
}

static string build_id()
{
    std::ifstream file(binary, std::ios::binary);
    crypto_hash_sha256_state hash;
    crypto_hash_sha256_init(&hash);
    char block[16384];
    while (file.read(block, sizeof block) || file.gcount())
        crypto_hash_sha256_update(&hash, reinterpret_cast<unsigned char *>(block), file.gcount());
    if (!file.eof() || file.bad())
        return "unknown";
    unsigned char bytes[crypto_hash_sha256_BYTES];
    crypto_hash_sha256_final(&hash, bytes);
    char hex[17];
    return string("SHA-256 ") + sodium_bin2hex(hex, sizeof hex, bytes, 8);
}

static string operating_system(string name)
{
#ifdef __ANDROID__
    return "Android (" + name + ")";
#else
    std::ifstream release("/etc/os-release");
    string id, version, line;
    while (std::getline(release, line)) {
        auto key = line.substr(0, line.find('=') + 1);
        if (key != "ID=" && key != "VERSION_ID=")
            continue;
        auto value = line.substr(key.size());
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
            value = value.substr(1, value.size() - 2);
        if (value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") == string::npos)
            (key == "ID=" ? id : version) = value;
    }
    return id.empty() ? name : name + " (" + trim(id + " " + version) + ")";
#endif
}

static int report()
{
    struct utsname system{};
    bool known = uname(&system) == 0;
    auto desktop = env("XDG_CURRENT_DESKTOP");
    if (!has({"GNOME", "ubuntu:GNOME", "KDE", "XFCE", "X-Cinnamon", "MATE", "LXQt",
              "sway", "Hyprland", "COSMIC"}, desktop))
        desktop = "unknown";
    bool wayland = !env("WAYLAND_DISPLAY").empty(), x11 = !env("DISPLAY").empty();
    std::ostringstream body;
    body << "## Steps to reproduce\n1. \n\n## Expected behavior\n\n\n## Actual behavior\n\n\n"
         << "## Environment\n- n2t build: " << build_id()
         << "\n- Protocol: " << N2T_VERSION_MAJOR << "." << N2T_VERSION_MINOR
         << "\n- OS: " << operating_system(known ? system.sysname : "unknown")
         << "\n- Kernel: " << (known ? system.release : "unknown")
         << "\n- Architecture: " << (known ? system.machine : "unknown")
         << "\n- Desktop: " << desktop
         << "\n- Display variables: Wayland " << (wayland ? "set" : "unset")
         << ", X11 " << (x11 ? "set" : "unset") << "\n";
    auto text = body.str();
    if (!(std::cout << text << std::flush))
        return 1;
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
        return 0;

    const string issue = "https://github.com/hugoocoto/n2t/issues/new";
#ifdef __APPLE__
    const string opener = "open";
#else
    const string opener = "xdg-open";
    if (!wayland && !x11) {
        std::cerr << "\nCopy the report to " << issue << "\n";
        return 0;
    }
#endif
    std::cout << "\nOpen GitHub with this report prefilled for review? [y/N] " << std::flush;
    string answer;
    if (!std::getline(std::cin, answer) || !has({"y", "Y", "yes", "Yes", "YES"}, trim(answer)))
        return 0;
    string url = issue + "?body=";
    const char *hex = "0123456789ABCDEF";
    for (unsigned char c : text) {
        if (std::isalnum(c))
            url += c;
        else
            url.append({'%', hex[c >> 4], hex[c & 15]});
    }
    try {
        if (wait_child(Process({opener, url}).spawn()) == 0)
            return 0;
    } catch (const std::system_error &) {
    }
    warn("could not open browser. Copy the report to " + issue);
    return 0;
}
} // namespace cli

int main(int argc, char **argv)
{
    using namespace cli;
    if (argc == 2 && string(argv[1]) == "--version") {
        std::cout << "n2t " N2T_CLI_VERSION "\n";
        return 0;
    }
    if (argc >= 2 && string(argv[1]) == "bridge")
        return n2t_bridge_main(argc - 1, argv + 1);
    std::error_code ec;
    binary = executable_path(argv[0], ec);
    if (argc == 2 && string(argv[1]) == "--report")
        return report();
    if (!ec)
        record_binary();
    if (argc >= 3 && string(argv[1]) == "server" && string(argv[2]) == "run")
        return n2t_server_main(argc - 2, argv + 2);
    n2t_log_init("n2t");
    n2t_log_crash_init();
    if (argc == 2 && string(argv[1]) == "_log_stderr") {
        struct stat st{};
        if (fstat(STDIN_FILENO, &st) || !S_ISFIFO(st.st_mode))
            return 1;
        char buf[4096];
        for (;;) {
            ssize_t n = read(STDIN_FILENO, buf, sizeof buf);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                return n < 0;
            n2t_log_write_raw("daemon", buf, n);
        }
    }
    signal(SIGPIPE, SIG_IGN);
    // Session labels are UTF-8 even when SSH has stripped the user's locale.
    init_locale();
    try {
        if (ec)
            throw std::system_error(ec, "cannot locate n2t");
        if (argc >= 2 && string(argv[1]) == "pair")
            return pair_command(Args(argv + 2, argv + argc));
        if (argc >= 2 && string(argv[1]) == "desktop-stdio") {
            string op = "start";
            auto kw = obj({{"desktop", true}, {"_touch_workspace", true}});
            const char *usage = "usage: n2t desktop-stdio [--headless | --new | --attach ID LAUNCH_HEX [--read-only]]";
            if (argc == 2)
                kw["_picker"] = "running";
            else if (argc == 3 && string(argv[2]) == "--headless")
                kw["_picker"] = "headless";
            else if (argc == 3 && string(argv[2]) == "--new") {
                op = "launch";
                kw["_window"] = true;
                kw["program"] = "term";
                kw["args"] = arr();
            } else if ((argc == 5 || (argc == 6 && string(argv[5]) == "--read-only")) &&
                       string(argv[2]) == "--attach") {
                string id = argv[3];
                if (id.empty() || id[0] == '0' || id.size() > 10 ||
                    id.find_first_not_of("0123456789") != string::npos ||
                    std::stoull(id) > UINT32_MAX || !hex_id(argv[4], 32))
                    throw runtime_error(usage);
                op = "attach";
                kw["_window"] = true;
                kw["target"] = id;
                kw["launch_id"] = argv[4];
                kw["read_only"] = argc == 6;
            } else
                throw runtime_error(usage);
            // The local request holds the watched window lease until this process exits.
            auto start = request("", op, kw);
            if (start["_managed"] != true || start["_desktop"] != true || start["_window_lease"] != true)
                throw runtime_error("managed desktop window unavailable");
            return bridge_window(start["window"].asString());
        }
        if (argc == 3 && string(argv[1]) == "_view")
            return bridge_window(argv[2]);
        if (argc == 3 && string(argv[1]) == "_destination")
            return destination(std::stoi(argv[2]));
        if (argc == 3 && string(argv[1]) == "_manager")
            return serve(std::stoi(argv[2]));
        if (argc == 3 && string(argv[1]) == "_ssh_lease")
            return ssh_lease_worker(argv[2]);
        return command(Args(argv + 1, argv + argc));
    } catch (const exception &e) {
        warn(e.what());
        return 1;
    }
}
