/**
 * vimb - a webkit based vim like browser.
 *
 * Copyright (C) 2026 Daniel Carl
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see http://www.gnu.org/licenses/.
 */

#include <gtk/gtk.h>
#include <stdarg.h>
#include <string.h>
#include <webkit/webkit.h>
#include <src/ascii.h>
#include <src/command.h>
#include <src/ext-proxy.h>
#include <src/main.h>
#include <src/normal.h>
#include <src/util.h>

/* provide a minimal Vimb struct required by normal.c */
struct Vimb vb;

/*
 * normal.c talks to the browser through vb_*, command_*, ext_proxy_* and
 * WebKit. The test binary defines its own versions of these, which the
 * dynamic linker prefers over the ones of vimb.so and libwebkit. They record
 * the calls and answer the ones that need a result with the prepared knobs.
 */

static GPtrArray *calls; /* log of all calls as strings */
static void log_call(const char *fmt, ...) G_GNUC_PRINTF(1, 2);

static void log_call(const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    g_ptr_array_add(calls, g_strdup_vprintf(fmt, args));
    va_end(args);
}

/* knobs to control the answers of the stubs */
static int tab_count;
static char *clipboard_primary;
static char *clipboard_selection;
static char *register_values[128];
static GVariant *sync_variant;
static gboolean can_go_back;
static gboolean can_go_forward;
static double zoom_level;
static gboolean developer_extras;
static gboolean inspector_attached;
static WebKitWebResource *main_resource;
static gboolean yank_result;
static MessageType last_echo_type;
static gboolean last_echo_hide;

/* stored request of the view source stub */
static GAsyncReadyCallback view_source_callback;
static gpointer view_source_user_data;

gboolean gtk_widget_grab_focus(GtkWidget *widget)
{
    log_call("grab_focus");

    return TRUE;
}

void vb_echo(Client *c, MessageType type, gboolean hide, const char *error, ...)
{
    va_list args;
    char *msg;

    va_start(args, error);
    msg = g_strdup_vprintf(error, args);
    va_end(args);
    last_echo_type = type;
    last_echo_hide = hide;
    log_call("echo:%s", msg);
    g_free(msg);
}

void vb_enter(Client *c, char id)
{
    log_call("enter:%c", id);
}

void vb_enter_prompt(Client *c, char id, const char *prompt, gboolean print_prompt)
{
    log_call("enter_prompt:%c:%s:%d", id, prompt ? prompt : "", print_prompt ? 1 : 0);
}

gboolean vb_load_uri(Client *c, const Arg *arg)
{
    log_call("load:%s:%s", arg->s ? arg->s : "",
        arg->i == TARGET_CURRENT ? "current" : arg->i == TARGET_TAB ? "tab"
        : arg->i == TARGET_TAB_BG ? "tab-bg" : "?");

    return TRUE;
}

void vb_tab_goto(int n)
{
    log_call("tab:goto:%d", n);
}

void vb_tab_next(void)
{
    log_call("tab:next");
}

void vb_tab_prev(void)
{
    log_call("tab:prev");
}

int vb_get_tab_count(void)
{
    return tab_count;
}

gboolean vb_quit(Client *c, gboolean force)
{
    log_call("quit:%d", force ? 1 : 0);

    return TRUE;
}

void vb_modelabel_update(Client *c, const char *label)
{
    log_call("modelabel:%s", label ? label : "");
}

const char *vb_register_get(Client *c, char buf)
{
    return register_values[(unsigned char)buf];
}

gboolean command_search(Client *c, const Arg *arg, bool commit)
{
    log_call("search:%d:%s:%d", arg->i, arg->s ? arg->s : "(null)", commit ? 1 : 0);

    return TRUE;
}

gboolean command_yank(Client *c, const Arg *arg, char buf)
{
    log_call("yank:%s:%c",
        arg->i == COMMAND_YANK_URI ? "uri"
        : arg->i == COMMAND_YANK_SELECTION ? "selection"
        : arg->i == COMMAND_YANK_ARG ? "arg" : "?",
        buf ? buf : '-');

    return yank_result;
}

gboolean command_queue(Client *c, const Arg *arg)
{
#ifdef FEATURE_QUEUE
    log_call("queue:%s",
        arg->i == COMMAND_QUEUE_POP ? "pop" : "?");
#else
    log_call("queue:?");
#endif

    return TRUE;
}

gboolean command_spawn_editor(Client *c, const Arg *arg,
    PostEditFunc posteditfunc, gpointer data)
{
    log_call("editor:%s", arg->s ? arg->s : "");

    return TRUE;
}

void ext_proxy_eval_script(Client *c, char *js, GAsyncReadyCallback callback)
{
    log_call("js:%s", js ? js : "");
}

GVariant *ext_proxy_eval_script_sync(Client *c, char *js)
{
    log_call("js-sync:%s", js ? js : "");
    if (!sync_variant) {
        return NULL;
    }

    return g_variant_ref(sync_variant);
}

void ext_proxy_focus_input(Client *c)
{
    log_call("focus_input");
}

char *util_clipboard_get_text(Client *c, gboolean primary)
{
    const char *text = primary ? clipboard_primary : clipboard_selection;

    return text ? g_strdup(text) : NULL;
}

void webkit_web_view_reload(WebKitWebView *web_view)
{
    log_call("reload");
}

void webkit_web_view_reload_bypass_cache(WebKitWebView *web_view)
{
    log_call("reload:nocache");
}

void webkit_web_view_stop_loading(WebKitWebView *web_view)
{
    log_call("stop");
}

gboolean webkit_web_view_can_go_back(WebKitWebView *web_view)
{
    return can_go_back;
}

gboolean webkit_web_view_can_go_forward(WebKitWebView *web_view)
{
    return can_go_forward;
}

WebKitBackForwardList *webkit_web_view_get_back_forward_list(WebKitWebView *web_view)
{
    static int list;

    return (WebKitBackForwardList*)&list;
}

WebKitBackForwardListItem *webkit_back_forward_list_get_nth_item(
    WebKitBackForwardList *back_forward_list, gint index)
{
    log_call("history:item:%d", index);

    return (WebKitBackForwardListItem*)back_forward_list;
}

void webkit_web_view_go_to_back_forward_list_item(WebKitWebView *web_view,
    WebKitBackForwardListItem *item)
{
    log_call("history:go");
}

void webkit_web_view_execute_editing_command(WebKitWebView *web_view,
    const gchar *command)
{
    log_call("copy");
}

WebKitSettings *webkit_web_view_get_settings(WebKitWebView *web_view)
{
    static int settings;

    return (WebKitSettings*)&settings;
}

void webkit_settings_set_zoom_text_only(WebKitSettings *settings, gboolean zoom_text_only)
{
    log_call("zoom:text-only:%d", zoom_text_only ? 1 : 0);
}

gboolean webkit_settings_get_enable_developer_extras(WebKitSettings *settings)
{
    return developer_extras;
}

double webkit_web_view_get_zoom_level(WebKitWebView *web_view)
{
    return zoom_level;
}

void webkit_web_view_set_zoom_level(WebKitWebView *web_view, double zoom_level_)
{
    log_call("zoom:set:%.2f", zoom_level_);
    zoom_level = zoom_level_;
}

gboolean webkit_web_inspector_is_attached(WebKitWebInspector *inspector)
{
    return inspector_attached;
}

void webkit_web_inspector_close(WebKitWebInspector *inspector)
{
    log_call("inspector:close");
}

void webkit_web_inspector_show(WebKitWebInspector *inspector)
{
    log_call("inspector:show");
}

WebKitWebResource *webkit_web_view_get_main_resource(WebKitWebView *web_view)
{
    return main_resource;
}

void webkit_web_resource_get_data(WebKitWebResource *resource,
    GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data)
{
    view_source_callback  = callback;
    view_source_user_data = user_data;
}

guchar *webkit_web_resource_get_data_finish(WebKitWebResource *resource,
    GAsyncResult *result, gsize *length, GError **error)
{
    *length = 4;

    return (guchar*)g_memdup2("html", 4);
}

static void assert_calls(const char *first, ...)
{
    va_list args;
    guint i = 0;
    const char *expected;

    va_start(args, first);
    for (expected = first; expected; expected = va_arg(args, const char*)) {
        g_assert_cmpuint(i, <, calls->len);
        g_assert_cmpstr(g_ptr_array_index(calls, i), ==, expected);
        i++;
    }
    va_end(args);
    g_assert_cmpuint(calls->len, ==, i);
}

/*
 * normal.c keeps the parsed key sequence (count, pending keys, register) in
 * a file-scope static that survives the client fixture. Drain it so a test
 * that ends in the middle of a sequence cannot leak into the next test: 'x'
 * completes any pending phase within two steps (PHASE_KEY2, PHASE_KEY3 and
 * PHASE_REG each consume one key, and '"' + 'x' accepts the register before
 * returning to PHASE_START), and the next 'x' then completes and resets the
 * parser. Drop the calls and the processed flag the drain produced.
 */
static void reset_key_state(Client *c)
{
    VbResult res = RESULT_MORE;

    for (guint n = 0; res == RESULT_MORE; n++) {
        g_assert_cmpuint(n, <, 4);
        res = normal_keypress(c, 'x');
    }
    c->state.processed_key = FALSE;
    g_ptr_array_set_size(calls, 0);
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    c->mode = g_new0(Mode, 1);
    c->mode->id = 'n';
    c->config.scrollstep         = 40;
    c->config.smooth_scrolling   = FALSE;
    c->config.default_zoom       = 100;
    vb.clients = c;

    /* reset the knobs */
    tab_count           = 1;
    clipboard_primary   = NULL;
    clipboard_selection = NULL;
    memset(register_values, 0, sizeof(register_values));
    sync_variant        = NULL;
    can_go_back         = FALSE;
    can_go_forward      = FALSE;
    zoom_level          = 1.0;
    developer_extras    = FALSE;
    inspector_attached  = FALSE;
    main_resource       = NULL;
    yank_result         = TRUE;
    last_echo_type      = MSG_NORMAL;
    last_echo_hide      = FALSE;
    view_source_callback  = NULL;
    view_source_user_data = NULL;

    /* normal.c keeps the key sequence in a static - start every test clean */
    reset_key_state(c);
    g_ptr_array_set_size(calls, 0);

    return c;
}

static void free_client(Client *c)
{
    if (c->state.view_source) {
        g_object_unref(c->state.view_source);
    }
    for (guint i = 0; i < MARK_SIZE; i++) {
        g_free(c->state.global_marks[i].uri);
    }
    g_free(c->mode);
    g_free(c);
    vb.clients = NULL;
    view_source_callback  = NULL;
    view_source_user_data = NULL;
    if (sync_variant) {
        g_variant_unref(sync_variant);
        sync_variant = NULL;
    }
}

static VbResult press(Client *c, const char *keys)
{
    VbResult res = RESULT_COMPLETE;

    for (; *keys; keys++) {
        res = normal_keypress(c, (guchar)*keys);
    }

    return res;
}

static void test_count(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "12j"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('j',40,12,0);", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "j"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('j',40,0,0);", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "10j"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('j',40,10,0);", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "0"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('0',40,0,0);", NULL);

    /* the count is not carried over to the next command */
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "3j"), ==, RESULT_COMPLETE);
    g_assert_cmpint(press(c, "k"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('j',40,3,0);", "js:vbscroll('k',40,0,0);", NULL);
    free_client(c);
}

static void test_pending_keys(void)
{
    Client *c = new_client();
    const char *keys = ";zg[]'m\"";

    for (; *keys; keys++) {
        c->mode->flags = 0;
        g_ptr_array_set_size(calls, 0);
        g_assert_cmpint(press(c, (char[]){*keys, 0}), ==, RESULT_MORE);
        g_assert_true(c->mode->flags & FLAG_NOMAP);
        assert_calls(NULL);
        /* finish the pending command */
        normal_keypress(c, 'a');
        normal_keypress(c, 'a');
        normal_keypress(c, 'a');
        g_ptr_array_set_size(calls, 0);
    }

    /* g; needs a third key */
    c->mode->flags = 0;
    g_assert_cmpint(press(c, "g"), ==, RESULT_MORE);
    g_assert_cmpint(press(c, ";"), ==, RESULT_MORE);
    g_assert_true(c->mode->flags & FLAG_NOMAP);
    assert_calls(NULL);
    g_assert_cmpint(press(c, "o"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:g;o:1", NULL);

    /* gg is complete after the second key */
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gg"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('g',40,0,0);", NULL);
    free_client(c);
}

static void test_register_prefix(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "\"ay"), ==, RESULT_COMPLETE);
    assert_calls("yank:uri:a", NULL);

    /* a char that is not a register ends the pending input without a command */
    g_ptr_array_set_size(calls, 0);
    c->state.processed_key = TRUE;
    g_assert_cmpint(press(c, "\"!"), ==, RESULT_COMPLETE);
    g_assert_false(c->state.processed_key);
    assert_calls(NULL);

    /* the register does not leak into the next command */
    c->state.processed_key = TRUE;
    g_assert_cmpint(press(c, "\"ay"), ==, RESULT_COMPLETE);
    g_assert_cmpint(press(c, "y"), ==, RESULT_COMPLETE);
    assert_calls("yank:uri:a", "yank:uri:-", NULL);
    free_client(c);
}

static void test_unmapped_keys(void)
{
    Client *c = new_client();

    c->state.processed_key = TRUE;
    g_assert_cmpint(press(c, "x"), ==, RESULT_COMPLETE);
    g_assert_false(c->state.processed_key);
    assert_calls(NULL);

    c->state.processed_key = TRUE;
    g_assert_cmpint(press(c, "\xe4"), ==, RESULT_COMPLETE);
    g_assert_false(c->state.processed_key);
    assert_calls(NULL);

    /* a mapped key does not change the processed flag */
    c->state.processed_key = TRUE;
    g_assert_cmpint(press(c, "j"), ==, RESULT_COMPLETE);
    g_assert_true(c->state.processed_key);
    assert_calls("js:vbscroll('j',40,0,0);", NULL);
    free_client(c);
}

static void test_incomplete_input_kept(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "2"), ==, RESULT_MORE);
    assert_calls(NULL);
    g_assert_cmpint(press(c, "j"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('j',40,2,0);", NULL);
    free_client(c);
}

static void test_mode_enter_leave(void)
{
    Client *c = new_client();

    /* hints_clear is left real; without the hinting flag it does nothing, so
     * normal_enter only grabs the focus and keeps the mode flags untouched */
    c->mode->flags = FLAG_NOMAP;
    normal_enter(c);
    assert_calls("grab_focus", NULL);
    g_assert_cmpuint(c->mode->flags, ==, FLAG_NOMAP);

    g_ptr_array_set_size(calls, 0);
    normal_leave(c);
    assert_calls("search:0:(null):0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\x1b"), ==, RESULT_COMPLETE);
    assert_calls("grab_focus", "echo:", "search:0:(null):0", NULL);

    /* escape in fullscreen is left to the web view */
    g_ptr_array_set_size(calls, 0);
    c->state.is_fullscreen  = TRUE;
    c->state.processed_key  = TRUE;
    g_assert_cmpint(press(c, "\x1b"), ==, RESULT_COMPLETE);
    g_assert_false(c->state.processed_key);
    assert_calls(NULL);
    free_client(c);
}

static void test_passthrough(void)
{
    Client *c = new_client();

    pass_enter(c);
    assert_calls("modelabel:-- PASS THROUGH --", NULL);

    g_ptr_array_set_size(calls, 0);
    pass_leave(c);
    assert_calls("js:document.activeElement.blur();", "modelabel:", NULL);

    g_ptr_array_set_size(calls, 0);
    c->state.processed_key = TRUE;
    g_assert_cmpint(pass_keypress(c, 0x1b), ==, RESULT_COMPLETE);
    g_assert_false(c->state.processed_key);
    assert_calls("enter:n", NULL);

    g_ptr_array_set_size(calls, 0);
    c->state.processed_key = TRUE;
    g_assert_cmpint(pass_keypress(c, 'x'), ==, RESULT_COMPLETE);
    g_assert_false(c->state.processed_key);
    assert_calls(NULL);

    /* Ctrl-Z enters passthrough mode from normal mode */
    g_assert_cmpint(press(c, "\x1a"), ==, RESULT_COMPLETE);
    assert_calls("enter:p", NULL);
    free_client(c);
}

static void test_new_client_starts_clean(void)
{
    Client *c = new_client();

    /* leave the parser in the middle of a g; hint sequence */
    g_assert_cmpint(press(c, "g;"), ==, RESULT_MORE);
    free_client(c);

    /* the next fixture drains the static state, so j runs right away */
    c = new_client();
    g_assert_cmpint(press(c, "j"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('j',40,0,0);", NULL);
    free_client(c);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    calls = g_ptr_array_new_with_free_func(g_free);

    g_test_add_func("/test-normal/count/count", test_count);
    g_test_add_func("/test-normal/pending/keys", test_pending_keys);
    g_test_add_func("/test-normal/register/prefix", test_register_prefix);
    g_test_add_func("/test-normal/key/unmapped", test_unmapped_keys);
    g_test_add_func("/test-normal/key/incomplete-kept", test_incomplete_input_kept);
    g_test_add_func("/test-normal/mode/enter-leave", test_mode_enter_leave);
    g_test_add_func("/test-normal/mode/passthrough", test_passthrough);
    g_test_add_func("/test-normal/fixture/clean-start", test_new_client_starts_clean);

    return g_test_run();
}
