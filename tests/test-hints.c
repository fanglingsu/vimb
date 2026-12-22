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
#include <string.h>
#include <webkit/webkit.h>
#include <jsc/jsc.h>
#include <src/ascii.h>
#include <src/command.h>
#include <src/hints.h>
#include <src/input.h>
#include <src/main.h>
#include <src/map.h>
#include <src/normal.h>

/* provide a minimal Vimb struct required by hints.c */
struct Vimb vb;

/*
 * hints.c talks to the web process through WebKit, and acts on the browser
 * through vb_*, command_* and friends. The test binary defines its own
 * versions of these, which the dynamic linker prefers over the ones of
 * vimb.so and libwebkit. They record the calls and answer the evaluated
 * scripts with prepared results.
 */

static GPtrArray *calls;     /* log of all calls as strings */
static GPtrArray *js_calls;  /* scripts passed to the web process */
static GQueue    replies;    /* results for the evaluated scripts, "" if empty */
static char      *current_reply;
static gboolean  current_reply_is_string;
static JSCContext *jsc;
static WebKitSettings *wk_settings;
static MessageType last_echo_type;

#define REPLY_NOT_A_STRING ((char*)1)

static void log_call(const char *fmt, ...) G_GNUC_PRINTF(1, 2);
static void log_call(const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    g_ptr_array_add(calls, g_strdup_vprintf(fmt, args));
    va_end(args);
}

void webkit_web_view_evaluate_javascript(WebKitWebView *view, const char *script,
        gssize length, const char *world_name, const char *source_uri,
        GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data)
{
    char *reply;

    g_ptr_array_add(js_calls, g_strdup(script));
    if (!callback) {
        return;
    }
    reply = g_queue_pop_head(&replies);
    g_free(current_reply);
    current_reply_is_string = reply != REPLY_NOT_A_STRING;
    current_reply = (reply && reply != REPLY_NOT_A_STRING) ? reply : g_strdup("");
    callback(G_OBJECT(view), NULL, user_data);
}

JSCValue *webkit_web_view_evaluate_javascript_finish(WebKitWebView *view,
        GAsyncResult *result, GError **error)
{
    return current_reply_is_string
        ? jsc_value_new_string(jsc, current_reply)
        : jsc_value_new_number(jsc, 42);
}

WebKitSettings *webkit_web_view_get_settings(WebKitWebView *view)
{
    return wk_settings;
}

void vb_echo(Client *c, MessageType type, gboolean hide, const char *error, ...)
{
    va_list args;
    char *msg;

    va_start(args, error);
    msg = g_strdup_vprintf(error, args);
    va_end(args);
    last_echo_type = type;
    log_call("echo:%s", msg);
    g_free(msg);
}

void vb_enter(Client *c, char id)
{
    log_call("enter:%c", id);
}

void vb_input_set_text(Client *c, const char *text)
{
    log_call("input:%s", text);
}

void vb_statusbar_show_hover_url(Client *c, VbLinkType type, const char *uri)
{
    log_call("hover:%d:%s", type, uri ? uri : "(null)");
}

void vb_register_add(Client *c, char buf, const char *value)
{
    log_call("register:%c:%s", buf, value);
}

gboolean vb_load_uri(Client *c, const Arg *arg)
{
    log_call("load:%s:%s", arg->s,
        arg->i == TARGET_CURRENT ? "current" : arg->i == TARGET_TAB ? "tab"
        : arg->i == TARGET_TAB_BG ? "tab-bg" : "?");

    return TRUE;
}

gboolean command_save(Client *c, const Arg *arg)
{
    log_call("save:%s:%s", arg->s, arg->i == COMMAND_SAVE_URI ? "uri" : "?");

    return TRUE;
}

gboolean command_yank(Client *c, const Arg *arg, char buf)
{
    log_call("yank:%s:%s:%c", arg->s, arg->i == COMMAND_YANK_ARG ? "arg" : "?",
        buf ? buf : '-');

    return TRUE;
}

gboolean command_queue(Client *c, const Arg *arg)
{
    log_call("queue:%s:%s", arg->s,
        arg->i == COMMAND_QUEUE_PUSH ? "push"
        : arg->i == COMMAND_QUEUE_UNSHIFT ? "unshift" : "?");

    return TRUE;
}

void map_handle_string(Client *c, const char *str, gboolean use_map)
{
    log_call("keys:%s", str);
}

VbResult input_open_editor(Client *c)
{
    log_call("editor");

    return RESULT_COMPLETE;
}

VbResult normal_keypress(Client *c, int key)
{
    log_call("normal:%d", key);

    return RESULT_COMPLETE;
}

static void add_setting(Client *c, const char *name, DataType type, const char *s, int i)
{
    Setting *set = g_new0(Setting, 1);

    set->name = name;
    set->type = type;
    if (type == TYPE_CHAR) {
        set->value.s = g_strdup(s);
    } else {
        set->value.i = i;
    }
    g_hash_table_insert(c->config.settings, (char*)name, set);
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);
    GObject *fake_view;

    /* The functions in hints.c only pass the web view on. It must be a
     * valid web view for the type checks of the callbacks, but is never
     * used by anything real, so a bare instance with the right class does. */
    fake_view = g_malloc0(sizeof(GObject));
    ((GTypeInstance*)fake_view)->g_class = g_type_class_ref(WEBKIT_TYPE_WEB_VIEW);
    c->webview = (WebKitWebView*)fake_view;
    c->mode    = g_new0(Mode, 1);
    c->mode->id = 'c';
    c->config.settings = g_hash_table_new(g_str_hash, g_str_equal);
    add_setting(c, "hint-keys", TYPE_CHAR, "asdf", 0);
    add_setting(c, "x-hint-command", TYPE_CHAR, ":o <C-R>;", 0);
    add_setting(c, "hint-follow-last", TYPE_BOOLEAN, NULL, FALSE);
    add_setting(c, "hint-keys-same-length", TYPE_BOOLEAN, NULL, FALSE);
    add_setting(c, "hint-match-element", TYPE_BOOLEAN, NULL, TRUE);
    add_setting(c, "hint-timeout", TYPE_INTEGER, NULL, 0);
    vb.clients = c;

    g_ptr_array_set_size(calls, 0);
    g_ptr_array_set_size(js_calls, 0);
    g_object_set(wk_settings, "javascript-can-open-windows-automatically", FALSE,
        "enable-javascript", TRUE, NULL);

    return c;
}

static void free_client(Client *c)
{
    GHashTableIter iter;
    gpointer value;

    hints_cleanup(c);
    g_hash_table_iter_init(&iter, c->config.settings);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        Setting *s = value;

        if (s->type == TYPE_CHAR) {
            g_free(s->value.s);
        }
        g_free(s);
    }
    g_hash_table_destroy(c->config.settings);
    while (!g_queue_is_empty(&replies)) {
        char *r = g_queue_pop_head(&replies);
        if (r != REPLY_NOT_A_STRING) {
            g_free(r);
        }
    }
    g_free(c->webview);
    g_free(c->mode);
    g_free(c);
    vb.clients = NULL;
}

static void set_setting_int(Client *c, const char *name, int value)
{
    ((Setting*)g_hash_table_lookup(c->config.settings, name))->value.i = value;
}

static void set_setting_bool(Client *c, const char *name, gboolean value)
{
    ((Setting*)g_hash_table_lookup(c->config.settings, name))->value.b = value;
}

static void queue_reply(const char *reply)
{
    g_queue_push_tail(&replies, reply ? g_strdup(reply) : REPLY_NOT_A_STRING);
}

static gboolean has_call(const char *call)
{
    for (guint i = 0; i < calls->len; i++) {
        if (!strcmp(g_ptr_array_index(calls, i), call)) {
            return TRUE;
        }
    }

    return FALSE;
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

static void assert_js(const char *first, ...)
{
    va_list args;
    guint i = 0;
    const char *expected;

    va_start(args, first);
    for (expected = first; expected; expected = va_arg(args, const char*)) {
        g_assert_cmpuint(i, <, js_calls->len);
        g_assert_cmpstr(g_ptr_array_index(js_calls, i), ==, expected);
        i++;
    }
    va_end(args);
    g_assert_cmpuint(js_calls->len, ==, i);
}

/* Starts a hinting session and forgets about the calls of the start. */
static void start_hints(Client *c, const char *prompt)
{
    c->mode->flags &= ~FLAG_HINTING;
    hints_create(c, prompt);
    g_ptr_array_set_size(calls, 0);
    g_ptr_array_set_size(js_calls, 0);
}

static void wait_ms(guint ms)
{
    gint64 end = g_get_monotonic_time() + (gint64)ms * 1000;

    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(NULL, FALSE);
        g_usleep(1000);
    }
}

static void test_parse_prompt(void)
{
    unsigned int i;
    struct {
        const char *prompt;
        gboolean    valid;
        char        mode;
        gboolean    gmode;
    } data[] = {
        {";o", TRUE, 'o', FALSE},
        {";t", TRUE, 't', FALSE},
        /* additional chars after the prompt are ignored */
        {";ofoo", TRUE, 'o', FALSE},
        {"g;o", TRUE, 'o', TRUE},
        {"g;y", TRUE, 'y', TRUE},
        /* modes valid only without g */
        {"g;e", FALSE, 0, FALSE},
        {"g;k", FALSE, 0, FALSE},
        {";z", FALSE, 0, FALSE},
        /* incomplete or foreign prompts */
        {";", FALSE, 0, FALSE},
        {"g;", FALSE, 0, FALSE},
        {"g", FALSE, 0, FALSE},
        {"", FALSE, 0, FALSE},
        {"o", FALSE, 0, FALSE},
    };

    for (i = 0; i < LENGTH(data); i++) {
        char mode = 'X';
        gboolean gmode = FALSE;

        g_assert_cmpint(hints_parse_prompt(data[i].prompt, &mode, &gmode), ==, data[i].valid);
        if (data[i].valid) {
            g_assert_cmpint(mode, ==, data[i].mode);
            g_assert_cmpint(gmode, ==, data[i].gmode);
        } else {
            /* outputs stay untouched for invalid prompts */
            g_assert_cmpint(mode, ==, 'X');
            g_assert_false(gmode);
        }
    }
}

static void test_parse_prompt_null(void)
{
    g_assert_false(hints_parse_prompt(NULL, NULL, NULL));
    /* output pointers are optional */
    g_assert_true(hints_parse_prompt(";o", NULL, NULL));
}


static void test_result_error_clears_hover_url(void)
{
    Client *c = new_client();

    g_assert_false(hints_handle_result(c, NULL));
    g_assert_false(hints_handle_result(c, "ERROR:no hints"));
    assert_calls("hover:0:(null)", "hover:0:(null)", NULL);
    free_client(c);
}

static void test_result_over_shows_url(void)
{
    Client *c = new_client();

    g_assert_true(hints_handle_result(c, "OVER:A:http://link/"));
    g_assert_true(hints_handle_result(c, "OVER:I:http://image.png"));
    /* without url there is nothing to show */
    g_assert_true(hints_handle_result(c, "OVER:A:"));
    assert_calls("hover:1:http://link/", "hover:2:http://image.png", NULL);
    free_client(c);
}

static void test_result_unknown_is_ignored(void)
{
    Client *c = new_client();

    g_assert_true(hints_handle_result(c, "FOO:bar"));
    g_assert_true(hints_handle_result(c, ""));
    assert_calls(NULL);
    free_client(c);
}

static void test_result_done_leaves_command_mode(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    g_assert_true(hints_handle_result(c, "DONE:"));
    assert_calls("enter:n", NULL);

    /* other modes than the command mode stay as they are - the click of the
     * hint may have switched into the input mode */
    g_ptr_array_set_size(calls, 0);
    c->mode->id = 'i';
    hints_handle_result(c, "DONE:");
    assert_calls(NULL);

    /* g-mode hinting goes on after a fire */
    start_hints(c, "g;o");
    c->mode->id = 'c';
    hints_handle_result(c, "DONE:");
    assert_calls(NULL);
    free_client(c);
}

static void test_result_insert_enters_input_mode(void)
{
    Client *c = new_client();

    start_hints(c, ";i");
    hints_handle_result(c, "INSERT:");
    assert_calls("enter:i", NULL);

    /* the editor is opened for the ;e hints */
    start_hints(c, ";e");
    hints_handle_result(c, "INSERT:");
    assert_calls("enter:i", "editor", NULL);
    free_client(c);
}

static void test_result_data_per_mode(void)
{
    unsigned int i;
    struct {
        const char *prompt;
        const char *calls[6];
    } data[] = {
        /* open image in current tab, new tab or background tab */
        {";i", {"enter:n", "register:;:http://x/", "load:http://x/:current", NULL}},
        {";I", {"enter:n", "register:;:http://x/", "load:http://x/:tab", NULL}},
        {"g;I", {"register:;:http://x/", "load:http://x/:tab-bg", NULL}},
        /* put the command for the url into the input box, this is no g-mode */
        {";O", {"enter:n", "register:;:http://x/", "echo::open http://x/", "enter:c", NULL}},
        {";T", {"enter:n", "register:;:http://x/", "echo::tabopen http://x/", "enter:c", NULL}},
        {";s", {"enter:n", "register:;:http://x/", "save:http://x/:uri", NULL}},
        {";x", {"enter:n", "register:;:http://x/", "keys::o <C-R>;", NULL}},
        {";y", {"enter:n", "register:;:http://x/", "yank:http://x/:arg:-", NULL}},
        {"g;Y", {"register:;:http://x/", "yank:http://x/:arg:-", NULL}},
        {";p", {"enter:n", "register:;:http://x/", "queue:http://x/:push", NULL}},
        {";P", {"enter:n", "register:;:http://x/", "queue:http://x/:unshift", NULL}},
        /* modes without data handling only fill the register */
        {";k", {"enter:n", "register:;:http://x/", NULL}},
    };

    for (i = 0; i < LENGTH(data); i++) {
        Client *c = new_client();
        guint n;

        start_hints(c, data[i].prompt);
        g_assert_true(hints_handle_result(c, "DATA:http://x/"));
        for (n = 0; data[i].calls[n]; n++) {
            g_assert_cmpuint(n, <, calls->len);
            g_assert_cmpstr(g_ptr_array_index(calls, n), ==, data[i].calls[n]);
        }
        g_assert_cmpuint(calls->len, ==, n);
        free_client(c);
    }
}

static void test_result_data_yank_uses_current_register(void)
{
    Client *c = new_client();

    c->state.current_register = 'a';
    start_hints(c, ";y");
    hints_handle_result(c, "DATA:text");
    g_assert_true(has_call("yank:text:arg:a"));
    free_client(c);
}

static void test_create_invalid_prompt(void)
{
    Client *c = new_client();

    /* nothing happens if there is no hinting running */
    hints_create(c, ";z");
    hints_create(c, "foo");
    assert_calls(NULL);
    assert_js(NULL);
    g_assert_false(c->mode->flags & FLAG_HINTING);

    /* a running hinting is left */
    start_hints(c, ";o");
    g_assert_true(c->mode->flags & FLAG_HINTING);
    hints_create(c, "foo");
    assert_calls("enter:n", NULL);
    free_client(c);
}

static void test_create_initializes_script(void)
{
    Client *c = new_client();

    hints_create(c, ";o");
    g_assert_true(c->mode->flags & FLAG_HINTING);
    assert_js("hints.init('o', false, 500, 'asdf', false, false);", NULL);

    /* settings are passed on */
    c->mode->flags &= ~FLAG_HINTING;
    set_setting_bool(c, "hint-follow-last", TRUE);
    set_setting_bool(c, "hint-keys-same-length", TRUE);
    g_ptr_array_set_size(js_calls, 0);
    hints_create(c, "g;y");
    assert_js("hints.init('y', true, 500, 'asdf', true, true);", NULL);
    g_assert_true(hints_is_gmode());
    free_client(c);
}

static void test_create_new_tab_flags(void)
{
    unsigned int i;
    struct {
        const char *prompt;
        gboolean    new_tab;
        gboolean    background;
        gboolean    gmode;
    } data[] = {
        {";o", FALSE, FALSE, FALSE},
        {";t", TRUE, FALSE, FALSE},
        /* in g-mode o and t both open background tabs */
        {"g;o", TRUE, TRUE, TRUE},
        {"g;t", TRUE, TRUE, TRUE},
        {"g;y", FALSE, FALSE, TRUE},
    };

    for (i = 0; i < LENGTH(data); i++) {
        Client *c = new_client();

        hints_create(c, data[i].prompt);
        g_assert_cmpint(c->state.open_in_new_tab, ==, data[i].new_tab);
        g_assert_cmpint(c->state.open_in_background, ==, data[i].background);
        g_assert_cmpint(hints_is_gmode(), ==, data[i].gmode);
        free_client(c);
    }
}

static void test_create_enables_window_open_and_javascript(void)
{
    Client *c = new_client();
    gboolean open_win, javascript;

    g_object_set(wk_settings, "enable-javascript", FALSE, NULL);
    hints_create(c, ";o");
    g_object_get(wk_settings, "javascript-can-open-windows-automatically", &open_win,
        "enable-javascript", &javascript, NULL);
    /* the hint script needs both while it is active */
    g_assert_true(open_win);
    g_assert_true(javascript);
    free_client(c);
}

static void test_create_filter(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    hints_create(c, ";ofoo");
    assert_js("hints.filter(\"foo\");", NULL);

    /* quotes in the filter are escaped for the script */
    g_ptr_array_set_size(js_calls, 0);
    hints_create(c, ";oa\"b");
    assert_js("hints.filter(\"a\\\"b\");", NULL);

    /* the g prompt is one char longer */
    start_hints(c, "g;o");
    hints_create(c, "g;ofoo");
    assert_js("hints.filter(\"foo\");", NULL);

    /* no filtering if the elements should not be matched */
    start_hints(c, ";o");
    set_setting_bool(c, "hint-match-element", FALSE);
    hints_create(c, ";ofoo");
    assert_js(NULL);
    free_client(c);
}

static void test_simple_script_calls(void)
{
    Client *c = new_client();

    hints_fire(c);
    hints_focus_next(c, FALSE);
    hints_focus_next(c, TRUE);
    hints_increment_uri(c, 3);
    hints_run(c, "foo();");
    assert_js("hints.fire();", "hints.focus(false);", "hints.focus(true);",
        "hints.incrementUri(3);", "foo();", NULL);
    free_client(c);
}

static void test_keypress_commands(void)
{
    Client *c = new_client();

    g_assert_cmpint(hints_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpint(hints_keypress(c, KEY_TAB), ==, RESULT_COMPLETE);
    g_assert_cmpint(hints_keypress(c, KEY_SHIFT_TAB), ==, RESULT_COMPLETE);
    assert_js("hints.fire();", "hints.focus(false);", "hints.focus(true);", NULL);
    free_client(c);
}

static void test_keypress_scrolling_goes_to_normal_mode(void)
{
    Client *c = new_client();

    /* scroll keys are handled like in normal mode, ctrl-j and ctrl-k are
     * scroll keys written with ctrl */
    hints_keypress(c, CTRL('D'));
    hints_keypress(c, CTRL('U'));
    hints_keypress(c, CTRL('J'));
    hints_keypress(c, CTRL('K'));
    assert_calls("normal:4", "normal:21", "normal:106", "normal:107", NULL);
    assert_js(NULL);
    free_client(c);
}

static void test_keypress_typed_char_updates_hints(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    queue_reply("OVER:A:http://link/");
    g_assert_cmpint(hints_keypress(c, 'a'), ==, RESULT_COMPLETE);
    assert_js("hints.update(\"a\");", NULL);
    assert_calls("hover:1:http://link/", NULL);

    /* backspace asks for an update without new char */
    g_ptr_array_set_size(js_calls, 0);
    g_assert_cmpint(hints_keypress(c, CTRL('H')), ==, RESULT_COMPLETE);
    assert_js("hints.update(null);", NULL);
    free_client(c);
}

static void test_keypress_error_result(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    queue_reply("ERROR:no match");
    g_assert_cmpint(hints_keypress(c, 'x'), ==, RESULT_ERROR);

    queue_reply("ERROR:nothing to delete");
    g_assert_cmpint(hints_keypress(c, CTRL('H')), ==, RESULT_ERROR);
    free_client(c);
}

static void test_keypress_result_without_string(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    queue_reply(NULL);
    /* anything but a string counts as empty result, which is no error */
    g_assert_cmpint(hints_keypress(c, 'a'), ==, RESULT_COMPLETE);
    free_client(c);
}

static void test_keypress_fire_timeout(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    set_setting_int(c, "hint-timeout", 30);
    g_assert_cmpint(hints_keypress(c, 'a'), ==, RESULT_COMPLETE);
    g_ptr_array_set_size(js_calls, 0);

    /* the only match is fired after the timeout */
    wait_ms(120);
    assert_js("hints.fire();", NULL);

    /* other keys cancel the timeout */
    hints_keypress(c, 'b');
    g_ptr_array_set_size(js_calls, 0);
    hints_keypress(c, KEY_TAB);
    wait_ms(120);
    assert_js("hints.focus(false);", NULL);
    free_client(c);
}

static void test_cleanup_cancels_fire_timeout(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    set_setting_int(c, "hint-timeout", 30);
    hints_keypress(c, 'a');
    g_ptr_array_set_size(js_calls, 0);

    /* the timeout must not fire on a client that is gone */
    hints_cleanup(c);
    wait_ms(120);
    assert_js(NULL);
    free_client(c);
}

static void test_clear(void)
{
    Client *c = new_client();

    /* nothing to do without hinting */
    hints_clear(c);
    assert_calls(NULL);
    assert_js(NULL);

    start_hints(c, ";o");
    hints_clear(c);
    g_assert_false(c->mode->flags & FLAG_HINTING);
    assert_calls("input:", NULL);
    assert_js("hints.clear(true);", NULL);
    free_client(c);
}

static void test_clear_restores_settings(void)
{
    Client *c = new_client();
    gboolean open_win, javascript;

    g_object_set(wk_settings, "enable-javascript", FALSE, NULL);
    start_hints(c, ";o");
    hints_clear(c);

    g_object_get(wk_settings, "javascript-can-open-windows-automatically", &open_win, NULL);
    g_assert_false(open_win);
    /* JavaScript stays on a moment, the frames need it to clean up */
    g_object_get(wk_settings, "enable-javascript", &javascript, NULL);
    g_assert_true(javascript);
    wait_ms(450);
    g_object_get(wk_settings, "enable-javascript", &javascript, NULL);
    g_assert_false(javascript);
    free_client(c);
}

static void test_clear_keeps_javascript_the_user_enabled(void)
{
    Client *c = new_client();
    gboolean javascript;

    start_hints(c, ";o");
    hints_clear(c);
    wait_ms(450);
    g_object_get(wk_settings, "enable-javascript", &javascript, NULL);
    g_assert_true(javascript);
    free_client(c);
}

static void test_cleanup_cancels_javascript_restore(void)
{
    Client *c = new_client();
    gboolean javascript;

    g_object_set(wk_settings, "enable-javascript", FALSE, NULL);
    start_hints(c, ";o");
    hints_clear(c);
    /* the delayed restore would touch the web view of the freed client */
    hints_cleanup(c);
    wait_ms(450);
    g_object_get(wk_settings, "enable-javascript", &javascript, NULL);
    g_assert_true(javascript);
    free_client(c);
}

static void test_clear_resets_new_tab_flags_only_in_gmode(void)
{
    Client *c = new_client();

    start_hints(c, ";t");
    g_assert_true(c->state.open_in_new_tab);
    hints_clear(c);
    /* the pending navigation of a fired hint needs the flag */
    g_assert_true(c->state.open_in_new_tab);

    c->state.open_in_new_tab = FALSE;
    start_hints(c, "g;t");
    g_assert_true(c->state.open_in_background);
    hints_clear(c);
    g_assert_false(c->state.open_in_new_tab);
    g_assert_false(c->state.open_in_background);
    free_client(c);
}

static void test_async_result_after_leaving_hinting_is_dropped(void)
{
    Client *c = new_client();

    start_hints(c, ";o");
    queue_reply("DONE:");
    hints_fire(c);
    g_assert_true(has_call("enter:n"));

    /* once hinting was left the late result is outdated */
    c->mode->flags &= ~FLAG_HINTING;
    g_ptr_array_set_size(calls, 0);
    queue_reply("DONE:");
    hints_fire(c);
    assert_calls(NULL);
    free_client(c);
}

static void test_needs_display(void)
{
    g_test_skip("no display available");
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    calls       = g_ptr_array_new_with_free_func(g_free);
    js_calls    = g_ptr_array_new_with_free_func(g_free);

    g_test_add_func("/test-hints/parse-prompt", test_parse_prompt);
    g_test_add_func("/test-hints/parse-prompt-null", test_parse_prompt_null);

    /* the WebKit classes need a display, even if there is no web view */
    if (!gtk_init_check()) {
        g_test_add_func("/test-hints/needs-display", test_needs_display);
        return g_test_run();
    }
    jsc         = jsc_context_new();
    wk_settings = webkit_settings_new();

    g_test_add_func("/test-hints/result/error", test_result_error_clears_hover_url);
    g_test_add_func("/test-hints/result/over", test_result_over_shows_url);
    g_test_add_func("/test-hints/result/unknown", test_result_unknown_is_ignored);
    g_test_add_func("/test-hints/result/done", test_result_done_leaves_command_mode);
    g_test_add_func("/test-hints/result/insert", test_result_insert_enters_input_mode);
    g_test_add_func("/test-hints/result/data-per-mode", test_result_data_per_mode);
    g_test_add_func("/test-hints/result/data-yank-register", test_result_data_yank_uses_current_register);
    g_test_add_func("/test-hints/create/invalid-prompt", test_create_invalid_prompt);
    g_test_add_func("/test-hints/create/init-script", test_create_initializes_script);
    g_test_add_func("/test-hints/create/new-tab-flags", test_create_new_tab_flags);
    g_test_add_func("/test-hints/create/enables-js-and-window-open", test_create_enables_window_open_and_javascript);
    g_test_add_func("/test-hints/create/filter", test_create_filter);
    g_test_add_func("/test-hints/script-calls", test_simple_script_calls);
    g_test_add_func("/test-hints/keypress/commands", test_keypress_commands);
    g_test_add_func("/test-hints/keypress/scrolling", test_keypress_scrolling_goes_to_normal_mode);
    g_test_add_func("/test-hints/keypress/typed-char", test_keypress_typed_char_updates_hints);
    g_test_add_func("/test-hints/keypress/error-result", test_keypress_error_result);
    g_test_add_func("/test-hints/keypress/result-without-string", test_keypress_result_without_string);
    g_test_add_func("/test-hints/keypress/fire-timeout", test_keypress_fire_timeout);
    g_test_add_func("/test-hints/cleanup/fire-timeout", test_cleanup_cancels_fire_timeout);
    g_test_add_func("/test-hints/clear", test_clear);
    g_test_add_func("/test-hints/clear/restores-settings", test_clear_restores_settings);
    g_test_add_func("/test-hints/clear/keeps-user-javascript", test_clear_keeps_javascript_the_user_enabled);
    g_test_add_func("/test-hints/cleanup/javascript-restore", test_cleanup_cancels_javascript_restore);
    g_test_add_func("/test-hints/clear/new-tab-flags", test_clear_resets_new_tab_flags_only_in_gmode);
    g_test_add_func("/test-hints/async-result/outdated", test_async_result_after_leaving_hinting_is_dropped);

    return g_test_run();
}
