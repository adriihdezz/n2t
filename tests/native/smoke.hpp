#pragma once
#include <json/json.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

namespace smoke
{
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using std::string, std::vector, std::to_string, std::this_thread::sleep_for;
using Clock = std::chrono::steady_clock;
using Path = fs::path;
using Args = vector<string>;
using Env = std::map<string, string>;
using Row = Json::Value;
using Rows = vector<Row>;
extern Path build;
extern bool wayland;

[[noreturn]] inline void fail(string message)
{
    throw std::runtime_error(message);
}
#define CHECK(...)                                                                                     \
    do {                                                                                               \
        if (!(__VA_ARGS__))                                                                            \
            smoke::fail(string(__FILE__) + ":" + std::to_string(__LINE__) + " " #__VA_ARGS__);         \
    } while (0)
inline bool has(const string &s, const string &part)
{
    return s.find(part) != string::npos;
}
inline Args operator+(Args a, const Args &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
string read_file(const Path &path);
void write_file(const Path &path, const string &data = "", bool executable = false);
string trim(string s);
Args lines(const string &s);
Row json(const string &s);
Env environment(const Path &home);
void test(const string &name, const std::function<void()> &body);
void wait_for(const std::function<bool()> &condition, string message, int seconds = 8);

struct Process {
    pid_t pid;
    string name;
    int status = -1;
    Process(const Args &args, const Env &env, const Path &cwd, int out = -1, int err = -1);
    Process(const Process &) = delete;
    ~Process();
    bool running();
    void alive();
    int wait(int seconds = 8);
    void stop();
};
struct Result {
    int status;
    string out, err;
};
Result run(const Args &args, const Env &env, const Path &cwd, int seconds = 10, bool success = true);

struct Fixture {
    Path root, cwd, manager_home;
    Env env;
    Args cli;
    vector<std::unique_ptr<Process>> children;
    Fixture();
    virtual ~Fixture();
    Process &start(const Args &args, int err = -1);
    Process &launch(const Args &args = {}) { return start(cli + args); }
    string command(const Args &args);
    Rows sessions();
    Row single();
    Row term(int viewers, bool persistent, string name = "");
    void install_cli(bool fake_gui = true);
    void compositor();
};
Row changed(Row r, int viewers, bool persistent = true);
vector<int> viewers(const Rows &rows);
bool same(Rows a, Rows b);
void viewer(const Args &args);
void cli_tests();
void continue_tests();
void ssh_tests();
void ssh_loss_test();
void terminal_tests();
void readonly_tests();
void multiview_tests();
void picker_tests();
void tabs_tests();
void open_display();
} // namespace smoke
