#include "n2t_client.h"
#include "n2t_compress.h"
#include "n2t_management_internal.h"

#include <fcntl.h>
#include <jni.h>
#include <math.h>
#include <sodium.h>
#include <stdlib.h>
#include <unistd.h>

enum { MAX_SESSIONS = 1024, MAX_SESSION_NAME = 1024 };
enum { MAX_SIDE = 16384, MAX_PIXELS = 4096 * 4096, STEP_FRAMES = 32 };

typedef struct {
    n2t_client *client;
    uint32_t session, root;
    bool read_only, desktop;
    jmethodID configure, draw, raster, embed, remove, destroy, commit, title, policy, caps;
    jmethodID scene, stream, desktop_error;
} viewer;

static bool callbacks(JNIEnv *env, jobject self, viewer *v)
{
    jclass cls = (*env)->GetObjectClass(env, self);
    if (!cls) return false;
#define LOOKUP(field, name, signature) \
    if (!(v->field = (*env)->GetMethodID(env, cls, name, signature))) return false
    LOOKUP(configure, "onConfigure", "(IIIFZ)V");
    LOOKUP(draw, "onDraw", "(I[B)V");
    LOOKUP(raster, "onRaster", "(IIIII[I)V");
    LOOKUP(embed, "onEmbed", "(I[B)V");
    LOOKUP(remove, "onRemove", "(II)V");
    LOOKUP(destroy, "onDestroy", "(I)V");
    LOOKUP(commit, "onCommit", "(I)V");
    LOOKUP(title, "onTitle", "(I[B)V");
    LOOKUP(policy, "onReadOnly", "(Z)V");
    LOOKUP(caps, "onCapabilities", "(Z)V");
    if (v->desktop) {
        LOOKUP(scene, "onDesktopScene", "(I[B)V");
        LOOKUP(stream, "hasDesktopStream", "(I)Z");
        LOOKUP(desktop_error, "onDesktopError", "(I)V");
    }
#undef LOOKUP
    return true;
}

static bool decode_key(JNIEnv *env, jstring input, uint8_t out[32])
{
    if (!input || (*env)->GetStringLength(env, input) != 64 ||
        (*env)->GetStringUTFLength(env, input) != 64) return false;
    char hex[65];
    (*env)->GetStringUTFRegion(env, input, 0, 64, hex);
    bool ok = !(*env)->ExceptionCheck(env) &&
              !sodium_hex2bin(out, 32, hex, 64, NULL, NULL, NULL);
    sodium_memzero(hex, sizeof hex);
    return ok;
}

static void release(viewer *v)
{
    if (!v) return;
    n2t_client_destroy(v->client);
    free(v);
}

static void connection_error(JNIEnv *env, bool secure_setup, const char *error)
{
    if ((*env)->ExceptionCheck(env)) return;
    jclass exception = (*env)->FindClass(env, secure_setup
        ? "org/n2t/android/NativeClient$SecureConnectionException"
        : "java/lang/IllegalStateException");
    if (exception) (*env)->ThrowNew(env, exception, error);
}

JNIEXPORT jlong JNICALL Java_org_n2t_android_NativeClient_nativeConnect(
    JNIEnv *env, jclass cls, jstring host, jint port, jstring pin, jstring psk)
{
    viewer *v = calloc(1, sizeof *v);
    n2t_keypair local;
    uint8_t public_key[32], secret[32];
    bool secure_setup = false;
    const char *error = "Invalid connection settings";
    if (!v || !host || port <= 0 || port > UINT16_MAX ||
        !decode_key(env, pin, public_key) || !decode_key(env, psk, secret)) goto fail;

    jsize len = (*env)->GetStringLength(env, host);
    char address[256] = {0};
    if (!len || len >= (jsize)sizeof address || (*env)->GetStringUTFLength(env, host) != len)
        goto fail;
    (*env)->GetStringUTFRegion(env, host, 0, len, address);
    if ((*env)->ExceptionCheck(env)) goto fail;
    for (int i = 0; i < len; ++i)
        if (address[i] <= ' ' || address[i] == 127) goto fail;

    secure_setup = true;
    error = "Unable to establish a secure connection";
    if (n2t_crypto_keypair(&local)) goto fail;
    n2t_client_crypto keys = {&local, public_key, secret};
    v->client = n2t_client_connect_tcp(address, port, &keys);
    sodium_memzero(&local, sizeof local);
    sodium_memzero(secret, sizeof secret);
    if (!v->client) goto fail;
    return (jlong)(intptr_t)v;

fail:
    sodium_memzero(&local, sizeof local);
    sodium_memzero(secret, sizeof secret);
    release(v);
    connection_error(env, secure_setup, error);
    return 0;
}

JNIEXPORT jlong JNICALL Java_org_n2t_android_NativeClient_nativeFromFd(
    JNIEnv *env, jclass cls, jint fd)
{
    int copy = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    if (copy < 0) return 0;
    n2t_transport *transport = n2t_transport_stdio_open(copy, copy);
    if (!transport) {
        close(copy);
        return 0;
    }
    viewer *v = calloc(1, sizeof *v);
    if (v) v->client = n2t_client_from_transport(transport);
    if (!v || !v->client) {
        n2t_transport_destroy(transport);
        free(v);
        return 0;
    }
    return (jlong)(intptr_t)v;
}

JNIEXPORT void JNICALL Java_org_n2t_android_NativeClient_nativeStart(
    JNIEnv *env, jclass cls, jlong handle, jboolean ssh, jobject desktop)
{
    viewer *v = (viewer *)(intptr_t)handle;
    uint64_t render = N2T_CAP_DRAW_LIST | N2T_CAP_RASTER_TILE | N2T_CAP_COMPOSE | N2T_CAP_REMOTE_REPLAY;
    uint64_t caps = render | N2T_CAP_SHARING | N2T_CAP_RGB8_REPLAY | N2T_CAP_LZ4 | N2T_CAP_ZSTD |
                    N2T_CAP_DRAW_ZSTD | N2T_CAP_SCROLL_GESTURES;
    if (desktop) caps |= N2T_CAP_DESKTOP_OUTPUT;
    if (!v || n2t_client_handshake(v->client, N2T_CLIENT_ROLE_VIEWER, caps, "n2t-android")) {
        connection_error(env, !ssh, desktop ? "Unable to open the workspace over SSH" :
                                    ssh ? "Unable to reach the n2t bridge over SSH" :
                                          "Unable to establish a secure connection");
    } else if (desktop) {
        uint64_t required = N2T_CAP_DESKTOP_OUTPUT | render;
        if ((n2t_client_get_info(v->client)->caps & required) != required) {
            connection_error(env, false, "The server did not negotiate workspace output");
            return;
        }
        v->desktop = true;
        if (!callbacks(env, desktop, v)) connection_error(env, false, "Unable to initialize workspace output");
    } else if (n2t_client_session_list(v->client))
        connection_error(env, false, "Unable to request the session list");
}

JNIEXPORT void JNICALL Java_org_n2t_android_NativeClient_nativeClose(
    JNIEnv *env, jclass cls, jlong handle)
{
    release((viewer *)(intptr_t)handle);
}

static int poll_frame(viewer *v, n2t_header *h, const uint8_t **data, size_t *len)
{
    int fd;
    int rc = n2t_client_poll_frame(v->client, h, data, len, &fd);
    if (fd < 0) return rc;
    close(fd);
    return -EPROTO;
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeReadSessions(
    JNIEnv *env, jclass cls, jlong handle, jobject sessions, jint timeout_ms)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!v || v->desktop || v->session || timeout_ms < 0) return -EINVAL;
    int rc = n2t_client_step(v->client, timeout_ms);
    if (rc <= 0) return rc;
    n2t_header h;
    const uint8_t *data;
    size_t len;
    n2t_session_list_reply list;
    if (poll_frame(v, &h, &data, &len) != 1 ||
        h.opcode != N2T_OP_SESSION_LIST_REPLY || h.target_id || h.flags ||
        len > 4 + MAX_SESSIONS * (12 + MAX_SESSION_NAME) ||
        n2t_decode_session_list_reply(&list, data, len) != (int)len) return -EPROTO;

    jclass type = (*env)->GetObjectClass(env, sessions);
    if (!type) return -ENOMEM;
    jmethodID add = (*env)->GetMethodID(env, type, "add", "(J[BJ)V");
    if (!add) return -EINVAL;
    n2t_bytes rows = list.sessions;
    for (unsigned count = 0; rows.len; ++count) {
        if (count >= MAX_SESSIONS) return -EMSGSIZE;
        n2t_session_info row;
        int n = n2t_decode_session_info(&row, rows.data, rows.len);
        if (n <= 0 || !row.session_id || row.name.len > MAX_SESSION_NAME ||
            !n2t_valid_text(row.name)) return -EPROTO;
        jbyteArray name = (*env)->NewByteArray(env, row.name.len);
        if (!name) return -ENOMEM;
        (*env)->SetByteArrayRegion(env, name, 0, row.name.len, (const jbyte *)row.name.data);
        if (!(*env)->ExceptionCheck(env))
            (*env)->CallVoidMethod(env, sessions, add, (jlong)row.session_id, name, (jlong)row.clients);
        (*env)->DeleteLocalRef(env, name);
        if ((*env)->ExceptionCheck(env)) return -ECANCELED;
        rows.data += n;
        rows.len -= n;
    }
    return 1;
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeAttach(
    JNIEnv *env, jobject self, jlong handle, jlong session)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!v || v->desktop || v->session || session <= 0 || session > UINT32_MAX || !callbacks(env, self, v))
        return -EINVAL;
    v->session = (uint32_t)session;
    return n2t_client_session_attach(v->client, v->session, false);
}

static bool valid_size(uint32_t w, uint32_t h, float scale)
{
    return w && h && w <= MAX_SIDE && h <= MAX_SIDE && w * h <= MAX_PIXELS &&
           isfinite(scale) && scale > 0;
}

static int send_bytes(JNIEnv *env, jobject self, jmethodID method, jint id,
                      const void *data, size_t len)
{
    if (len > N2T_MAX_PAYLOAD_LEN) return -EMSGSIZE;
    jbyteArray bytes = (*env)->NewByteArray(env, len);
    if (!bytes) return -ENOMEM;
    if (len) (*env)->SetByteArrayRegion(env, bytes, 0, len, data);
    if (!(*env)->ExceptionCheck(env)) (*env)->CallVoidMethod(env, self, method, id, bytes);
    (*env)->DeleteLocalRef(env, bytes);
    return (*env)->ExceptionCheck(env) ? -ECANCELED : 0;
}

static int raster(JNIEnv *env, jobject self, viewer *v, n2t_header h, const n2t_raster_tile *t)
{
    const n2t_client_info *info = n2t_client_get_info(v->client);
    if (!(info->caps & N2T_CAP_RASTER_TILE) ||
        (h.flags == N2T_FLAG_COMPRESSED_LZ4 && !(info->caps & N2T_CAP_LZ4)) ||
        (h.flags == N2T_FLAG_COMPRESSED_ZSTD && !(info->caps & N2T_CAP_ZSTD))) return -EPROTO;
    bool rgb = t->format == N2T_PIXEL_FORMAT_RGB8;
    bool bgra = t->format == N2T_PIXEL_FORMAT_BGRA8;
    unsigned bpp = rgb ? 3 : 4;
    if ((!rgb && !bgra && t->format != N2T_PIXEL_FORMAT_RGBA8) ||
        !valid_size(t->w, t->h, 1) || t->x < 0 || t->y < 0 ||
        t->x + t->w > MAX_SIDE || t->y + t->h > MAX_SIDE || t->stride < t->w * bpp)
        return -EPROTO;
    if (t->stride > info->max_payload_len / t->h) return -EMSGSIZE;
    size_t size = t->stride * t->h;
    const uint8_t *pixels = t->pixels.data;
    uint8_t *decoded = NULL;
    if (h.flags) {
        decoded = malloc(size);
        if (!decoded) return -ENOMEM;
        int n = n2t_raster_decompress(h.flags, decoded, size, pixels, t->pixels.len);
        if (n != (int)size) {
            free(decoded);
            return n < 0 ? n : -EPROTO;
        }
        pixels = decoded;
    } else if (t->pixels.len != size) return -EPROTO;

    jintArray array = (*env)->NewIntArray(env, t->w * t->h);
    jint *argb = array ? (*env)->GetIntArrayElements(env, array, NULL) : NULL;
    if (!argb) {
        free(decoded);
        return -ENOMEM;
    }
    for (uint32_t y = 0; y < t->h; ++y) {
        const uint8_t *p = pixels + y * t->stride;
        for (uint32_t x = 0; x < t->w; ++x, p += bpp) {
            uint32_t a = rgb ? 255 : p[3];
            argb[y * t->w + x] = (jint)((a << 24) | (p[bgra ? 2 : 0] << 16) |
                                       (p[1] << 8) | p[bgra ? 0 : 2]);
        }
    }
    free(decoded);
    (*env)->ReleaseIntArrayElements(env, array, argb, 0);
    (*env)->CallVoidMethod(env, self, v->raster, (jint)h.target_id, t->x, t->y,
                           (jint)t->w, (jint)t->h, array);
    (*env)->DeleteLocalRef(env, array);
    return (*env)->ExceptionCheck(env) ? -ECANCELED : 0;
}

static int dispatch(JNIEnv *env, jobject self, viewer *v, n2t_header h,
                    const uint8_t *data, size_t len)
{
    jint id = (jint)h.target_id;
    uint64_t caps = n2t_client_get_info(v->client)->caps;
    if (h.opcode == N2T_OP_ERROR) {
        n2t_error error;
        if (id || h.flags || n2t_decode_error(&error, data, len) != (int)len || !n2t_valid_text(error.message))
            return -EPROTO;
        if (v->desktop) {
            if (!error.code && !error.failed_opcode && !error.message.len) return -ECANCELED;
            (*env)->CallVoidMethod(env, self, v->desktop_error, (jint)error.code);
            return (*env)->ExceptionCheck(env) ? -ECANCELED : 0;
        }
        if (error.failed_opcode != N2T_OP_SESSION_ATTACH) return -EPROTO;
        switch (error.code) {
        case -ENOENT:
        case -EACCES:
        case -EBUSY:
            return error.code;
        default:
            return -EPROTO;
        }
    }
    if (v->desktop) {
        switch (h.opcode) {
        case N2T_OP_DESKTOP_SCENE:
            if (id || h.flags) return -EPROTO;
            return send_bytes(env, self, v->scene, id, data, len);
        case N2T_OP_DRAW_LIST:
        case N2T_OP_RASTER_TILE:
        case N2T_OP_CURSOR_PRESENCE:
        case N2T_OP_FRAME_COMMIT: {
            jboolean known = (*env)->CallBooleanMethod(env, self, v->stream, id);
            if ((*env)->ExceptionCheck(env)) return -ECANCELED;
            if (!known) return -EPROTO;
            break;
        }
        default:
            return 0; // Outputs have no direct session or surface controls.
        }
    }
    if (!id) return -EPROTO;
#define DECODE(type) \
    n2t_##type m; \
    if (n2t_decode_##type(&m, data, len) != (int)len) return -EPROTO
    switch (h.opcode) {
    case N2T_OP_SHARE_POLICY: {
        DECODE(share_policy);
        if (h.target_id != v->session || m.read_only > 1 ||
            m.resize_policy > N2T_RESIZE_POLICY_FIXED_SCALED) return -EPROTO;
        v->read_only = m.read_only;
        (*env)->CallVoidMethod(env, self, v->policy, v->read_only);
        break;
    }
    case N2T_OP_SURFACE_CONFIGURE: {
        DECODE(surface_configure);
        if (!valid_size(m.width, m.height, m.scale)) return -EPROTO;
        if (!v->root) v->root = h.target_id;
        (*env)->CallVoidMethod(env, self, v->configure, id, (jint)m.width, (jint)m.height,
                               m.scale, h.target_id == v->root);
        break;
    }
    case N2T_OP_SURFACE_TITLE: {
        DECODE(surface_title);
        if (!n2t_valid_text(m.title)) return -EPROTO;
        return send_bytes(env, self, v->title, id, m.title.data, m.title.len);
    }
    case N2T_OP_SURFACE_DESTROY:
        if (len) return -EPROTO;
        if (v->root == h.target_id) v->root = 0;
        (*env)->CallVoidMethod(env, self, v->destroy, id);
        break;
    case N2T_OP_DRAW_LIST: {
        n2t_draw_iter it;
        n2t_draw_command cmd;
        if (!(caps & N2T_CAP_DRAW_LIST) || n2t_draw_iter_init(&it, data, len)) return -EPROTO;
        int rc;
        do {
            rc = n2t_draw_iter_next(&it, &cmd);
        } while (rc > 0);
        if (rc < 0) return rc;
        return send_bytes(env, self, v->draw, id, data, len);
    }
    case N2T_OP_RASTER_TILE: {
        DECODE(raster_tile);
        return raster(env, self, v, h, &m);
    }
    case N2T_OP_COMPOSE_EMBED: {
        DECODE(compose_embed);
        if (!(caps & N2T_CAP_COMPOSE) || !m.child_id || m.child_id == h.target_id ||
            !m.w || !m.h || m.w > INT32_MAX || m.h > INT32_MAX) return -EPROTO;
        return send_bytes(env, self, v->embed, id, data, len);
    }
    case N2T_OP_COMPOSE_REMOVE: {
        DECODE(compose_remove);
        if (!(caps & N2T_CAP_COMPOSE) || !m.child_id || m.child_id == h.target_id) return -EPROTO;
        (*env)->CallVoidMethod(env, self, v->remove, id, (jint)m.child_id);
        break;
    }
    case N2T_OP_FRAME_COMMIT: {
        DECODE(frame_commit);
        (*env)->CallVoidMethod(env, self, v->commit, id);
        if ((*env)->ExceptionCheck(env)) return -ECANCELED;
        return n2t_client_frame_ack(v->client, h.target_id, m.sequence, 2);
    }
    case N2T_OP_CURSOR_PRESENCE:
    case N2T_OP_CLIPBOARD_SET:
    case N2T_OP_CLIPBOARD_DATA:
        return 0;
    default:
        return -EPROTO;
    }
#undef DECODE
    return (*env)->ExceptionCheck(env) ? -ECANCELED : 0;
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeStep(
    JNIEnv *env, jobject self, jlong handle, jint timeout_ms)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!v || (!v->session && !v->desktop) || timeout_ms < 0) return -EINVAL;
    if (v->caps) {
        bool gestures = n2t_client_get_info(v->client)->caps & N2T_CAP_SCROLL_GESTURES;
        (*env)->CallVoidMethod(env, self, v->caps, gestures);
        if ((*env)->ExceptionCheck(env)) return -ECANCELED;
        v->caps = NULL;
    }
    int rc = n2t_client_step(v->client, timeout_ms);
    if (rc <= 0) return rc;
    for (int count = 0; count < STEP_FRAMES; ++count) {
        n2t_header h;
        const uint8_t *data;
        size_t len;
        rc = poll_frame(v, &h, &data, &len);
        if (rc <= 0) return rc < 0 ? rc : count;
        rc = dispatch(env, self, v, h, data, len);
        if (rc < 0) return rc;
    }
    return STEP_FRAMES;
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeFlush(
    JNIEnv *env, jobject self, jlong handle, jint timeout_ms)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!v || timeout_ms < 0) return -EINVAL;
    return n2t_client_flush(v->client, timeout_ms);
}

static bool writable(const viewer *v)
{
    return v && (v->desktop || (v->root && !v->read_only));
}

static int desktop_input(viewer *v, jlong revision, jlong epoch, uint16_t kind,
                         const uint8_t *body, int len)
{
    if (!revision || !epoch) return -EINVAL;
    if (len < 0) return len;
    n2t_desktop_input input = {revision, epoch, kind, {body, len}};
    return n2t_client_desktop_input(v->client, &input);
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativePointer(
    JNIEnv *env, jobject self, jlong handle, jfloat x, jfloat y, jint button, jint action, jint mods,
    jlong revision, jlong epoch)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!writable(v)) return -EACCES;
    if (!isfinite(x) || !isfinite(y) || (unsigned)button > UINT16_MAX ||
        (unsigned)action > N2T_POINTER_ACTION_LEAVE || (unsigned)mods > 15) return -EINVAL;
    n2t_pointer_event pointer = {x, y, button, action, mods};
    if (v->desktop) {
        if (action == N2T_POINTER_ACTION_PRESS || action == N2T_POINTER_ACTION_RELEASE) {
            if (!button || button > 32) return -EINVAL;
        } else pointer.button = 0;
        uint8_t body[32];
        return desktop_input(v, revision, epoch, N2T_OP_POINTER_EVENT, body,
                             n2t_encode_pointer_event(body, sizeof body, &pointer));
    }
    return n2t_client_send_pointer(v->client, v->root, &pointer);
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeScroll(
    JNIEnv *env, jobject self, jlong handle, jfloat dx, jfloat dy, jint mods, jfloat x, jfloat y,
    jlong revision, jlong epoch)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!writable(v)) return -EACCES;
    if (!isfinite(dx) || !isfinite(dy)) return -EINVAL;
    unsigned flags = mods & ~15u;
    if (flags) {
        if (!(n2t_client_get_info(v->client)->caps & N2T_CAP_SCROLL_GESTURES)) return -ENOTSUP;
        if (flags & N2T_SCROLL_FINGER) {
            if ((flags & ~(N2T_SCROLL_FINGER | N2T_SCROLL_STOP_X | N2T_SCROLL_STOP_Y)) ||
                (!dx && !dy && flags == N2T_SCROLL_FINGER)) return -EINVAL;
        } else if (dx || !(mods & N2T_MODIFIER_CTRL) ||
                   (flags != N2T_SCROLL_PINCH_UPDATE &&
                    (dy || (flags != N2T_SCROLL_PINCH_BEGIN && flags != N2T_SCROLL_PINCH_END))))
            return -EINVAL;
    }
    if (v->desktop) {
        if (!isfinite(x) || !isfinite(y)) return -EINVAL;
        n2t_desktop_scroll scroll = {x, y, dx, dy, mods};
        uint8_t body[32];
        return desktop_input(v, revision, epoch, N2T_OP_SCROLL_EVENT, body,
                             n2t_encode_desktop_scroll(body, sizeof body, &scroll));
    }
    n2t_scroll_event scroll = {dx, dy, mods};
    return n2t_client_send_scroll(v->client, v->root, &scroll);
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeKey(
    JNIEnv *env, jobject self, jlong handle, jint hid, jint action, jint mods, jlong revision, jlong epoch)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!writable(v)) return -EACCES;
    if (hid <= 0 || (unsigned)action > N2T_KEY_ACTION_REPEAT || (unsigned)mods > 15)
        return -EINVAL;
    n2t_key_event key = {hid, mods, action};
    if (v->desktop) {
        uint8_t body[32];
        return desktop_input(v, revision, epoch, N2T_OP_KEY_EVENT, body,
                             n2t_encode_key_event(body, sizeof body, &key));
    }
    return n2t_client_send_key(v->client, v->root, &key);
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeText(
    JNIEnv *env, jobject self, jlong handle, jbyteArray utf8, jlong revision, jlong epoch)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!writable(v)) return -EACCES;
    if (!utf8) return -EINVAL;
    jsize n = (*env)->GetArrayLength(env, utf8);
    if ((uint32_t)n + (v->desktop ? 26 : 4) > n2t_client_get_info(v->client)->max_payload_len)
        return -EMSGSIZE;
    char *text = malloc(n + 1);
    if (!text) return -ENOMEM;
    (*env)->GetByteArrayRegion(env, utf8, 0, n, (jbyte *)text);
    text[n] = 0;
    int rc = -EINVAL;
    n2t_text_input input = {{text, n}};
    if (!(*env)->ExceptionCheck(env) && n2t_valid_text(input.text)) {
        if (v->desktop) {
            uint8_t *body = malloc(n + 4);
            rc = body ? desktop_input(v, revision, epoch, N2T_OP_TEXT_INPUT, body,
                                      n2t_encode_text_input(body, n + 4, &input)) : -ENOMEM;
            free(body);
        } else rc = n2t_client_send_text(v->client, v->root, text);
    }
    free(text);
    return rc;
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeFocus(
    JNIEnv *env, jobject self, jlong handle, jboolean focused, jlong revision, jlong epoch)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!writable(v)) return -EACCES;
    if (v->desktop) {
        n2t_focus_event focus = {focused};
        uint8_t body[32];
        return desktop_input(v, revision, epoch, N2T_OP_FOCUS_EVENT, body,
                             n2t_encode_focus_event(body, sizeof body, &focus));
    }
    return n2t_client_send_focus(v->client, v->root, focused);
}

JNIEXPORT jint JNICALL Java_org_n2t_android_NativeClient_nativeResize(
    JNIEnv *env, jobject self, jlong handle, jint width, jint height, jfloat scale)
{
    viewer *v = (viewer *)(intptr_t)handle;
    if (!writable(v)) return -EACCES;
    if (!valid_size(width, height, scale)) return -EINVAL;
    if (v->desktop) {
        n2t_desktop_output_size size = {width, height, scale};
        return n2t_client_desktop_output_size(v->client, &size);
    }
    return n2t_client_send_resize(v->client, v->root, width, height, scale);
}
