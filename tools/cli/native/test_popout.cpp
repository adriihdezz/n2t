#include "destination.cpp"
#include "tabs.cpp"
#include <cassert>

using namespace cli;

static void cancel_launch(bool disconnected)
{
    Process child({"sleep", "30"});
    child.supervised = true;
    PendingPopout pending;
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
    binary = "n2t";
    const string uuid = "0123456789abcdef0123456789abcdef";
    for (bool ro : {false, true}) {
        Host::Window target;
        assert(!target.single_tab());
        target.bootstrap = 1;
        assert(target.single_tab() && target.checkpoint >= 0);
        assert(saved_groups(target.checkpoint).empty() && !target.single_tab());

        for (string failure : {"disconnect", "timeout", "rejection", "invalid"}) {
            Host::Window w;
            w.readonly = ro;
            w.popping_out = true;
            if (ro)
                assert(!w.prepare_popout("12345 " + uuid + " rw"));
            assert(w.prepare_popout("12345 " + uuid + (ro ? " ro" : " rw")));
            assert(w.popout.size() == 41 && w.popout.front() == (ro ? 'R' : 'P'));
            auto launch = popout_process(w.popout.substr(5), ro);
            assert(launch.args[1] == "attach" && launch.args[2] == "12345");
            assert(has(launch.args, "--read-only") == ro && launch.vars.at("N2T_POPOUT_LAUNCH") == uuid);
            w.events = Fd(check(n2t_tmpfd("events")));
            w.sent = w.popout.size();
            w.new_windows = 1;
            if (failure == "disconnect")
                w.drop_events();
            else if (failure == "timeout") {
                w.popout_deadline = now() - 1;
                w.step_events(obj());
            } else {
                memcpy(w.ack, w.popout.data(), sizeof w.ack);
                w.ack[0] = failure == "rejection" ? 'F' : '?';
                w.acknowledge();
            }
            assert(!w.popping_out && w.popout.empty() && !w.sent && !w.received);
            assert(w.window_seq == 2 && w.new_windows == 1);
            w.ack[0] = 'A';
            auto seq = htole32(w.window_seq);
            memcpy(w.ack + 1, &seq, sizeof seq);
            w.acknowledge();
            assert(!w.new_windows && w.window_seq == 3);
        }
    }
    cancel_launch(false);
    cancel_launch(true);
    puts("pop-out bridge tests passed");
}
