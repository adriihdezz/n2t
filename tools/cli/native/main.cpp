#include "cli.hpp"
#include "n2t_log.h"
extern "C" int n2t_server_main(int argc, char **argv);
extern "C" int n2t_bridge_run(const char *path);
extern "C" int n2t_bridge_main(int argc, char **argv);
int main(int argc, char **argv)
{
    using namespace cli;
    if (argc >= 2 && string(argv[1]) == "bridge")
        return n2t_bridge_main(argc - 1, argv + 1);
    std::error_code ec;
    binary = executable_path(argv[0], ec);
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
        if (argc == 3 && string(argv[1]) == "_view") {
            string key = argv[2];
            if (key.size() != 16 || key.find_first_not_of("0123456789abcdef") != string::npos)
                throw runtime_error("invalid window");
            auto path = directory("manager") + "/" + key + "/n2t.sock";
            return n2t_bridge_run(path.c_str());
        }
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
