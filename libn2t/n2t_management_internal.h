#ifndef N2T_MANAGEMENT_INTERNAL_H
#define N2T_MANAGEMENT_INTERNAL_H

#include "n2t_management.h"
#include <errno.h>

static inline bool n2t_valid_text(n2t_string s)
{
    const unsigned char *p = (const unsigned char *)s.data;
    for (uint32_t i = 0; i < s.len;) {
        unsigned b = p[i++];
        if (!b)
            return false;
        if (b < 128)
            continue;
        if (b < 194 || b > 244)
            return false;
        unsigned n = b < 224 ? 1 : b < 240 ? 2 : 3;
        if (n > s.len - i || (b == 224 && p[i] < 160) || (b == 237 && p[i] >= 160) ||
            (b == 240 && p[i] < 144) || (b == 244 && p[i] >= 144))
            return false;
        while (n--)
            if ((p[i++] & 192) != 128)
                return false;
    }
    return true;
}

static inline bool valid_launch_id(n2t_bytes id)
{
    return id.len == 16 && (id.data[6] & 0xf0) == 0x40 && (id.data[8] & 0xc0) == 0x80;
}

typedef union {
    n2t_catalog_list catalog_list;
    n2t_catalog_refresh catalog_refresh;
    n2t_session_launch session_launch;
    n2t_session_list_managed session_list_managed;
    n2t_session_watch session_watch;
    n2t_session_capture session_capture;
    n2t_session_attach_managed session_attach_managed;
    n2t_session_renew session_renew;
    n2t_session_release session_release;
    n2t_session_rename session_rename;
    n2t_session_set_persist session_set_persist;
    n2t_session_stop session_stop;
    n2t_session_history_get session_history_get;
    n2t_session_continue session_continue;
} n2t_management_request;

typedef struct {
    uint32_t id, session;
    n2t_bytes launch;
    uint64_t caps;
    uint16_t reply;
    n2t_management_request body;
} n2t_request;

static inline bool valid_argv(n2t_bytes args)
{
    while (args.len) {
        n2t_text_item arg;
        int n = n2t_decode_text_item(&arg, args.data, args.len);
        if (n <= 0 || !n2t_valid_text(arg.value))
            return false;
        args.data += n;
        args.len -= n;
    }
    return true;
}

static inline int decode_request(n2t_request *r, uint16_t op, const uint8_t *p, size_t len)
{
    *r = (n2t_request){0};
#define REQUEST(type, feature, response)                                                           \
    n2t_##type *m = &r->body.type;                                                                 \
    if (n2t_decode_##type(m, p, len) != (int)len || !m->request_id)                                \
        return -EPROTO;                                                                            \
    r->id = m->request_id;                                                                         \
    r->caps = N2T_CAP_##feature;                                                                   \
    r->reply = N2T_OP_##response
#define TARGET(type, feature, response)                                                            \
    REQUEST(type, feature, response);                                                              \
    if (!m->session_id || !valid_launch_id(m->launch_id))                                          \
        return -EPROTO;                                                                            \
    r->session = m->session_id;                                                                    \
    r->launch = m->launch_id
    switch (op) {
    case N2T_OP_CATALOG_LIST: {
        REQUEST(catalog_list, CATALOG, CATALOG_REPLY);
        if (!n2t_valid_text(m->priority_id))
            return -EPROTO;
        break;
    }
    case N2T_OP_CATALOG_REFRESH: {
        REQUEST(catalog_refresh, CATALOG, CATALOG_REPLY);
        break;
    }
    case N2T_OP_SESSION_LAUNCH: {
        REQUEST(session_launch, SESSION_LAUNCH, SESSION_VIEW_REPLY);
        if (!n2t_valid_text(m->plugin_id) || !n2t_valid_text(m->name) || !n2t_valid_text(m->cwd) ||
            !valid_argv(m->argv) || m->persistent > 1 || m->mode > N2T_VIEW_MODE_PREVIEW)
            return -EPROTO;
        if (!m->mode)
            r->caps |= N2T_CAP_SESSION_MANAGE;
        break;
    }
    case N2T_OP_SESSION_LIST_MANAGED: {
        REQUEST(session_list_managed, SESSION_LIST, SESSION_SNAPSHOT);
        break;
    }
    case N2T_OP_SESSION_CAPTURE: {
        TARGET(session_capture, TERM_AUTOMATION, SESSION_CAPTURE_REPLY);
        r->caps |= N2T_CAP_SESSION_VIEW;
        if (m->lines > N2T_CAPTURE_LINES || m->scrollback > 1)
            return -EPROTO;
        break;
    }
    case N2T_OP_SESSION_WATCH: {
        REQUEST(session_watch, SESSION_WATCH, SESSION_SNAPSHOT);
        if (m->enable > 1)
            return -EPROTO;
        break;
    }
    case N2T_OP_SESSION_ATTACH_MANAGED: {
        TARGET(session_attach_managed, SESSION_VIEW, SESSION_VIEW_REPLY);
        if (m->mode > N2T_VIEW_MODE_PREVIEW)
            return -EPROTO;
        break;
    }
    case N2T_OP_SESSION_RENEW: {
        TARGET(session_renew, SESSION_VIEW, SESSION_VIEW_REPLY);
        if (m->mode > N2T_VIEW_MODE_PREVIEW || m->lease.len != 24)
            return -EPROTO;
        break;
    }
    case N2T_OP_SESSION_RELEASE: {
        TARGET(session_release, SESSION_VIEW, SESSION_RELEASED);
        if (m->lease.len != 24 || m->reason > N2T_RELEASE_REASON_LOST || m->save_history > 1 ||
            m->deferred > 1 || !n2t_valid_text(m->prefix))
            return -EPROTO;
        if (m->save_history)
            r->caps |= N2T_CAP_SESSION_HISTORY;
        if (m->reason == N2T_RELEASE_REASON_DETACH)
            r->caps |= N2T_CAP_SESSION_MANAGE;
        break;
    }
    case N2T_OP_SESSION_RENAME: {
        TARGET(session_rename, SESSION_MANAGE, SESSION_RESULT);
        if (!n2t_valid_text(m->name))
            return -EPROTO;
        break;
    }
    case N2T_OP_SESSION_SET_PERSIST: {
        TARGET(session_set_persist, SESSION_MANAGE, SESSION_RESULT);
        if (m->action > N2T_PERSIST_ACTION_TOGGLE)
            return -EPROTO;
        break;
    }
    case N2T_OP_SESSION_STOP: {
        TARGET(session_stop, SESSION_MANAGE, SESSION_RESULT);
        break;
    }
    case N2T_OP_SESSION_HISTORY_GET: {
        REQUEST(session_history_get, SESSION_HISTORY, SESSION_HISTORY_REPLY);
        break;
    }
    case N2T_OP_SESSION_CONTINUE: {
        REQUEST(session_continue, SESSION_HISTORY, SESSION_VIEW_REPLY);
        if ((m->launch_id.len && !valid_launch_id(m->launch_id)) || m->allow_relaunch > 1)
            return -EPROTO;
        r->caps |= N2T_CAP_SESSION_VIEW;
        break;
    }
    default:
        return -EPROTO;
    }
#undef TARGET
#undef REQUEST
    return 0;
}

#endif
