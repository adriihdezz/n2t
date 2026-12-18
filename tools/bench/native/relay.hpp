#pragma once
#include "common.hpp"
#include <sys/eventfd.h>
// A bounded queue separates serialization (first byte available on the link)
// from propagation. Each direction has its own clock and backpressure.
struct Direction {
    FD src, dst, wake{eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)};
    mutex lock;
    condition_variable changed;
    Num total = 0;
    double last_read = 0, last_write = 0;
    bool stopping = false, paused = false, finished = false;
    exception_ptr error;
    thread worker;
    function<void(string_view)> record;
    void start(FD from, FD to, double rtt, double mbps, int chunk = 16384)
    {
        src = move(from);
        dst = move(to);
        nonblock(src);
        nonblock(dst);
        worker = thread([=] {
            try {
                forward(rtt / 2000, mbps * 125000, chunk);
            } catch (...) {
                lock_guard g(lock);
                error = current_exception();
            }
            lock_guard g(lock);
            finished = true;
            dst.reset();
            changed.notify_all();
        });
    }
    void forward(double delay, double rate, int chunk)
    {
        deque<pair<double, string>> queue;
        double finish = 0;
        bool eof = false;
        size_t offset = 0;
        unique_lock g(lock);
        while (!stopping) {
            if (eof && queue.empty()) {
                shutdown(dst, SHUT_WR);
                break;
            }
            pollfd p[] = {{wake, POLLIN, 0},
                          {paused || eof || queue.size() >= 256 ? -1 : int(src), POLLIN, 0},
                          {-1, POLLOUT, 0}};
            timespec ts{}, *timeout = nullptr;
            if (!queue.empty()) {
                double left = queue.front().first - now();
                if (left <= 0)
                    p[2].fd = dst;
                else {
                    left = min(60., left);
                    ts.tv_sec = left;
                    ts.tv_nsec = (left - ts.tv_sec) * 1e9;
                    timeout = &ts;
                }
            }
            g.unlock();
            int rc = ppoll(p, 3, timeout, nullptr);
            g.lock();
            if (rc < 0 && errno == EINTR)
                continue;
            checked(rc);
            if (p[0].revents) {
                eventfd_t v;
                eventfd_read(wake, &v);
                continue;
            }
            if (!paused && p[1].revents) {
                char b[16384];
                auto n = read(src, b, chunk);
                if (n < 0) {
                    if (errno != EAGAIN && errno != EINTR)
                        checked(-1);
                } else if (!n)
                    eof = true;
                else {
                    last_read = now();
                    finish = max(finish, last_read) + (rate ? n / rate : 0);
                    queue.emplace_back(finish + delay, string(b, n));
                }
            }
            if (p[2].revents) {
                auto &s = queue.front().second;
                auto n = write(dst, s.data() + offset, s.size() - offset);
                if (n < 0) {
                    if (errno == EAGAIN || errno == EINTR)
                        continue;
                    checked(-1);
                }
                last_write = now();
                total += n;
                if (record)
                    record(string_view(s.data() + offset, n));
                changed.notify_all();
                offset += n;
                if (offset == s.size()) {
                    queue.pop_front();
                    offset = 0;
                }
            }
        }
    }
    void check()
    {
        if (error)
            rethrow_exception(error);
    }
    Num count()
    {
        lock_guard g(lock);
        check();
        return total;
    }
    double stamp(bool input)
    {
        lock_guard g(lock);
        check();
        return input ? last_read : last_write;
    }
    void wait_for(Num n)
    {
        unique_lock g(lock);
        while (total < n) {
            check();
            require(!finished, "relay closed");
            changed.wait_for(g, chrono::milliseconds(remaining(deadline)));
        }
    }
    void pause(bool b)
    {
        lock_guard g(lock);
        paused = b;
        eventfd_write(wake, 1);
    }
    void stop()
    {
        if (worker.joinable()) {
            {
                lock_guard g(lock);
                stopping = true;
                eventfd_write(wake, 1);
            }
            worker.join();
        }
    }
    ~Direction() { stop(); }
};
