// Optional AT-SPI D-Bus accessibility adapter for Linux (pkg/ui/linux/a11y_linux.c).
// Active only when Wayland/XCB shell headers and <dbus/dbus.h> are installed (UI_LINUX_HAS_ATSPI == 1);
// UI_CAP_A11Y stays gated off in shell_linux.c until full org.a11y.Bus object registration and
// siiva{sv} signal payloads are wired.
#define _POSIX_C_SOURCE 200809L
#include "ui_linux.h"
#include <errno.h>

#if UI_LINUX_HAS_ATSPI
UI_LINUX_DEP_LIB("dbus-1");
#include <dbus/dbus.h>
#include "../ui_ime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct UiLinuxA11y {
    DBusConnection *bus;
    uint64_t tree;
};

uint64_t blood_linux_tree_new(void);
void blood_linux_tree_free(uint64_t tree);
void blood_linux_tree_update(uint64_t tree, uint64_t emit, uint64_t bus, const UiA11yNode *, uint64_t,
    const uint64_t *, uint64_t, const uint8_t *, uint64_t, uint64_t focus, uint32_t changed);

static bool emit_atspi_signal(DBusConnection *bus, const char *path, const char *member,
                              const char *detail, dbus_int32_t d1, dbus_int32_t d2) {
    if (!bus) return false;
    const char *det = detail ? detail : "";
    size_t dlen = strlen(det);
    // Belt-and-suspenders RFC-3629 guard so invalid UTF-8 can never trigger libdbus abort().
    if (ui_utf8_clamp((const uint8_t *)det, dlen, dlen) != dlen) return false;
    DBusMessage *msg = dbus_message_new_signal(path, "org.a11y.atspi.Event.Object", member);
    if (!msg) return false;
    bool ok = dbus_message_append_args(msg,
        DBUS_TYPE_STRING, &det,
        DBUS_TYPE_INT32, &d1,
        DBUS_TYPE_INT32, &d2,
        DBUS_TYPE_INVALID) != FALSE;
    if (ok) ok = dbus_connection_send(bus, msg, NULL) != FALSE;
    dbus_message_unref(msg);
    return ok;
}

static void node_signal(uint64_t bus, uint64_t id, const char *member, const char *detail, int32_t value) {
    char path[96];
    snprintf(path, sizeof(path), "/org/a11y/atspi/accessible/%llu", (unsigned long long)id);
    (void)emit_atspi_signal((DBusConnection *)(uintptr_t)bus, path, member, detail, value, 0);
}

UiLinuxA11y *ui_linux_a11y_create(const char *title) {
    (void)title;
    UiLinuxA11y *a = calloc(1, sizeof(UiLinuxA11y));
    if (!a) return NULL;
    DBusError err;
    dbus_error_init(&err);
    DBusConnection *conn = dbus_bus_get(DBUS_BUS_SESSION, &err);
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
        if (conn) {
            dbus_connection_unref(conn);
            conn = NULL;
        }
    }
    if (!conn) {
        free(a);
        errno = ENOSYS;
        return NULL;
    }
    dbus_connection_set_exit_on_disconnect(conn, FALSE);
    a->tree = blood_linux_tree_new();
    if (!a->tree) { dbus_connection_unref(conn); free(a); return NULL; }
    a->bus = conn;
    return a;
}

bool ui_linux_a11y_update(
    UiLinuxA11y *a,
    const UiA11yNode *nodes, uint64_t node_count,
    const uint64_t *removed, uint64_t removed_count,
    const uint8_t *text_bytes, uint64_t text_len,
    uint64_t focus_id, bool focus_changed
) {
    if (!a || !a->bus) { errno = ENOSYS; return false; }
    if (node_count > 0 && !nodes) return false;
    if (removed_count > 0 && !removed) return false;
    blood_linux_tree_update(a->tree, (uintptr_t)node_signal, (uintptr_t)a->bus, nodes, node_count, removed,
                            removed_count, text_bytes, text_bytes ? text_len : 0, focus_id, focus_changed);
    dbus_connection_flush(a->bus);
    return true;
}

bool ui_linux_a11y_announce(UiLinuxA11y *a, const uint8_t *text, uint64_t text_len, bool polite) {
    if (!a || !a->bus || !text || text_len == 0u) {
        if (!a || !a->bus) errno = ENOSYS;
        return false;
    }
    size_t max_len = text_len > 4096uLL ? 4096u : (size_t)text_len;
    const uint8_t *nul = memchr(text, 0, max_len);
    if (nul) max_len = (size_t)(nul - text);
    size_t clamped = ui_utf8_clamp(text, max_len, max_len);
    if (clamped == 0u) return false;
    char msg[4097];
    memcpy(msg, text, clamped);
    msg[clamped] = '\0';
    bool sent = emit_atspi_signal(a->bus, "/org/a11y/atspi/accessible/root", "Announcement", msg, polite ? 1 : 2, 0);
    if (sent) dbus_connection_flush(a->bus);
    return sent;
}

void ui_linux_a11y_destroy(UiLinuxA11y *a) {
    if (!a) return;
    blood_linux_tree_free(a->tree);
    if (a->bus) dbus_connection_unref(a->bus);
    free(a);
}

#else
UiLinuxA11y *ui_linux_a11y_create(const char *title) {
    (void)title;
    errno = ENOSYS;
    return NULL;
}

bool ui_linux_a11y_update(
    UiLinuxA11y *a,
    const UiA11yNode *nodes, uint64_t node_count,
    const uint64_t *removed, uint64_t removed_count,
    const uint8_t *text_bytes, uint64_t text_len,
    uint64_t focus_id, bool focus_changed
) {
    (void)a; (void)nodes; (void)node_count; (void)removed; (void)removed_count;
    (void)text_bytes; (void)text_len; (void)focus_id; (void)focus_changed;
    errno = ENOSYS;
    return false;
}

bool ui_linux_a11y_announce(UiLinuxA11y *a, const uint8_t *text, uint64_t text_len, bool polite) {
    (void)a; (void)text; (void)text_len; (void)polite;
    errno = ENOSYS;
    return false;
}

void ui_linux_a11y_destroy(UiLinuxA11y *a) {
    (void)a;
}
#endif
