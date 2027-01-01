#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

typedef struct { GMainLoop *loop; gboolean got; guint status; GVariant *results; } Wait;

static void on_response(GDBusConnection *c, const gchar *sender, const gchar *path,
                        const gchar *iface, const gchar *sig, GVariant *params, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)sig;
    Wait *w = data;
    guint32 status = 0; GVariant *res = NULL;
    g_variant_get(params, "(u@a{sv})", &status, &res);
    w->status = status;
    if (w->results) g_variant_unref(w->results);
    w->results = res;
    w->got = TRUE;
    if (w->loop) g_main_loop_quit(w->loop);
}
static gboolean on_timeout(gpointer data) { Wait *w = data; if (w->loop) g_main_loop_quit(w->loop); return G_SOURCE_REMOVE; }

static GVariant *call_wait(GDBusConnection *conn, const char *method, GVariant *params,
                          const char *sender, const char *token, Wait *w, int secs)
{
    char req[256];
    snprintf(req, sizeof req, "/org/freedesktop/portal/desktop/request/%s/%s", sender, token);
    guint sub = g_dbus_connection_signal_subscribe(conn, "org.freedesktop.portal.Desktop",
        "org.freedesktop.portal.Request", "Response", req, NULL,
        G_DBUS_SIGNAL_FLAGS_NONE, on_response, w, NULL);
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_sync(conn, "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop", "org.freedesktop.portal.ScreenCast", method, params,
        NULL, G_DBUS_CALL_FLAGS_NONE, 3000, NULL, &err);
    if (!ret) { printf("%s call failed: %s\n", method, err ? err->message : "?"); g_clear_error(&err); }
    else { printf("%s returned %s\n", method, g_variant_print(ret, TRUE)); g_variant_unref(ret); }
    w->got = FALSE;
    if (w->results) { g_variant_unref(w->results); w->results = NULL; }
    guint t = g_timeout_add_seconds((guint)secs, on_timeout, w);
    g_main_loop_run(w->loop);
    g_source_remove(t);
    g_dbus_connection_signal_unsubscribe(conn, sub);
    if (!w->got) { printf("%s: no Response in %ds\n", method, secs); return NULL; }
    printf("%s Response status=%u results=%s\n", method, w->status,
           w->results ? g_variant_print(w->results, TRUE) : "(null)");
    return w->results ? g_variant_ref(w->results) : NULL;
}

int main(void)
{
    GError *err = NULL;
    GDBusConnection *conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!conn) { fprintf(stderr, "bus: %s\n", err ? err->message : "?"); return 1; }
    const char *uniq = g_dbus_connection_get_unique_name(conn);
    char sender[64]; int j = 0;
    for (const char *p = uniq; *p && j < 60; p++) {
        if (*p == ':') continue;
        sender[j++] = (*p == '.') ? '_' : *p;
    }
    sender[j] = 0;
    printf("unique=%s sender=%s\n", uniq, sender);

    Wait w = {0}; w.loop = g_main_loop_new(NULL, FALSE);

    GVariantBuilder o;
    g_variant_builder_init(&o, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&o, "{sv}", "handle_token", g_variant_new_string("lkp_create"));
    g_variant_builder_add(&o, "{sv}", "session_handle_token", g_variant_new_string("lkp_sess"));
    GVariant *res = call_wait(conn, "CreateSession",
        g_variant_new("(a{sv})", &o), sender, "lkp_create", &w, 15);
    if (!res) return 1;
    GVariant *shv = g_variant_lookup_value(res, "session_handle", NULL);
    if (!shv) { printf("no session_handle\n"); return 1; }
    char *sess = g_variant_dup_string(shv, NULL);
    printf("session_handle=%s\n", sess);
    g_variant_unref(shv); g_variant_unref(res);

    g_variant_builder_init(&o, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&o, "{sv}", "handle_token", g_variant_new_string("lkp_sel"));
    g_variant_builder_add(&o, "{sv}", "types", g_variant_new_uint32(1));
    g_variant_builder_add(&o, "{sv}", "multiple", g_variant_new_boolean(FALSE));
    g_variant_builder_add(&o, "{sv}", "cursor_mode", g_variant_new_uint32(2));
    res = call_wait(conn, "SelectSources",
        g_variant_new("(oa{sv})", sess, &o), sender, "lkp_sel", &w, 15);
    if (res) { g_variant_unref(res); }

    g_variant_builder_init(&o, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&o, "{sv}", "handle_token", g_variant_new_string("lkp_start"));
    res = call_wait(conn, "Start",
        g_variant_new("(osa{sv})", sess, "", &o), sender, "lkp_start", &w, 90);
    if (res) {
        GVariant *streams = g_variant_lookup_value(res, "streams", NULL);
        if (streams) {
            printf("streams: %s\n", g_variant_print(streams, TRUE));
            gsize n = g_variant_n_children(streams);
            if (n > 0) {
                GVariant *t = g_variant_get_child_value(streams, 0);
                GVariant *idv = g_variant_get_child_value(t, 0);
                guint32 id = 0;
                g_variant_get(idv, "u", &id);
                printf("NODE_ID=%u\n", id);
                g_variant_unref(idv); g_variant_unref(t);
            }
            g_variant_unref(streams);
        }
        g_variant_unref(res);
    }
    g_free(sess);
    g_main_loop_unref(w.loop);
    g_dbus_connection_close_sync(conn, NULL, NULL);
    g_object_unref(conn);
    return 0;
}
