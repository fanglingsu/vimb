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

#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <stdarg.h>
#include <string.h>
#include <webkit/webkit.h>
#include <src/ascii.h>
#include <src/command.h>
#include <src/ext-proxy.h>
#include <src/main.h>
#include <src/normal.h>
#include <src/scripts/scripts.h>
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

static void free_knob_strings(void)
{
    g_free(clipboard_primary);
    clipboard_primary = NULL;
    g_free(clipboard_selection);
    clipboard_selection = NULL;
    for (guint i = 0; i < (guint)G_N_ELEMENTS(register_values); i++) {
        g_free(register_values[i]);
        register_values[i] = NULL;
    }
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    c->mode = g_new0(Mode, 1);
    c->mode->id = 'n';
    c->config.scrollstep         = 40;
    c->config.smooth_scrolling   = FALSE;
    c->config.default_zoom       = 100;
    c->state.current_register    = 0;
    vb.clients = c;

    /* reset the knobs; strings assigned by tests are freed here */
    free_knob_strings();
    tab_count           = 1;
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
    for (guint i = 0; i < REG_SIZE; i++) {
        g_free(c->state.reg[i]);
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
    free_knob_strings();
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

static void test_ex_prompts(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, ":"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:::1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "/"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:/:1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "?"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:?:1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "f"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:;o:1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "F"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:;t:1", NULL);
    free_client(c);
}

static void test_hint_prompts(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, ";o"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:;o:1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "g;t"), ==, RESULT_COMPLETE);
    assert_calls("enter_prompt:c:g;t:1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\"a;y"), ==, RESULT_COMPLETE);
    g_assert_cmpint(c->state.current_register, ==, 'a');
    assert_calls("enter_prompt:c:;y:1", NULL);
    free_client(c);

    /* hinting without a register does not set one */
    c = new_client();
    g_assert_cmpint(c->state.current_register, ==, 0);
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, ";y"), ==, RESULT_COMPLETE);
    g_assert_cmpint(c->state.current_register, ==, 0);
    assert_calls("enter_prompt:c:;y:1", NULL);
    free_client(c);
}

static void test_tab_switching(void)
{
    Client *c = new_client();

    tab_count = 5;

    g_assert_cmpint(press(c, "gt"), ==, RESULT_COMPLETE);
    assert_calls("tab:next", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "3gt"), ==, RESULT_COMPLETE);
    assert_calls("tab:goto:2", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gT"), ==, RESULT_COMPLETE);
    assert_calls("tab:prev", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "g0"), ==, RESULT_COMPLETE);
    assert_calls("tab:goto:0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "g$"), ==, RESULT_COMPLETE);
    assert_calls("tab:goto:4", NULL);
    free_client(c);
}

static void test_g_commands(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "gg"), ==, RESULT_COMPLETE);
    assert_calls("js:vbscroll('g',40,0,0);", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gh"), ==, RESULT_COMPLETE);
    assert_calls("load::current", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gH"), ==, RESULT_COMPLETE);
    assert_calls("load::tab", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gi"), ==, RESULT_COMPLETE);
    assert_calls("focus_input", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gx"), ==, RESULT_ERROR);
    assert_calls(NULL);
    free_client(c);
}

static void test_go_up_uri(void)
{
    Client *c = new_client();

    c->state.uri = "http://a.org/b/c/d";

    g_assert_cmpint(press(c, "gu"), ==, RESULT_COMPLETE);
    assert_calls("load:http://a.org/b/c/:current", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "2gu"), ==, RESULT_COMPLETE);
    assert_calls("load:http://a.org/b/:current", NULL);

    /* the real function errors when the count exceeds the path segments */
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "9gu"), ==, RESULT_ERROR);
    assert_calls(NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gU"), ==, RESULT_COMPLETE);
    assert_calls("load:http://a.org/:current", NULL);

    g_ptr_array_set_size(calls, 0);
    c->state.uri = "http://a.org/b/c/";
    g_assert_cmpint(press(c, "gu"), ==, RESULT_COMPLETE);
    assert_calls("load:http://a.org/b/:current", NULL);

    g_ptr_array_set_size(calls, 0);
    c->state.uri = "http://a.org";
    g_assert_cmpint(press(c, "gu"), ==, RESULT_ERROR);
    assert_calls(NULL);

    g_ptr_array_set_size(calls, 0);
    c->state.uri = "";
    g_assert_cmpint(press(c, "gu"), ==, RESULT_ERROR);
    assert_calls(NULL);

    g_ptr_array_set_size(calls, 0);
    c->state.uri = NULL;
    g_assert_cmpint(press(c, "gu"), ==, RESULT_ERROR);
    assert_calls(NULL);
    free_client(c);
}

static char *increment_call(int count)
{
    char *js = g_strdup_printf(JS_INCREMENT_URI_NUMBER, count);
    char *call = g_strdup_printf("js:%s", js);

    g_free(js);
    return call;
}

static void test_increment_decrement(void)
{
    Client *c = new_client();
    char *expected;

    expected = increment_call(3);
    g_assert_cmpint(press(c, "3\x01"), ==, RESULT_COMPLETE);
    assert_calls(expected, NULL);
    g_free(expected);

    g_ptr_array_set_size(calls, 0);
    expected = increment_call(1);
    g_assert_cmpint(press(c, "\x01"), ==, RESULT_COMPLETE);
    assert_calls(expected, NULL);
    g_free(expected);

    g_ptr_array_set_size(calls, 0);
    expected = increment_call(-2);
    g_assert_cmpint(press(c, "2\x18"), ==, RESULT_COMPLETE);
    assert_calls(expected, NULL);
    g_free(expected);
    free_client(c);
}

static void test_input_open(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "o"), ==, RESULT_COMPLETE);
    assert_calls("echo::open ", "enter_prompt:c:::0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "t"), ==, RESULT_COMPLETE);
    assert_calls("echo::tabopen ", "enter_prompt:c:::0", NULL);

    c->state.uri = "http://x/";

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "O"), ==, RESULT_COMPLETE);
    assert_calls("echo::open http://x/", "enter_prompt:c:::0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "T"), ==, RESULT_COMPLETE);
    assert_calls("echo::tabopen http://x/", "enter_prompt:c:::0", NULL);
    free_client(c);
}

static void test_scrolling(void)
{
    Client *c = new_client();
    const int keys[] = {
        'j', 'k', 'h', 'l', 'G', '$', '0',
        CTRL('B'), CTRL('D'), CTRL('F'), CTRL('U')
    };
    char *expected;

    for (guint i = 0; i < G_N_ELEMENTS(keys); i++) {
        expected = g_strdup_printf("js:vbscroll('%c',40,0,0);", keys[i]);

        g_ptr_array_set_size(calls, 0);
        g_assert_cmpint(normal_keypress(c, keys[i]), ==, RESULT_COMPLETE);
        assert_calls(expected, NULL);
        g_free(expected);
    }

    expected = g_strdup_printf("js:vbscroll('%c',40,0,1);", 'j');
    c->config.smooth_scrolling = TRUE;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(normal_keypress(c, 'j'), ==, RESULT_COMPLETE);
    assert_calls(expected, NULL);
    g_free(expected);
    free_client(c);
}

static void test_search(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "3n"), ==, RESULT_COMPLETE);
    assert_calls("search:3:(null):0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "2N"), ==, RESULT_COMPLETE);
    assert_calls("search:-2:(null):0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "n"), ==, RESULT_COMPLETE);
    assert_calls("search:1:(null):0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "N"), ==, RESULT_COMPLETE);
    assert_calls("search:-1:(null):0", NULL);
    free_client(c);
}

static void test_search_selection(void)
{
    Client *c = new_client();

    clipboard_primary = g_strdup("foo");

    g_assert_cmpint(press(c, "*"), ==, RESULT_COMPLETE);
    assert_calls("copy", "search:1:foo:1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "#"), ==, RESULT_COMPLETE);
    assert_calls("copy", "search:-1:foo:1", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "2*"), ==, RESULT_COMPLETE);
    assert_calls("copy", "search:2:foo:1", NULL);

    g_clear_pointer(&clipboard_primary, g_free);
    clipboard_selection = NULL;

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "*"), ==, RESULT_ERROR);
    assert_calls("copy", NULL);
    free_client(c);
}

static void test_quit_queue_yank(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "\x11"), ==, RESULT_COMPLETE);
    assert_calls("quit:0", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\x10"), ==, RESULT_COMPLETE);
    assert_calls("queue:pop", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "y"), ==, RESULT_COMPLETE);
    assert_calls("yank:uri:-", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "Y"), ==, RESULT_COMPLETE);
    assert_calls("yank:selection:-", NULL);

    yank_result = FALSE;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "y"), ==, RESULT_ERROR);
    assert_calls("yank:uri:-", NULL);
    free_client(c);
}

static void test_fire(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "\r"), ==, RESULT_ERROR);
    assert_calls(NULL);

    c->state.search.active = TRUE;
    g_assert_cmpint(press(c, "\r"), ==, RESULT_COMPLETE);
    assert_calls("js:getSelection().anchorNode.parentNode.click();", NULL);
    free_client(c);
}

static void test_prevnext(void)
{
    Client *c = new_client();

    g_assert_cmpint(press(c, "[["), ==, RESULT_COMPLETE);
    assert_calls(NULL);

    g_assert_cmpint(press(c, "]]"), ==, RESULT_COMPLETE);
    assert_calls(NULL);
    free_client(c);
}

static void test_local_marks(void)
{
    Client *c = new_client();
    int idx_a = strchr(MARK_CHARS, 'a') - MARK_CHARS;
    int idx_b = strchr(MARK_CHARS, 'b') - MARK_CHARS;

    c->state.scroll_top = 120;
    g_assert_cmpint(press(c, "ma"), ==, RESULT_COMPLETE);
    g_assert_cmpuint(c->state.marks[idx_a], ==, 120);
    assert_calls(NULL);

    c->state.scroll_top = 300;
    g_assert_cmpint(press(c, "'a"), ==, RESULT_COMPLETE);
    assert_calls("js:window.scroll(window.screenLeft,120);", NULL);
    /* the position left by the jump becomes the tick mark */
    g_assert_cmpuint(c->state.marks[MARK_TICK], ==, 300);

    /* '' jumps back to the tick mark and swaps it with the position left */
    g_ptr_array_set_size(calls, 0);
    c->state.scroll_top = 150;
    g_assert_cmpint(press(c, "''"), ==, RESULT_COMPLETE);
    assert_calls("js:window.scroll(window.screenLeft,300);", NULL);
    g_assert_cmpuint(c->state.marks[MARK_TICK], ==, 150);

    g_ptr_array_set_size(calls, 0);
    c->state.scroll_top = 300;
    g_assert_cmpint(press(c, "''"), ==, RESULT_COMPLETE);
    assert_calls("js:window.scroll(window.screenLeft,150);", NULL);
    g_assert_cmpuint(c->state.marks[MARK_TICK], ==, 300);

    /* m' stores the current scroll position in the tick mark */
    g_ptr_array_set_size(calls, 0);
    c->state.scroll_top = 77;
    g_assert_cmpint(press(c, "m'"), ==, RESULT_COMPLETE);
    g_assert_cmpuint(c->state.marks[MARK_TICK], ==, 77);
    assert_calls(NULL);

    /* an unset local mark is (guint64)-1, as marks_clear() stores it */
    g_ptr_array_set_size(calls, 0);
    c->state.marks[MARK_TICK] = (guint64)-1;
    g_assert_cmpint(press(c, "''"), ==, RESULT_ERROR);
    assert_calls(NULL);

    /* the unset check is (int)(marks[idx] - .5) < 0, so a zeroed mark
     * (as the fixture starts them) counts as set and jumps to 0 */
    g_ptr_array_set_size(calls, 0);
    c->state.marks[MARK_TICK] = 0;
    g_assert_cmpint(press(c, "''"), ==, RESULT_COMPLETE);
    assert_calls("js:window.scroll(window.screenLeft,0);", NULL);

    /* marks_clear() stores -1 in unset marks */
    c->state.marks[idx_b] = (guint64)-1;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "'b"), ==, RESULT_ERROR);
    assert_calls(NULL);

    g_assert_cmpint(press(c, "m!"), ==, RESULT_ERROR);
    assert_calls(NULL);
    free_client(c);
}

static void test_global_marks(void)
{
    Client *c = new_client();
    int idx = strchr(GLOBAL_MARK_CHARS, 'A') - GLOBAL_MARK_CHARS;

    c->state.uri = "http://global/";
    c->state.scroll_top = 42;
    c->state.marks[MARK_TICK] = 55;
    g_assert_cmpint(press(c, "mA"), ==, RESULT_COMPLETE);
    g_assert_cmpuint(c->state.global_marks[idx].pos, ==, 42);
    g_assert_cmpstr(c->state.global_marks[idx].uri, ==, "http://global/");
    g_assert_cmpuint(c->state.marks[MARK_TICK], ==, 55);
    assert_calls(NULL);

    /* setting the mark again replaces the stored uri and position */
    c->state.uri = "http://other/";
    c->state.scroll_top = 99;
    g_assert_cmpint(press(c, "mA"), ==, RESULT_COMPLETE);
    g_assert_cmpuint(c->state.global_marks[idx].pos, ==, 99);
    g_assert_cmpstr(c->state.global_marks[idx].uri, ==, "http://other/");
    assert_calls(NULL);
    free_client(c);

    /* jumping to an unset global mark loads nothing */
    c = new_client();
    c->state.uri = "http://current/";
    g_assert_cmpint(press(c, "'A"), ==, RESULT_ERROR);
    assert_calls(NULL);
    free_client(c);
}

static void test_navigation_history(void)
{
    Client *c = new_client();

    can_go_back = TRUE;
    g_assert_cmpint(press(c, "\x0f"), ==, RESULT_COMPLETE);
    assert_calls("history:item:-1", "history:go", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "3\x0f"), ==, RESULT_COMPLETE);
    assert_calls("history:item:-3", "history:go", NULL);

    can_go_back = FALSE;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\x0f"), ==, RESULT_COMPLETE);
    assert_calls(NULL);

    can_go_forward = TRUE;
    g_assert_cmpint(press(c, "\x09"), ==, RESULT_COMPLETE);
    assert_calls("history:item:1", "history:go", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "2\x09"), ==, RESULT_COMPLETE);
    assert_calls("history:item:2", "history:go", NULL);

    can_go_forward = FALSE;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\x09"), ==, RESULT_COMPLETE);
    assert_calls(NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "r"), ==, RESULT_COMPLETE);
    assert_calls("reload", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "R"), ==, RESULT_COMPLETE);
    assert_calls("reload:nocache", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\x03"), ==, RESULT_COMPLETE);
    assert_calls("stop", NULL);
    free_client(c);
}

static void test_open_clipboard(void)
{
    Client *c = new_client();

    clipboard_primary = g_strdup("http://p/");
    g_assert_cmpint(press(c, "p"), ==, RESULT_COMPLETE);
    assert_calls("load:http://p/:current", NULL);

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "P"), ==, RESULT_COMPLETE);
    assert_calls("load:http://p/:tab", NULL);

    /* without the primary clipboard the selection clipboard is used */
    g_clear_pointer(&clipboard_primary, g_free);
    clipboard_selection = g_strdup("http://s/");
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "p"), ==, RESULT_COMPLETE);
    assert_calls("load:http://s/:current", NULL);

    /* a given register takes precedence over the clipboards */
    register_values['a'] = g_strdup("http://r/");
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\"ap"), ==, RESULT_COMPLETE);
    assert_calls("load:http://r/:current", NULL);

    /* an unset register is an error */
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "\"bp"), ==, RESULT_ERROR);
    assert_calls(NULL);

    /* without any clipboard source nothing is loaded */
    g_clear_pointer(&clipboard_selection, g_free);
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "p"), ==, RESULT_ERROR);
    assert_calls(NULL);
    free_client(c);
}

static void test_open_closed_page(void)
{
    Client *c = new_client();
    char *file = NULL, *content = NULL;
    int fd;

    g_assert_null(vb.files[FILES_CLOSED]);
    g_assert_cmpint(press(c, "u"), ==, RESULT_ERROR);
    assert_calls(NULL);

    fd = g_file_open_tmp("vimb-test-closed-XXXXXX", &file, NULL);
    g_assert_cmpint(fd, >=, 0);
    g_assert_true(g_close(fd, NULL));
    g_assert_true(g_file_set_contents(file,
        "http://one/\nhttp://two/\n", -1, NULL));
    vb.files[FILES_CLOSED] = file;

    g_assert_cmpint(press(c, "u"), ==, RESULT_COMPLETE);
    assert_calls("load:http://one/:current", NULL);
    g_assert_true(g_file_get_contents(file, &content, NULL, NULL));
    g_assert_true(g_str_has_prefix(content, "http://two/"));
    g_free(content);
    content = NULL;

    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "U"), ==, RESULT_COMPLETE);
    assert_calls("load:http://two/:tab", NULL);

    /* an empty file holds no closed page */
    g_assert_true(g_file_set_contents(file, "", -1, NULL));
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "u"), ==, RESULT_ERROR);
    assert_calls(NULL);

    vb.files[FILES_CLOSED] = NULL;
    g_unlink(file);
    g_free(file);
    free_client(c);
}

static void test_zoom(void)
{
    Client *c = new_client();

    zoom_level = 1.0;
    g_assert_cmpint(press(c, "zi"), ==, RESULT_COMPLETE);
    assert_calls("zoom:text-only:1", "zoom:set:1.10", NULL);

    zoom_level = 1.0;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "zI"), ==, RESULT_COMPLETE);
    assert_calls("zoom:text-only:0", "zoom:set:1.10", NULL);

    zoom_level = 1.0;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "zo"), ==, RESULT_COMPLETE);
    assert_calls("zoom:text-only:1", "zoom:set:0.90", NULL);

    zoom_level = 1.0;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "zO"), ==, RESULT_COMPLETE);
    assert_calls("zoom:text-only:0", "zoom:set:0.90", NULL);

    zoom_level = 1.0;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "3zi"), ==, RESULT_COMPLETE);
    assert_calls("zoom:text-only:1", "zoom:set:1.30", NULL);

    zoom_level = 2.0;
    c->config.default_zoom = 100;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "zz"), ==, RESULT_COMPLETE);
    assert_calls("zoom:text-only:0", "zoom:set:1.00", NULL);

    zoom_level = 2.0;
    c->config.default_zoom = 150;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "zz"), ==, RESULT_COMPLETE);
    assert_calls("zoom:text-only:0", "zoom:set:1.50", NULL);

    zoom_level = 1.0;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "zx"), ==, RESULT_ERROR);
    assert_calls(NULL);
    free_client(c);
}

static void test_inspector(void)
{
    Client *c = new_client();

    inspector_attached = TRUE;
    developer_extras   = TRUE;
    g_assert_cmpint(press(c, "gF"), ==, RESULT_COMPLETE);
    assert_calls("inspector:close", NULL);

    inspector_attached = FALSE;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gF"), ==, RESULT_COMPLETE);
    assert_calls("inspector:show", NULL);

    developer_extras = FALSE;
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gF"), ==, RESULT_ERROR);
    assert_calls("echo:webinspector is not enabled", NULL);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_true(last_echo_hide);
    free_client(c);
}

static void test_view_source(void)
{
    Client *c = new_client();
    static int resource;
    GObject *request1, *request2;
    GAsyncReadyCallback callback1, callback2;
    gpointer user_data1, user_data2;
    gpointer weak1 = NULL, weak2 = NULL;

    g_assert_cmpint(press(c, "gf"), ==, RESULT_ERROR);
    g_assert_null(c->state.view_source);
    assert_calls(NULL);

    main_resource = (WebKitWebResource*)&resource;
    g_assert_cmpint(press(c, "gf"), ==, RESULT_COMPLETE);
    request1 = c->state.view_source;
    g_assert_nonnull(request1);
    g_assert_nonnull(view_source_callback);
    callback1 = view_source_callback;
    user_data1 = view_source_user_data;
    g_assert_true(user_data1 == (gpointer)request1);
    weak1 = request1;
    g_object_add_weak_pointer(request1, &weak1);

    /* a second request clears the client of the still pending first one */
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gf"), ==, RESULT_COMPLETE);
    request2 = c->state.view_source;
    g_assert_nonnull(request2);
    g_assert_true(request2 != request1);
    g_assert_null(g_object_get_data(request1, "client"));
    callback2 = view_source_callback;
    user_data2 = view_source_user_data;
    g_assert_true(user_data2 == (gpointer)request2);
    weak2 = request2;
    g_object_add_weak_pointer(request2, &weak2);

    /* the callback of the replaced request spawns nothing */
    callback1((GObject*)main_resource, NULL, user_data1);
    assert_calls(NULL);
    g_assert_null(weak1);
    g_assert_true(c->state.view_source == request2);

    /* the current request hands the source over to the editor */
    callback2((GObject*)main_resource, NULL, user_data2);
    assert_calls("editor:html", NULL);
    g_assert_null(c->state.view_source);
    g_assert_null(weak2);

    /* tab closed before the data arrives: nothing is spawned */
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "gf"), ==, RESULT_COMPLETE);
    request1 = c->state.view_source;
    g_assert_nonnull(request1);
    weak1 = request1;
    g_object_add_weak_pointer(request1, &weak1);
    callback1 = view_source_callback;
    user_data1 = view_source_user_data;
    g_object_set_data(request1, "client", NULL);
    c->state.view_source = NULL;
    callback1((GObject*)main_resource, NULL, user_data1);
    assert_calls(NULL);
    g_assert_null(weak1);

    main_resource = NULL;
    free_client(c);
}

static void test_focus_last_active(void)
{
    Client *c = new_client();
    const char *js = "js-sync:if (typeof vimb_input_mode_element !== 'undefined' "
        "&& vimb_input_mode_element) { vimb_input_mode_element.focus(); 1; } "
        "else 0;";

    sync_variant = g_variant_new("(bs)", TRUE, "1");
    g_assert_cmpint(press(c, "i"), ==, RESULT_COMPLETE);
    assert_calls(js, NULL);

    g_variant_unref(sync_variant);
    sync_variant = g_variant_new("(bs)", TRUE, "0");
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "i"), ==, RESULT_COMPLETE);
    assert_calls(js, "focus_input", NULL);

    g_variant_unref(sync_variant);
    sync_variant = g_variant_new("(bs)", FALSE, "1");
    g_ptr_array_set_size(calls, 0);
    g_assert_cmpint(press(c, "i"), ==, RESULT_ERROR);
    assert_calls(js, NULL);

    g_variant_unref(sync_variant);
    sync_variant = NULL;
    g_ptr_array_set_size(calls, 0);
    g_test_expect_message(NULL, G_LOG_LEVEL_WARNING, "*failed to evaluate js*");
    g_assert_cmpint(press(c, "i"), ==, RESULT_ERROR);
    g_test_assert_expected_messages();
    assert_calls(js, NULL);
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
    g_test_add_func("/test-normal/prompt/ex", test_ex_prompts);
    g_test_add_func("/test-normal/prompt/hint", test_hint_prompts);
    g_test_add_func("/test-normal/tab/switching", test_tab_switching);
    g_test_add_func("/test-normal/g/commands", test_g_commands);
    g_test_add_func("/test-normal/g/go-up-uri", test_go_up_uri);
    g_test_add_func("/test-normal/increment/decrement", test_increment_decrement);
    g_test_add_func("/test-normal/open/input", test_input_open);
    g_test_add_func("/test-normal/scroll/keys", test_scrolling);
    g_test_add_func("/test-normal/search/next-prev", test_search);
    g_test_add_func("/test-normal/search/selection", test_search_selection);
    g_test_add_func("/test-normal/quit-queue-yank", test_quit_queue_yank);
    g_test_add_func("/test-normal/fire/search-active", test_fire);
    g_test_add_func("/test-normal/prevnext/links", test_prevnext);
    g_test_add_func("/test-normal/mark/local", test_local_marks);
    g_test_add_func("/test-normal/mark/global", test_global_marks);
    g_test_add_func("/test-normal/navigate/history", test_navigation_history);
    g_test_add_func("/test-normal/open/clipboard", test_open_clipboard);
    g_test_add_func("/test-normal/open/closed-page", test_open_closed_page);
    g_test_add_func("/test-normal/zoom/levels", test_zoom);
    g_test_add_func("/test-normal/inspector/toggle", test_inspector);
    g_test_add_func("/test-normal/view-source/request", test_view_source);
    g_test_add_func("/test-normal/focus/last-active", test_focus_last_active);

    return g_test_run();
}
