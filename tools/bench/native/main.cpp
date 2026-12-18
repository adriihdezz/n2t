#include "common.hpp"
int wrapper_main(int, char **);
int main(int argc, char **argv)
try {
    signal(SIGPIPE, SIG_IGN);
    bin = fs::canonical("/proc/self/exe").parent_path();
    string name = fs::path(argv[0]).filename();
    if (name == "ssh" || name == "nvim-clean")
        return wrapper_main(argc, argv);
    if (name == "test_bench") {
        test_path();
        test_replay();
        test_p72();
        cout << "PASS native benchmarks\n";
        return 0;
    }
    map<string, int (*)(int, char **)> programs = {
        {"pathbench", path_main},     {"fanout", fanout_main}, {"zstd_replay", replay_main},
        {"smoke_bridge", smoke_main}, {"run", run_main},       {"sdkbench", sdk_main},
        {"codec_compare", codec_main}};
    return programs.at(name)(argc, argv);
} catch (const invalid_argument &e) {
    cerr << e.what() << "\n";
    return 2;
} catch (const exception &e) {
    cerr << e.what() << "\n";
    return 1;
}
