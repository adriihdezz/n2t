#include "common.hpp"
Tree tree(int pid)
{
    Tree result;
    vector<int> todo{pid};
    while (!todo.empty()) {
        int id = todo.back();
        todo.pop_back();
        string p = "/proc/" + to_string(id);
        ifstream stat(p + "/stat"), kids(p + "/task/" + to_string(id) + "/children");
        string line;
        if (!getline(stat, line) || !kids)
            continue;
        auto f = split(line.substr(line.rfind(')') + 1));
        if (f.size() < 22)
            continue;
        int child;
        while (kids >> child)
            todo.push_back(child);
        result[{id, stoll(f[19])}] = {stoll(f[11]) + stoll(f[12]),
                                      max(0LL, stoll(f[21])) * sysconf(_SC_PAGESIZE)};
    }
    return result;
}
void Child::stop() noexcept
{
    if (pid <= 0)
        return;
    Tree descendants;
    try {
        descendants = tree(pid);
    } catch (...) {
    }
    auto parent = pid;
    kill(pid, SIGTERM);
    for (int i = 0; i < 200; i++) {
        if (waitpid(pid, &status, WNOHANG) == pid) {
            pid = -1;
            break;
        }
        usleep(10000);
    }
    if (pid > 0) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        pid = -1;
    }
    for (auto &kv : descendants)
        try {
            int id = kv.first.first;
            if (id != parent && tree(id).count(kv.first))
                kill(id, SIGKILL);
        } catch (...) {
        }
}
