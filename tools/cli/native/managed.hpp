#pragma once
#include "management.hpp"
#include <sodium.h>

namespace cli
{
namespace
{
string hex(n2t_bytes bytes)
{
    string s(bytes.len * 2 + 1, 0);
    sodium_bin2hex(s.data(), s.size(), bytes.data, bytes.len);
    s.pop_back();
    return s;
}
struct Key {
    uint8_t bytes[24];
    n2t_bytes value;
    Key(string s, size_t n) : value{bytes, uint32_t(n)}
    {
        if (s.size() != 2 * n ||
            sodium_hex2bin(bytes, n, s.data(), s.size(), nullptr, nullptr, nullptr))
            throw runtime_error("invalid session identity");
    }
};
J decode_row(n2t_bytes &data)
{
    n2t_managed_info r{};
    int n = n2t_decode_managed_info(&r, data.data, data.len);
    if (n <= 0)
        throw runtime_error("invalid managed session");
    data.data += n;
    data.len -= n;
    J row = obj({{"managed", bool(r.managed)},
                 {"id", r.session_id},
                 {"name", unpack(r.name)},
                 {"program", unpack(r.plugin_id)},
                 {"persistent", bool(r.persistent)},
                 {"viewers", r.viewers},
                 {"launch_id", hex(r.launch_id)}});
    if (r.expiring)
        row["expires_in"] = r.expires_in;
    return row;
}
const J &resolve_session(const J &rows, const string &target)
{
    for (const auto &row : rows)
        if (row["id"].asString() == target)
            return row;
    for (const auto &row : rows)
        if (row["name"] == target)
            return row;
    throw runtime_error("session not found: " + target);
}
struct Failure : runtime_error {
    int code;
    Failure(n2t_mgmt_error e)
        : runtime_error(e.code == N2T_MGMT_CODE_CONFLICT     ? "session already exists"
                        : e.code == N2T_MGMT_CODE_NO_HISTORY ? "no closed app viewer for this host"
                                                             : unpack(e.message)),
          code(e.code)
    {
    }
};
struct Peer {
    std::unique_ptr<n2t_client, decltype(&n2t_client_destroy)> client{nullptr, n2t_client_destroy};
    uint32_t seq = 0, session = 0;
    string uuid, context;
    uint16_t mode = 0;
    bool timed = false, managed = false;
    double deadline = 0;
    n2t_client *get() const { return client.get(); }
    n2t_management_reply reply(int rc)
    {
        if (rc < 0)
            throw std::system_error(-rc, std::generic_category(), "management request");
        if (n2t_client_step(get(), 15000) != 1)
            throw runtime_error("missing management reply");
        n2t_header h{};
        const uint8_t *p;
        size_t len;
        int fd = -1;
        n2t_management_reply m{};
        if (n2t_client_poll_frame(get(), &h, &p, &len, &fd) != 1 ||
            n2t_client_decode_management(&m, &h, p, len)) {
            if (fd >= 0)
                close(fd);
            throw runtime_error("invalid management reply");
        }
        if (h.opcode == N2T_OP_MGMT_ERROR)
            throw Failure(m.mgmt_error);
        return m;
    }
    J list()
    {
        n2t_session_list_managed q{++seq};
        auto data = reply(n2t_client_session_list_managed(get(), &q)).session_snapshot.sessions;
        J rows = arr();
        while (data.len)
            rows.append(decode_row(data));
        return rows;
    }
    J catalog_rows(string priority)
    {
        J rows = arr();
        auto cfg = defaults();
        n2t_catalog_list q{0, 0, 0, wire_text(priority)};
        do {
            q.request_id = ++seq;
            auto page = reply(n2t_client_catalog_list(get(), &q)).catalog_reply;
            if (q.generation && q.generation != page.generation)
                throw runtime_error("catalog changed");
            q.generation = page.generation;
            q.offset = page.next_offset;
            q.priority_id = {};
            for (auto b = page.entries; b.len;) {
                n2t_catalog_item i{};
                int n = n2t_decode_catalog_item(&i, b.data, b.len);
                if (n <= 0)
                    throw runtime_error("invalid catalog");
                b.data += n;
                b.len -= n;
                auto id = unpack(i.plugin_id);
                if (!priority.empty() && id != priority)
                    continue;
                auto r = obj({{"id", id}, {"path", unpack(i.origin)}, {"tier", unpack(i.tier)}});
                if (i.metadata_source.len)
                    r["source"] = unpack(i.metadata_source) == "sidecar" ? "manifest" : "probe";
                if (i.state != N2T_CATALOG_STATE_SELECTED)
                    r["reason"] = unpack(i.diagnostic);
                if (i.descriptor.len) {
                    r["descriptor"] = parse(unpack(i.descriptor));
                    r["revision"] = to_string(q.generation);
                    if (r["descriptor"]["roles"][0] == "app")
                        launch_settings(r["settings"], cfg, id);
                }
                rows.append(r);
            }
        } while (q.offset);
        return rows;
    }
    J view(int rc)
    {
        auto v = reply(rc).session_view_reply;
        auto row = decode_row(v.row);
        managed = row["managed"].asBool();
        uuid = str(row["launch_id"]);
        session = row["id"].asUInt();
        mode = v.mode;
        timed = v.ttl_seconds != 0;
        if (timed)
            deadline = now() + v.ttl_seconds;
        return obj({{"session", row},
                    {"token", hex(v.lease)},
                    {"read_only", mode == N2T_VIEW_MODE_SPECTATOR},
                    {"prefix", unpack(v.prefix)},
                    {"_managed", true}});
    }
    J resume(bool was_live)
    {
        n2t_session_history_get get_history{++seq};
        auto h = reply(n2t_client_session_history_get(get(), &get_history)).session_history_reply;
        if (was_live && h.kind == N2T_HISTORY_KIND_EMPTY)
            throw runtime_error("last closed app is no longer running");
        n2t_session_continue q{++seq, h.revision, h.launch_id, 1};
        return view(n2t_client_session_continue(get(), &q));
    }
    J apply(string op, const J &row, const J &kw, uint16_t access)
    {
        auto id = row["id"].asUInt();
        Key key(str(row["launch_id"]), 16);
        if (op == "attach") {
            n2t_session_attach_managed q{++seq, id, key.value, access};
            return view(n2t_client_session_attach_managed(get(), &q));
        }
        if (op == "stop") {
            n2t_session_stop q{++seq, id, key.value};
            reply(n2t_client_session_stop(get(), &q));
            return obj();
        }
        if (op == "rename" || (op == "pin" && !kw["name"].isNull())) {
            auto name = str(kw["name"]);
            n2t_session_rename q{++seq, id, key.value, wire_text(name)};
            auto data = reply(n2t_client_session_rename(get(), &q)).session_result.row;
            if (op == "rename")
                return obj({{"session", decode_row(data)}});
        }
        uint16_t action = op == "toggle" ? N2T_PERSIST_ACTION_TOGGLE
                          : op == "pin"  ? N2T_PERSIST_ACTION_PIN
                                         : N2T_PERSIST_ACTION_UNPIN;
        n2t_session_set_persist q{++seq, id, key.value, action};
        auto data = reply(n2t_client_session_set_persist(get(), &q)).session_result.row;
        return obj({{"session", decode_row(data)}});
    }
    J launch(const J &kw, string name, uint16_t access)
    {
        auto program = str(kw["program"]), cwd = str(kw["cwd"]);
        auto selected = application(catalog_rows(program), program);
        if (kw.isMember("revision") && kw["revision"] != selected["revision"])
            throw runtime_error("plugin changed, refresh catalog");
        auto grace = kw.get("timeout", selected["settings"].get("timeout", 30));
        if (!grace.isIntegral() || !grace.isUInt())
            throw runtime_error("invalid grace timeout");
        auto grid = kw["grid"];
        if (!grid.isNull() && (!grid.isArray() || grid.size() != 2 ||
                               !std::all_of(grid.begin(), grid.end(), [](auto &v) {
                                   return v.isIntegral() && v.isUInt() && v.asUInt() &&
                                          v.asUInt() <= 65535;
                               })))
            throw runtime_error("invalid cell dimensions");
        if (!kw["args"].isArray())
            throw runtime_error("invalid program arguments");
        vector<uint8_t> argv;
        for (auto &arg : kw["args"]) {
            auto token = str(arg);
            n2t_text_item item{wire_text(token)};
            auto pos = argv.size();
            argv.resize(pos + 4 + token.size());
            if (n2t_encode_text_item(argv.data() + pos, argv.size() - pos, &item) <= 0)
                throw runtime_error("invalid argument");
        }
        auto pin = kw["persistent"];
        if (pin.isNull())
            pin = !kw["name"].isNull() ||
                  selected["settings"]
                      .get("persistent." + program, selected["descriptor"]["default_persistent"])
                      .asBool();
        if (!pin.isBool() || !kw.get("detached", false).isBool())
            throw runtime_error("invalid persistence or detach flag");
        if (kw["detached"] == true)
            access = N2T_VIEW_MODE_NONE;
        n2t_session_launch q{++seq,
                             std::stoull(str(selected["revision"])),
                             wire_text(program),
                             wire_text(name),
                             {argv.data(), uint32_t(argv.size())},
                             wire_text(cwd),
                             uint16_t(grid[0].asUInt()),
                             uint16_t(grid[1].asUInt()),
                             uint8_t(!access || pin.asBool()),
                             access,
                             grace.asUInt()};
        try {
            return view(n2t_client_session_launch(get(), &q));
        } catch (const Failure &e) {
            if (e.code == N2T_MGMT_CODE_EARLY_EXIT) {
                string detail = e.what();
                if (detail == "Provider exited during startup" || !printable(detail))
                    detail.clear();
                throw runtime_error(program + " exited during startup" +
                                    (detail.empty() ? "" : ": " + detail));
            }
            throw;
        }
    }
    J renew(string token, const J &kw)
    {
        if (!timed || kw["launch_id"] != uuid ||
            (kw.isMember("session_id") && kw["session_id"].asUInt() != session) ||
            (kw.isMember("read_only") && kw["read_only"] != (mode == N2T_VIEW_MODE_SPECTATOR)))
            return obj({{"renewed", false}});
        Key id(uuid, 16), lease(token, 24);
        n2t_session_renew q{++seq, session, id.value, lease.value, mode};
        auto v = reply(n2t_client_session_renew(get(), &q)).session_view_reply;
        if (v.mode != mode || hex(v.lease) != token)
            throw runtime_error("lease changed");
        deadline = now() + v.ttl_seconds;
        return obj({{"renewed", true}});
    }
    n2t_session_released release(string token, string reason, const J &kw)
    {
        if (!has({"close", "detach", "lost"}, reason))
            throw runtime_error("invalid release reason");
        Key id(uuid, 16), lease(token, 24);
        auto &meta = kw["queued_history"].isNull() ? kw : kw["queued_history"];
        bool save =
            managed && reason != "lost" && !meta["context"].isNull() && meta["context"] == context;
        string prefix = save ? str(meta["prefix"]) : "";
        uint16_t why = reason == "close"    ? N2T_RELEASE_REASON_CLOSE
                       : reason == "detach" ? N2T_RELEASE_REASON_DETACH
                                            : N2T_RELEASE_REASON_LOST;
        n2t_session_release q{
            ++seq, session,       id.value,          lease.value,
            why,   uint8_t(save), wire_text(prefix), uint8_t(timed && kw["_deferred"] == true)};
        auto result = reply(n2t_client_session_release(get(), &q)).session_released;
        return result;
    }
};
} // namespace
} // namespace cli
