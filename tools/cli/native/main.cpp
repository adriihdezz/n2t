#include "cli.hpp"
extern "C" int n2t_server_main(int argc, char **argv);
int main(int argc, char **argv)
{
    using namespace cli;
    std::error_code ec;
    binary = executable_path(argv[0], ec);
    if (!ec)
        record_binary();
    if (argc >= 3 && string(argv[1]) == "server" && string(argv[2]) == "run")
        return n2t_server_main(argc - 2, argv + 2);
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
            auto bridge = binary.parent_path() / "n2t-bridge";
            execl(bridge.c_str(), "n2t-bridge", "--socket", path.c_str(), nullptr);
            if (errno == ENOENT)
                execlp("n2t-bridge", "n2t-bridge", "--socket", path.c_str(), nullptr);
            check(-1, "n2t-bridge");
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
