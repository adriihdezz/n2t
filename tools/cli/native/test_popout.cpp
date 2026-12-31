#include "destination.cpp"
#include "tabs.cpp"
#undef NDEBUG // Keep the test checks and their setup calls active in release builds.
#include <cassert>

using namespace cli;

static void desktop_actions()
{
    auto commands = n2t_commands_new("test", nullptr);
    assert(commands && n2t_commands_load(commands, "return {leader='C-b',mappings={['desktop.tab.popout']='y',"
                                         "['desktop.persist']=false,['desktop.rename']=''}}",
                                         nullptr, nullptr));
    n2t_command_focus focus{};
    focus.epoch = focus.session_id = focus.launch_id = 1;
    focus.app = "term";
    focus.private_ui = true;
    auto action = [&](const char *id) {
        n2t_command_event event{};
        event.type = N2T_CMD_ACTION;
        event.epoch = 1;
        event.id = id;
        return n2t_commands_event(commands, event).route;
    };
    for (bool ro : {false, true}) {
        focus.read_only = ro;
        n2t_commands_resolve(commands, &focus);
        assert(action("desktop.tab.popout") == N2T_CMD_INVOKE);
        assert(action("desktop.persist") == N2T_CMD_CONSUME);
        assert(action("desktop.rename") == N2T_CMD_CONSUME);
        assert(action("desktop.window.new") == (ro ? N2T_CMD_CONSUME : N2T_CMD_INVOKE));
        assert(action("desktop.tab.9") == N2T_CMD_INVOKE);
        assert(action("desktop.tab.10") == N2T_CMD_CONSUME);
        assert(action("desktop.leader") == N2T_CMD_CONSUME);
        assert(action("term.paste") == N2T_CMD_CONSUME);
        assert(action("desktop.stop") == (ro ? N2T_CMD_CONSUME : N2T_CMD_PROMPT));
        assert(action("modal.confirm") == N2T_CMD_CONSUME);
    }
    focus.epoch++;
    n2t_commands_resolve(commands, &focus);
    assert(action("desktop.tab.popout") == N2T_CMD_CONSUME);
    n2t_commands_free(commands);
}

static void cancel_launch(bool disconnected)
{
    Process child({"sleep", "30"});
    child.supervised = true;
    PendingViewer pending;
    auto pid = pending.pid = child.spawn();
    pending.deadline = now() + 30;
    assert(!pending.confirmed(false, false) && pending.pid == pid);
    if (!disconnected)
        pending.deadline = now() - 1;
    assert(!pending.confirmed(disconnected, false));
    assert(!pending.pid && waitpid(pid, nullptr, WNOHANG) == -1 && errno == ECHILD);
}

int main()
{
    desktop_actions();
    binary = "n2t";
    const string uuid = "0123456789abcdef0123456789abcdef";
    {
        Host::Window target;
        assert(!target.single_tab());
        target.bootstrap = 1;
        assert(target.single_tab() && target.checkpoint >= 0);
        assert(saved_groups(target.checkpoint).empty() && !target.single_tab());
    }
    for (bool ro : {false, true}) {
        for (string failure : {"disconnect", "timeout", "rejection", "invalid"}) {
            Host::Window w;
            w.readonly = ro;
            w.popout_target = "12345 " + uuid;
            assert(!w.prepare_popout("12346 " + uuid + " ro"));
            if (ro) {
                assert(!w.prepare_popout("12345 " + uuid + " rw"));
                assert(w.popout.empty());
            }
            assert(w.prepare_popout("12345 " + uuid + (ro ? " ro" : " rw")));
            assert(w.popout.size() == 41 && w.popout.front() == (ro ? 'R' : 'P'));
            auto launch = popout_process(w.popout.substr(5), ro);
            assert(launch.args[1] == "attach" && launch.args[2] == "12345");
            assert(has(launch.args, "--read-only") == ro && launch.vars.at("N2T_POPOUT_LAUNCH") == uuid);
            w.events = Fd(check(n2t_tmpfd("events")));
            w.sent = w.popout.size();
            w.received = 1;
            w.new_windows = 1;
            if (failure == "disconnect")
                w.drop_events();
            else if (failure == "timeout") {
                w.window_deadline = now() - 1;
                w.step_events(nullptr, obj());
            } else {
                w.received = sizeof w.ack;
                memcpy(w.ack, w.popout.data(), sizeof w.ack);
                w.ack[0] = failure == "rejection" ? 'F' : '?';
                w.acknowledge();
            }
            assert(w.popout_target.empty() && w.popout.empty() && !w.sent && !w.received);
            assert(w.window_seq == 2 && w.new_windows == 1);
            w.sent = w.received = sizeof w.ack;
            w.ack[0] = 'A';
            auto seq = htole32(w.window_seq);
            memcpy(w.ack + 1, &seq, sizeof seq);
            w.acknowledge();
            assert(!w.new_windows && w.window_seq == 3 && !w.sent && !w.received);
        }
    }
    std::map<string, Host::Window> windows;
    for (bool touch : {false, true}) {
        Host::Window w;
        w.touch_workspace = touch;
        w.popout_target = "12345 " + uuid;
        w.window_deadline = now() - 1;
        w.step_events(nullptr, obj());
        assert(w.popout_target.empty() && w.window_seq == 2);
    }
    for (bool expired : {false, true}) {
        Host::Window w;
        w.touch_workspace = true;
        w.popout_target = "12345 " + uuid;
        assert(w.prepare_popout("12345 " + uuid + " rw"));
        w.acknowledge({1, 1}, nullptr, windows);
        assert(!w.popout_target.empty());
        w.sent = 1;
        w.acknowledge({2, 1}, nullptr, windows);
        assert(!w.popout_target.empty() && w.window_seq == 1);
        if (expired) {
            w.window_deadline = now() - 1;
            w.step_events(nullptr, obj());
        } else
            w.acknowledge({1, 0}, nullptr, windows);
        assert(w.popout_target.empty() && !w.sent && w.window_seq == 2);
        w.new_windows = w.sent = 1;
        w.acknowledge({1, 1}, nullptr, windows);
        assert(w.sent && w.new_windows);
        w.acknowledge({2, 1}, nullptr, windows);
        w.acknowledge({2, 1}, nullptr, windows);
        assert(!w.sent && !w.new_windows && w.window_seq == 3);
    }
    {
        int pair[2];
        check(n2t_socketpair(SOCK_STREAM, pair, false));
        PendingViewer pending;
        pending.confirmation = Fd(pair[0]);
        pending.deadline = now() + 30;
        Fd notify(pair[1]);
        string title;
        assert(!accept_title("bad\ntitle", title, notify));
        assert(title.empty() && !readable(pending.confirmation));
        assert(accept_title("attached", title, notify));
        assert(title == "attached\n" && pending.confirmed(false, true));
    }
    cancel_launch(false);
    cancel_launch(true);
    puts("pop-out bridge tests passed");
}
