#pragma once
#include "catalog.hpp"
#include "n2t_client.h"
namespace cli
{
using Transport = std::unique_ptr<n2t_transport, decltype(&n2t_transport_destroy)>;
inline n2t_string wire_text(const string &s)
{
    return {s.data(), uint32_t(s.size())};
}
inline string unpack(n2t_string s)
{
    return string(s.data, s.len);
}
inline uint64_t number(const string &s)
{
    return std::stoull(digest(s).substr(0, 16), nullptr, 16) | 1;
}
inline Fd receive_fd(n2t_transport *source)
{
    int fd = -1;
    if (n2t_transport_recv_fd(source, &fd) != 1)
        throw runtime_error("management admission failed");
    return Fd(fd);
}
inline Transport unix_channel(Fd fd)
{
    Transport t(n2t_transport_unix_from_fd(fd), n2t_transport_destroy);
    if (!t)
        check(-1);
    fd.fd = -1;
    return t;
}
inline Transport channel(Fd socket)
{
    auto t = unix_channel(std::move(socket));
    int fd = n2t_transport_get_fd(t.get());
    check(fcntl(fd, F_SETFL, 0));
    timeout(fd, 15);
    return t;
}
} // namespace cli
