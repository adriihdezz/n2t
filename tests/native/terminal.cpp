#include "display.hpp"

namespace smoke
{
struct Terminal : Fixture {
    Path input = root / "input";
    Args gui;
    void wait(std::function<bool()> condition, string message)
    {
        wait_for(
            [&] {
                for (auto &p : children)
                    p->alive();
                return condition();
            },
            message, 6);
    }
    Terminal()
    {
        if (wayland)
            compositor();
        fs::create_directory(root / "listing");
        for (auto file : {"alpha", "beta", "gamma"})
            write_file(root / "listing" / file);
        write_file(root / "shell", R"sh(#!/bin/sh
echo $$ >> shells
cd listing || exit 1
printf '\033[48;2;0;255;0mREADY\033[0m\r\n'
while printf '> ' && IFS= read -r line; do
    echo $$ >> ../receivers
    printf '%s\n' "$line" >> ../input
    if [ "$line" = clip ]; then
        printf '\033]52;c;Y2xpcA==\007'
    fi
    if [ "$line" = ls ]; then
        printf '\033[48;2;255;0;0m'
        ls -1
        printf '\033[0m'
        # Force the prompt into a later PTY read and draw-list update.
        while [ ! -e ../resume ]; do sleep .02; done
    fi
done
)sh",
                   true);
        Path socket = root / "test.sock";
        start({build / "n2t-server", "--socket", socket});
        wait([&] { return fs::is_socket(socket); }, "server socket");
        Args args = {
            "--connect", "unix://" + socket.string(), "--session", "test", "--width", "800", "--height",
            "480"};
        start(Args{build / "n2t-term"} + args + Args{"--shell", root / "shell"});
        wait([&] { return fs::exists(root / "shells"); }, "shell start");
        gui = Args{build / "n2t-gui"} + args;
        start(gui);
        wait([] { return pixels(green) > 100; }, "READY line");
    }
    void enter()
    {
        auto previous = read_file(input);
        tap(XK_Return);
        wait([&] { return fs::file_size(input) > previous.size(); }, "Enter");
        auto receivers = lines(read_file(root / "receivers"));
        CHECK(!receivers.empty() && receivers.back() == lines(read_file(root / "shells")).at(0));
        CHECK(read_file(input) == previous + "\n");
    }
};
void terminal_tests()
{
    test("scrollback validation", [] {
        Fixture f;
        for (string value : {"0", "4294967295", "", "-1", "+1", " 1", "1x", "4294967296"}) {
            auto result = run({build / "n2t-term", "--connect",
                               "unix://" + f.root.string() + "/missing.sock", "--scrollback=" + value},
                              f.env, f.cwd, 5, false);
            CHECK(result.status == 1);
            CHECK(has(result.err, "--scrollback") == (value != "0" && value != "4294967295"));
        }
    });
    test("clipboard denial", [] {
        Terminal f;
        type("clip");
        tap(XK_Return);
        f.wait([&] { return fs::exists(f.input) && read_file(f.input) == "clip\n"; },
               "clipboard command");
        f.enter();
        f.enter();
    });
    test("ls retains output", [] {
        Terminal f;
        type("ls");
        tap(XK_Return);
        f.wait([&] { return fs::exists(f.input); }, "shell input");
        CHECK(read_file(f.input) == "ls\n");
        auto listing = [] { return pixels(0xff0000) > 100; };
        f.wait(listing, "ls output");
        write_file(f.root / "resume");
        tap(XK_Return);
        f.wait([&] { return read_file(f.input) == "ls\n\n"; }, "second Enter");
        sleep_for(250ms);
        CHECK(listing() && pixels(green) > 100);
        f.children.pop_back();
        f.start(f.gui);
        f.wait(listing, "listing after reattach");
        CHECK(pixels(green) > 100);
    });
}
} // namespace smoke
