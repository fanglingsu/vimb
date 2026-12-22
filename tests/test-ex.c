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
#include <stdbool.h>
#include <string.h>
#include <glib/gstdio.h>
#include <src/ascii.h>
#include <src/autocmd.h>
#include <src/command.h>
#include <src/completion.h>
#include <src/ex.h>
#include <src/ext-proxy.h>
#include <src/file-storage.h>
#include <src/handler.h>
#include <src/history.h>
#include <src/main.h>
#include <src/map.h>
#include <src/setting.h>
#include <src/shortcut.h>

/* provide a minimal Vimb struct required by ex.c and map.c */
struct Vimb vb;

static MessageType last_echo_type;
static char *last_echo;
static gboolean last_echo_hide;
static gboolean last_echo_forced;

/* Records a message the way vb_echo()/vb_echo_force() of vimb.so would show
 * it in the input box. Both are overridden below, the browser output is not
 * available for the tests. */
static void record_echo(Client *c, MessageType type, gboolean hide, gboolean force,
        const char *format, va_list args)
{
    g_free(last_echo);
    last_echo         = g_strdup_vprintf(format, args);
    last_echo_type    = type;
    last_echo_hide    = hide;
    last_echo_forced  = force;

    /* like input_print() of main.c the message is shown in the input box */
    if (c && c->buffer) {
        gtk_text_buffer_set_text(c->buffer, last_echo, -1);
    }
}

/* Overrides the vb_echo of vimb.so, which needs a realized input box. */
void vb_echo(Client *c, MessageType type, gboolean hide, const char *error, ...)
{
    va_list args;

    va_start(args, error);
    record_echo(c, type, hide, FALSE, error, args);
    va_end(args);
}

/* Overrides the vb_echo_force of vimb.so, for the same reason. */
void vb_echo_force(Client *c, MessageType type, gboolean hide, const char *error, ...)
{
    va_list args;

    va_start(args, error);
    record_echo(c, type, hide, TRUE, error, args);
    va_end(args);
}

/*
 * The commands that take a bang only hand it on to the browser. These stubs
 * of the vimb.so functions record the arguments, so the tests can check what
 * the parser made out of the bang.
 */
static int quit_calls;
static gboolean quit_force;
static int quitall_calls;
static gboolean quitall_force;
static char *normal_keys;
static gboolean normal_use_map;
static char *augroup_name;
static gboolean augroup_delete;
static char *autocmd_text;
static gboolean autocmd_delete;
static gboolean augroup_result;
static gboolean autocmd_result;

gboolean vb_quit(Client *c, gboolean force)
{
    quit_calls++;
    quit_force = force;
    return TRUE;
}

gboolean vb_quit_all(gboolean force)
{
    quitall_calls++;
    quitall_force = force;
    return TRUE;
}

void map_handle_string(Client *c, const char *str, gboolean use_map)
{
    g_free(normal_keys);
    normal_keys    = g_strdup(str);
    normal_use_map = use_map;
}

gboolean autocmd_augroup(Client *c, char *name, gboolean delete)
{
    g_free(augroup_name);
    augroup_name   = g_strdup(name);
    augroup_delete = delete;
    return augroup_result;
}

gboolean autocmd_add(Client *c, char *name, gboolean delete)
{
    g_free(autocmd_text);
    autocmd_text   = g_strdup(name);
    autocmd_delete = delete;
    return autocmd_result;
}

/*
 * The commands that talk to the browser are replaced by recording stubs as
 * well, so their arguments and the resulting command return values can be
 * checked without a WebView. The definitions of the test binary are preferred
 * by the dynamic linker over the ones of vimb.so and libwebkit.
 */
static char entered_mode;
static int enter_calls;
static int load_uri_calls;
static int load_uri_target;
static char *load_uri;
static gboolean load_uri_result;
static int save_calls;
static int save_command;
static char *save_path;
static gboolean save_result;
static int eval_calls;
static char *eval_js;
static gboolean eval_with_callback;
static char *current_selection;
static int search_calls;
static int search_direction;
static char *search_query;
static gboolean search_committed;
static int input_style_updates;
static int statusbar_updates;
static int tab_close_calls;
static Client *tab_close_client;
static int tab_next_calls;
static int tab_prev_calls;
static int tab_goto_calls;
static int tab_goto_page;
static int tab_count;
static int clear_calls;
static unsigned int clear_types;
static GTimeSpan clear_timespan;

void vb_enter(Client *c, char id)
{
    entered_mode = id;
    enter_calls++;
}

gboolean vb_load_uri(Client *c, const Arg *arg)
{
    load_uri_calls++;
    load_uri_target = arg->i;
    OVERWRITE_STRING(load_uri, arg->s);
    return load_uri_result;
}

gboolean command_save(Client *c, const Arg *arg)
{
    save_calls++;
    save_command = arg->i;
    OVERWRITE_STRING(save_path, arg->s);
    return save_result;
}

void ext_proxy_eval_script(Client *c, char *js, GAsyncReadyCallback callback)
{
    eval_calls++;
    OVERWRITE_STRING(eval_js, js);
    eval_with_callback = (callback != NULL);
}

char *ext_proxy_get_current_selection(Client *c)
{
    return (current_selection) ? g_strdup(current_selection) : NULL;
}

/*
 * The input box editing runs against a real GtkTextBuffer, so only the parts
 * that would need a realized widget are replaced by recording stubs.
 */
void vb_input_update_style(Client *c)
{
    input_style_updates++;
}

void vb_statusbar_update(Client *c)
{
    statusbar_updates++;
}

gboolean command_search(Client *c, const Arg *arg, bool commit)
{
    search_calls++;
    search_direction = arg->i;
    OVERWRITE_STRING(search_query, arg->s);
    search_committed = commit;

    return TRUE;
}

void vb_tab_close(Client *c)
{
    tab_close_calls++;
    tab_close_client = c;
}

void vb_tab_next(void)
{
    tab_next_calls++;
}

void vb_tab_prev(void)
{
    tab_prev_calls++;
}

void vb_tab_goto(int n)
{
    tab_goto_calls++;
    tab_goto_page = n;
}

int vb_get_tab_count(void)
{
    return tab_count;
}

/*
 * Only the arguments of the data base clearing are of interest for the ex
 * commands, so the WebKit calls are replaced by fakes as well.
 */
static int data_manager;

WebKitWebsiteDataManager *webkit_network_session_get_website_data_manager(WebKitNetworkSession *session)
{
    return (WebKitWebsiteDataManager*)&data_manager;
}

void webkit_website_data_manager_clear(WebKitWebsiteDataManager *manager,
        WebKitWebsiteDataTypes types, GTimeSpan timespan, GCancellable *cancellable,
        GAsyncReadyCallback callback, gpointer user_data)
{
    clear_calls++;
    clear_types = types;
    clear_timespan = timespan;
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    map_init(c);
    g_free(last_echo);
    last_echo = NULL;
    last_echo_type = MSG_NORMAL;
    last_echo_hide = FALSE;
    last_echo_forced = FALSE;
    quit_calls = quitall_calls = 0;
    quit_force = quitall_force = FALSE;
    OVERWRITE_STRING(normal_keys, NULL);
    OVERWRITE_STRING(augroup_name, NULL);
    OVERWRITE_STRING(autocmd_text, NULL);
    augroup_result = autocmd_result = TRUE;
    entered_mode = '\0';
    enter_calls = 0;
    load_uri_calls = 0;
    load_uri_target = -1;
    OVERWRITE_STRING(load_uri, NULL);
    load_uri_result = TRUE;
    save_calls = 0;
    save_command = -1;
    OVERWRITE_STRING(save_path, NULL);
    save_result = TRUE;
    eval_calls = 0;
    OVERWRITE_STRING(eval_js, NULL);
    eval_with_callback = FALSE;
    OVERWRITE_STRING(current_selection, NULL);
    input_style_updates = 0;
    statusbar_updates = 0;
    search_calls = 0;
    search_direction = 0;
    OVERWRITE_STRING(search_query, NULL);
    search_committed = FALSE;
    tab_close_calls = 0;
    tab_close_client = NULL;
    tab_next_calls = tab_prev_calls = 0;
    tab_goto_calls = 0;
    tab_goto_page = -1;
    tab_count = 1;
    clear_calls = 0;
    clear_types = 0;
    clear_timespan = 0;

    return c;
}

static void free_client(Client *c)
{
    int i;

    for (i = 0; i < REG_SIZE; i++) {
        g_clear_pointer(&c->state.reg[i], g_free);
    }
    g_clear_pointer(&c->state.uri, g_free);
    g_clear_pointer(&c->state.title, g_free);
    if (c->config.settings) {
        g_hash_table_destroy(c->config.settings);
        c->config.settings = NULL;
    }
    if (c->config.shortcuts) {
        shortcut_free(c->config.shortcuts);
        c->config.shortcuts = NULL;
    }
    if (c->handler) {
        handler_free(c->handler);
        c->handler = NULL;
    }
    completion_cleanup(c);
    if (c->buffer) {
        g_object_unref(c->buffer);
        c->buffer = NULL;
    }
    map_cleanup(c);
    g_free(c);
}

/* The mapping list is built with prepend, so the newest map is first. */
static Map *nth_map(Client *c, guint n)
{
    return g_slist_nth_data(c->map.list, n);
}

static void test_command_abbreviation(void)
{
    unsigned int i;
    struct {
        const char *cmd;
        char        mode;
        gboolean    remap;
    } data[] = {
        {"nmap a b", 'n', TRUE},
        {"nm a b", 'n', TRUE},
        {"nn a b", 'n', FALSE},
        {"nnoremap a b", 'n', FALSE},
        {"imap a b", 'i', TRUE},
        {"ino a b", 'i', FALSE},
        {"cm a b", 'c', TRUE},
        {"cno a b", 'c', FALSE},
    };

    for (i = 0; i < LENGTH(data); i++) {
        Client *c = new_client();
        Map *m;

        g_assert_cmpint(ex_run_string(c, data[i].cmd, FALSE), ==, CMD_SUCCESS);
        g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
        m = nth_map(c, 0);
        g_assert_cmpint(m->mode, ==, data[i].mode);
        g_assert_cmpint(m->remap, ==, data[i].remap);
        free_client(c);
    }
}

static void test_leading_colons_whitespace_and_count(void)
{
    unsigned int i;
    const char *cmds[] = {":nmap a b", "  nmap a b", ": : nmap a b", "3nmap a b", "2 nmap a b"};

    for (i = 0; i < LENGTH(cmds); i++) {
        Client *c = new_client();

        g_assert_cmpint(ex_run_string(c, cmds[i], FALSE), ==, CMD_SUCCESS);
        g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
        free_client(c);
    }
}

static void test_lhs_escaping(void)
{
    Client *c = new_client();
    Map *m;

    /* a backslash escapes the whitespace within the lhs */
    g_assert_cmpint(ex_run_string(c, "nmap a\\ b cmd", FALSE), ==, CMD_SUCCESS);
    m = nth_map(c, 0);
    g_assert_cmpint(m->inlen, ==, 3);
    g_assert_cmpint(m->mappedlen, ==, 3);

    /* other escaped chars keep their backslash */
    g_assert_cmpint(ex_run_string(c, "nmap x\\y z", FALSE), ==, CMD_SUCCESS);
    m = nth_map(c, 0);
    g_assert_cmpint(m->inlen, ==, 3);
    g_assert_cmpint(m->mappedlen, ==, 1);
    free_client(c);
}

static void test_rhs_keeps_pipe_and_spaces_for_cmd_flag(void)
{
    Client *c = new_client();
    Map *m;

    /* commands with the CMD flag take everything up to the newline */
    g_assert_cmpint(ex_run_string(c, "nmap a :open x|y z", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    m = nth_map(c, 0);
    g_assert_cmpint(m->mappedlen, ==, strlen(":open x|y z"));
    free_client(c);
}

static void test_multiple_commands_separated_by_newline(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "nmap a b\nnmap c d\nimap e f", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 3);
    g_assert_cmpint(nth_map(c, 0)->mode, ==, 'i');
    g_assert_cmpint(nth_map(c, 2)->mode, ==, 'n');
    free_client(c);
}

static void test_unmap(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "nmap a b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "imap a b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "nunmap a", FALSE), ==, CMD_SUCCESS);
    /* only the map of the given mode is removed */
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    g_assert_cmpint(nth_map(c, 0)->mode, ==, 'i');
    g_assert_cmpint(ex_run_string(c, "iunmap a", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 0);
    free_client(c);
}

static void test_missing_arguments(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "nmap", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "nmap a", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "nunmap", FALSE), ==, CMD_ERROR);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 0);
    free_client(c);
}

static void test_unknown_command(void)
{
    Client *c = new_client();
    VbCmdResult res;

    res = ex_run_string(c, "bogus arg", FALSE);
    g_assert_cmpint(res, ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Unknown command: bogus");

    /* a known prefix with unknown rest is no match either */
    ex_run_string(c, "nmapx a b", FALSE);
    g_assert_cmpstr(last_echo, ==, "Unknown command: nmapx");

    /* very long names are cut for the message */
    ex_run_string(c, "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", FALSE);
    g_assert_cmpuint(strlen(last_echo), <=, strlen("Unknown command: ") + 19);

    /* an unknown command stops the processing of following commands */
    g_assert_cmpint(ex_run_string(c, "bogus\nnmap a b", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 0);
    free_client(c);
}

static void test_bang_quit(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "quit", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(quit_calls, ==, 1);
    g_assert_false(quit_force);

    g_assert_cmpint(ex_run_string(c, "quit!", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(quit_calls, ==, 2);
    g_assert_true(quit_force);

    /* the bang counts only if it sticks to the command name */
    ex_run_string(c, "quit !", FALSE);
    g_assert_false(quit_force);

    /* abbreviated, with leading colon and a following command */
    ex_run_string(c, ":q!", FALSE);
    g_assert_true(quit_force);

    ex_run_string(c, "quitall", FALSE);
    g_assert_cmpint(quitall_calls, ==, 1);
    g_assert_false(quitall_force);
    ex_run_string(c, "quitall!", FALSE);
    g_assert_cmpint(quitall_calls, ==, 2);
    g_assert_true(quitall_force);

    /* quit and quitall are different commands, a bang does not mix them up */
    g_assert_cmpint(quit_calls, ==, 4);
    free_client(c);
}

static void test_bang_normal(void)
{
    Client *c = new_client();

    /* without bang the mappings are applied */
    g_assert_cmpint(ex_run_string(c, "normal gg", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(normal_keys, ==, "gg");
    g_assert_true(normal_use_map);

    /* the bang is not part of the keys and turns the mappings off */
    ex_run_string(c, "normal! gg", FALSE);
    g_assert_cmpstr(normal_keys, ==, "gg");
    g_assert_false(normal_use_map);

    /* the keys may contain a bang themselves */
    ex_run_string(c, "normal! !x!", FALSE);
    g_assert_cmpstr(normal_keys, ==, "!x!");
    g_assert_false(normal_use_map);
    ex_run_string(c, "normal !x", FALSE);
    g_assert_cmpstr(normal_keys, ==, "!x");
    g_assert_true(normal_use_map);
    free_client(c);
}

static void test_bang_autocmd(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "augroup grp", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpstr(augroup_name, ==, "grp");
    g_assert_false(augroup_delete);

    ex_run_string(c, "augroup! grp", FALSE);
    g_assert_cmpstr(augroup_name, ==, "grp");
    g_assert_true(augroup_delete);

    ex_run_string(c, "autocmd grp LoadFinished * set x=y", FALSE);
    g_assert_cmpstr(autocmd_text, ==, "grp LoadFinished * set x=y");
    g_assert_false(autocmd_delete);

    ex_run_string(c, "autocmd! grp LoadFinished *", FALSE);
    g_assert_cmpstr(autocmd_text, ==, "grp LoadFinished *");
    g_assert_true(autocmd_delete);
    free_client(c);
}

static void test_bang_not_allowed(void)
{
    Client *c = new_client();

    /* commands without the bang flag reject it and run nothing */
    g_assert_cmpint(ex_run_string(c, "nmap! a b", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 0);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "No ! allowed after nmap");

    /* a bang later in the arguments is no bang */
    g_assert_cmpint(ex_run_string(c, "nmap a !", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpstr(nth_map(c, 0)->mapped, ==, "!");
    free_client(c);
}

static void test_empty_input(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(ex_run_string(c, NULL, FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    free_client(c);
}

/*
 * The tests below drive the ex commands through ex_run_string() and
 * ex_run_file() and check what the parser handed over to the browser. The
 * browser functions are the recording stubs defined above, so no WebView is
 * needed. Only files below a temporary directory are touched.
 */
static char *tmpdir;

static void setup_tmpdir(void)
{
    GError *err = NULL;

    tmpdir = g_dir_make_tmp("vimb-test-ex-XXXXXX", &err);
    g_assert_no_error(err);
}

static void teardown_tmpdir(void)
{
    const char *name;
    char *child;
    GDir *dir;

    dir = g_dir_open(tmpdir, 0, NULL);
    if (dir) {
        while ((name = g_dir_read_name(dir))) {
            child = g_build_filename(tmpdir, name, NULL);
            g_remove(child);
            g_free(child);
        }
        g_dir_close(dir);
    }
    g_rmdir(tmpdir);
    g_free(tmpdir);
    tmpdir = NULL;
}

static char *tmp_path(const char *name)
{
    return g_build_filename(tmpdir, name, NULL);
}

static void write_tmp_file(const char *name, const char *content)
{
    char *path = tmp_path(name);

    g_assert_true(g_file_set_contents(path, content, -1, NULL));
    g_free(path);
}

static char *read_tmp_file(const char *name)
{
    char *path = tmp_path(name);
    char *content = NULL;

    g_file_get_contents(path, &content, NULL, NULL);
    g_free(path);

    return content;
}

static void test_history_and_register(void)
{
    Client *c = new_client();
    FileStorage *storage;
    char **lines;

    /* the read only storage keeps the history entries in memory only */
    storage = file_storage_new("/nonexistent", "commands", TRUE);
    vb.storage[STORAGE_COMMAND] = storage;
    vb.config.history_max = 100;
    c->state.enable_register = TRUE;

    /* the input is stored in the history and the ':' register */
    g_assert_cmpint(ex_run_string(c, "nmap a b", TRUE), ==, CMD_SUCCESS);
    lines = file_storage_get_lines(storage);
    g_assert_cmpuint(g_strv_length(lines), ==, 2);
    g_assert_cmpstr(lines[0], ==, "nmap a b");
    g_strfreev(lines);
    g_assert_cmpstr(vb_register_get(c, ':'), ==, "nmap a b");

    /* a leading colon or whitespace keeps the command out of both */
    g_assert_cmpint(ex_run_string(c, ":imap c d", TRUE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "  cmap e f", TRUE), ==, CMD_SUCCESS);
    lines = file_storage_get_lines(storage);
    g_assert_cmpuint(g_strv_length(lines), ==, 2);
    g_strfreev(lines);
    g_assert_cmpstr(vb_register_get(c, ':'), ==, "nmap a b");

    /* and nothing is recorded at all without the history flag */
    g_assert_cmpint(ex_run_string(c, "nmap g h", FALSE), ==, CMD_SUCCESS);
    lines = file_storage_get_lines(storage);
    g_assert_cmpuint(g_strv_length(lines), ==, 2);
    g_strfreev(lines);

    /* several commands are stored as the single input string given */
    g_assert_cmpint(ex_run_string(c, "nmap i j\nnmap k l", TRUE), ==, CMD_SUCCESS);
    g_assert_cmpstr(vb_register_get(c, ':'), ==, "nmap i j\nnmap k l");
    lines = file_storage_get_lines(storage);
    g_assert_cmpuint(g_strv_length(lines), ==, 4);
    g_assert_cmpstr(lines[1], ==, "nmap i j");
    g_assert_cmpstr(lines[2], ==, "nmap k l");

    /* a disabled register keeps the previously stored value */
    c->state.enable_register = FALSE;
    g_assert_cmpint(ex_run_string(c, "nmap m n", TRUE), ==, CMD_SUCCESS);
    g_assert_cmpstr(vb_register_get(c, ':'), ==, "nmap i j\nnmap k l");

    vb.config.history_max = 0;
    vb.storage[STORAGE_COMMAND] = NULL;
    file_storage_free(storage);
    free_client(c);
}

static int reject_setter(Client *c, const char *name, DataType type, void *value, void *data)
{
    return CMD_ERROR;
}

static void free_setting(gpointer data)
{
    Setting *s = data;

    if (s->type == TYPE_CHAR) {
        g_free(s->value.s);
        g_free(s->init.s);
    }
    g_free(s);
}

static Setting *add_bool(Client *c, const char *name, gboolean value)
{
    Setting *s = g_new0(Setting, 1);

    s->name = name;
    s->type = TYPE_BOOLEAN;
    s->value.b = value;
    s->init.b = value;
    g_hash_table_insert(c->config.settings, (char*)name, s);

    return s;
}

static Setting *add_int(Client *c, const char *name, int value)
{
    Setting *s = g_new0(Setting, 1);

    s->name = name;
    s->type = TYPE_INTEGER;
    s->value.i = value;
    s->init.i = value;
    g_hash_table_insert(c->config.settings, (char*)name, s);

    return s;
}

static Setting *add_string(Client *c, const char *name, const char *value, SettingFunction setter)
{
    Setting *s = g_new0(Setting, 1);

    s->name = name;
    s->type = TYPE_CHAR;
    s->value.s = g_strdup(value);
    s->init.s = g_strdup(value);
    s->setter = setter;
    g_hash_table_insert(c->config.settings, (char*)name, s);

    return s;
}

/*
 * The command line editing does not need a WebView, so the keys are fed
 * directly into ex_keypress() and the resulting content of the input buffer
 * is checked. Only the widget parts of the input box are replaced by the
 * recording stubs defined above.
 */
static Mode test_mode;

static Client *new_input_client(void)
{
    Client *c = new_client();

    memset(&test_mode, 0, sizeof(test_mode));
    test_mode.id = 'c';
    c->mode = &test_mode;
    c->buffer = gtk_text_buffer_new(NULL);
    c->config.input_autohide = FALSE;
    c->state.processed_key = TRUE;
    completion_init(c);

    return c;
}

static char *input_text(Client *c)
{
    GtkTextIter start, end;

    gtk_text_buffer_get_bounds(c->buffer, &start, &end);

    return gtk_text_buffer_get_text(c->buffer, &start, &end, FALSE);
}

static int input_cursor_offset(Client *c)
{
    GtkTextMark *mark = gtk_text_buffer_get_insert(c->buffer);
    GtkTextIter iter;

    gtk_text_buffer_get_iter_at_mark(c->buffer, &iter, mark);

    return gtk_text_iter_get_offset(&iter);
}

static void set_input(Client *c, const char *text, int cursor)
{
    GtkTextIter iter;

    gtk_text_buffer_set_text(c->buffer, text, -1);
    gtk_text_buffer_get_iter_at_offset(c->buffer, &iter, cursor);
    gtk_text_buffer_place_cursor(c->buffer, &iter);
}

static void test_ex_enter_leaves(void)
{
    Client *c = new_input_client();

    ex_leave(c);
    g_assert_cmpuint(statusbar_updates, ==, 0);
    g_assert_cmpint(test_mode.flags & FLAG_COMPLETION, ==, 0);

    /* leaving the mode drops a pending <C-R> and stops a running search */
    g_assert_cmpint(ex_keypress(c, CTRL('R')), ==, RESULT_MORE);
    test_mode.flags |= FLAG_COMPLETION;
    c->config.incsearch = TRUE;
    ex_leave(c);
    g_assert_cmpint(search_calls, ==, 1);
    g_assert_cmpint(search_direction, ==, 0);
    g_assert_null(search_query);
    g_assert_false(search_committed);
    g_assert_cmpint(test_mode.flags & FLAG_COMPLETION, ==, 0);

    /* so the next key is no longer read as a register name */
    set_input(c, "", 0);
    g_assert_cmpint(ex_keypress(c, 'a'), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "a");
    free_client(c);
}

static void test_ex_keypress_printable(void)
{
    Client *c = new_input_client();

    set_input(c, "ab", 2);
    g_assert_cmpint(ex_keypress(c, 'c'), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "abc");
    g_assert_true(c->state.processed_key);

    /* a key that is no printable char is not handled by the mode */
    g_assert_cmpint(ex_keypress(c, KEY_F1), ==, RESULT_COMPLETE);
    g_assert_false(c->state.processed_key);
    g_assert_cmpstr(input_text(c), ==, "abc");

    g_assert_cmpint(ex_keypress(c, CTRL('C')), ==, RESULT_COMPLETE);
    g_assert_cmpint(enter_calls, ==, 1);
    g_assert_cmpint(entered_mode, ==, 'n');

    g_assert_cmpint(ex_keypress(c, CTRL('[')), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "");
    g_assert_cmpint(enter_calls, ==, 2);
    free_client(c);
}

static void test_ex_keypress_editing(void)
{
    Client *c = new_input_client();

    strcpy(c->state.prompt, ":");

    /* <C-H> deletes the char in front of the cursor */
    set_input(c, "abc", 3);
    g_assert_cmpint(ex_keypress(c, CTRL('H')), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "ab");

    /* and switches back to normal mode if nothing is left */
    set_input(c, "a", 1);
    g_assert_cmpint(ex_keypress(c, CTRL('H')), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "");
    g_assert_cmpint(enter_calls, ==, 1);
    g_assert_cmpint(entered_mode, ==, 'n');

    /* <C-W> deletes the word in front of the cursor */
    set_input(c, "open foo bar", 12);
    g_assert_cmpint(ex_keypress(c, CTRL('W')), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "open foo ");

    /* <C-B> moves the cursor behind the prompt */
    set_input(c, ":open", 5);
    g_assert_cmpint(ex_keypress(c, CTRL('B')), ==, RESULT_COMPLETE);
    g_assert_cmpint(input_cursor_offset(c), ==, 1);

    /* <C-E> moves it back to the end */
    g_assert_cmpint(ex_keypress(c, CTRL('E')), ==, RESULT_COMPLETE);
    g_assert_cmpint(input_cursor_offset(c), ==, 5);

    /* <C-U> removes everything between the prompt and the cursor */
    set_input(c, ":ope", 4);
    g_assert_cmpint(ex_keypress(c, CTRL('U')), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":");
    free_client(c);
}

static void test_ex_keypress_register(void)
{
    Client *c = new_input_client();

    c->state.enable_register = TRUE;
    vb_register_add(c, 'a', "http://inserted/");

    /* <C-R> waits for the name of the register to insert */
    set_input(c, "open ", 5);
    g_assert_cmpint(ex_keypress(c, CTRL('R')), ==, RESULT_MORE);
    g_assert_cmpint(test_mode.flags & FLAG_NOMAP, !=, 0);
    g_assert_cmpint(ex_keypress(c, 'a'), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "open http://inserted/");

    /* an unknown register leaves the input untouched */
    g_assert_cmpint(ex_keypress(c, CTRL('R')), ==, RESULT_MORE);
    g_assert_cmpint(ex_keypress(c, 'q'), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "open http://inserted/");
    free_client(c);
}

static void test_ex_keypress_command(void)
{
    Client *c = new_input_client();
    Client *saved_clients = vb.clients;

    vb.clients = c;

    /* a successful command is run and clears the input box */
    set_input(c, ":nmap a b", 9);
    g_assert_cmpint(ex_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    g_assert_cmpstr(nth_map(c, 0)->in, ==, "a");
    g_assert_cmpstr(input_text(c), ==, "");
    g_assert_cmpint(enter_calls, ==, 1);
    g_assert_cmpint(entered_mode, ==, 'n');

    /* a command that keeps the input shows its message in the input box */
    set_input(c, ":register", 9);
    g_assert_cmpint(ex_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpstr(last_echo, ==, "-- Register --");
    g_assert_cmpstr(input_text(c), ==, "-- Register --");

    /* the same is true for a command that is not known */
    set_input(c, ":bogus", 6);
    g_assert_cmpint(ex_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpstr(last_echo, ==, "Unknown command: bogus");
    g_assert_cmpstr(input_text(c), ==, "Unknown command: bogus");

    /* a search is committed with its direction */
    set_input(c, "/query", 6);
    g_assert_cmpint(ex_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpint(search_calls, ==, 1);
    g_assert_cmpint(search_direction, ==, 1);
    g_assert_cmpstr(search_query, ==, "query");
    g_assert_true(search_committed);

    set_input(c, "?back", 5);
    g_assert_cmpint(ex_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpint(search_calls, ==, 2);
    g_assert_cmpint(search_direction, ==, -1);
    g_assert_cmpstr(search_query, ==, "back");

    /* an empty search passes no query at all */
    set_input(c, "/", 1);
    g_assert_cmpint(ex_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpint(search_calls, ==, 3);
    g_assert_cmpint(search_direction, ==, 1);
    g_assert_null(search_query);

    /* the hint prompt is not handled by the ex mode */
    set_input(c, ";i", 2);
    g_assert_cmpint(ex_keypress(c, KEY_CR), ==, RESULT_COMPLETE);
    g_assert_cmpint(search_calls, ==, 3);
    g_assert_cmpstr(input_text(c), ==, ";i");

    vb.clients = saved_clients;
    free_client(c);
}

static void test_ex_keypress_completion(void)
{
    Client *c = new_input_client();

    c->config.settings = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, free_setting);
    add_bool(c, "scrollback", TRUE);

    /* a unique command name is completed into the input box */
    set_input(c, ":tabf", 5);
    g_assert_cmpint(ex_keypress(c, KEY_TAB), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":tabfirst");

    /* and so is a unique setting of the set command */
    set_input(c, ":set scro", 9);
    g_assert_cmpint(ex_keypress(c, KEY_TAB), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":set scrollback");

    /* the completion of an unknown command name reports it in the input box */
    set_input(c, ":zzzz", 5);
    g_assert_cmpint(ex_keypress(c, KEY_SHIFT_TAB), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "Unknown command: zzzz");

    /* a completion that can not be started at all is ignored too */
    set_input(c, "abc", 3);
    g_assert_cmpint(ex_keypress(c, KEY_TAB), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "abc");
    free_client(c);
}

static void test_ex_keypress_history(void)
{
    Client *c = new_input_client();
    FileStorage *storage;

    storage = file_storage_new("/nonexistent", "commands", TRUE);
    vb.storage[STORAGE_COMMAND] = storage;
    vb.config.history_max = 100;

    history_add(NULL, HISTORY_COMMAND, "nmap one two", NULL);
    history_add(NULL, HISTORY_COMMAND, "nmap other", NULL);

    set_input(c, ":nmap", 5);
    g_assert_cmpint(ex_keypress(c, KEY_UP), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":nmap other");

    g_assert_cmpint(ex_keypress(c, CTRL('P')), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":nmap one two");

    /* at the end of the list the last item is kept */
    g_assert_cmpint(ex_keypress(c, KEY_UP), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":nmap one two");

    g_assert_cmpint(ex_keypress(c, KEY_DOWN), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":nmap other");

    g_assert_cmpint(ex_keypress(c, CTRL('N')), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":nmap");

    /* changed input restarts the history lookup */
    set_input(c, ":zzz", 4);
    g_assert_cmpint(ex_keypress(c, KEY_UP), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, ":zzz");

    /* a line without a known prefix is no history at all */
    set_input(c, "abc", 3);
    g_assert_cmpint(ex_keypress(c, KEY_UP), ==, RESULT_COMPLETE);
    g_assert_cmpstr(input_text(c), ==, "abc");

    vb.config.history_max = 0;
    vb.storage[STORAGE_COMMAND] = NULL;
    file_storage_free(storage);
    free_client(c);
}

static void test_ex_input_changed(void)
{
    Client *c = new_input_client();
    int i;

    /* content that does not start a search or a hint does nothing */
    set_input(c, "abc", 3);
    ex_input_changed(c, "abc");
    g_assert_cmpstr(input_text(c), ==, "abc");
    g_assert_cmpint(search_calls, ==, 0);

    /* with incsearch a typed search is started immediately */
    c->config.incsearch = TRUE;
    set_input(c, "/pattern", 8);
    ex_input_changed(c, "/pattern");
    g_assert_cmpint(search_calls, ==, 1);
    g_assert_cmpint(search_direction, ==, 1);
    g_assert_cmpstr(search_query, ==, "pattern");
    g_assert_false(search_committed);

    set_input(c, "?back", 5);
    ex_input_changed(c, "?back");
    g_assert_cmpint(search_calls, ==, 2);
    g_assert_cmpint(search_direction, ==, -1);
    g_assert_cmpstr(search_query, ==, "back");

    /* pasted content is reduced to its first line */
    set_input(c, "first\nsecond\nthird", 17);
    ex_input_changed(c, "first\nsecond\nthird");
    for (i = 0; i < 100 && g_main_context_pending(NULL); i++) {
        g_main_context_iteration(NULL, FALSE);
    }
    g_assert_cmpuint(gtk_text_buffer_get_line_count(c->buffer), ==, 1);
    g_assert_cmpstr(input_text(c), ==, "first");

    /* a buffer with a single line needs no cleanup at all */
    set_input(c, "only", 4);
    ex_input_changed(c, "only");
    g_assert_cmpstr(input_text(c), ==, "only");
    free_client(c);
}

static void test_unmap_other_modes(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "cmap a b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "cnoremap c d", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 2);
    g_assert_cmpint(nth_map(c, 0)->mode, ==, 'c');
    g_assert_false(nth_map(c, 0)->remap);

    g_assert_cmpint(ex_run_string(c, "cunmap a", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    g_assert_cmpstr(nth_map(c, 0)->in, ==, "c");

    /* removing an unknown mapping is not an error */
    g_assert_cmpint(ex_run_string(c, "nunmap nothing", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "iunmap nothing", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "cunmap nothing", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);

    /* a mapping of the same key and mode replaces the old one */
    g_assert_cmpint(ex_run_string(c, "cnoremap c e", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    g_assert_cmpstr(nth_map(c, 0)->in, ==, "c");
    g_assert_cmpstr(nth_map(c, 0)->mapped, ==, "e");

    /* but a mapping of another mode is a separate entry */
    g_assert_cmpint(ex_run_string(c, "nmap c d", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 2);
    free_client(c);
}

static void test_normal_enters_and_keeps_pipe(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "normal i|j", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(normal_keys, ==, "i|j");
    g_assert_true(normal_use_map);
    g_assert_cmpint(enter_calls, ==, 1);
    g_assert_cmpint(entered_mode, ==, 'n');

    /* without keys an empty string is handed over to the mapping */
    g_assert_cmpint(ex_run_string(c, "normal", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(normal_keys, ==, "");
    g_assert_cmpint(enter_calls, ==, 2);
    free_client(c);
}

static void test_command_name_precedence(void)
{
    Client *c = new_client();

    /* of the ambiguous commands the first one in the list wins */
    g_assert_cmpint(ex_run_string(c, "q", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(quit_calls, ==, 1);
    g_assert_cmpint(quitall_calls, ==, 0);

    /* quitall needs the prefix that only matches it */
    g_assert_cmpint(ex_run_string(c, "quita", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(quitall_calls, ==, 1);

    /* an abbreviation that is no prefix of a command name is unknown */
    g_assert_cmpint(ex_run_string(c, "qa", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Unknown command: qa");

    /* tabopen is the first tab* command, save the first s* command */
    g_assert_cmpint(ex_run_string(c, "tab", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(load_uri_calls, ==, 1);
    g_assert_cmpint(load_uri_target, ==, TARGET_TAB);
    g_assert_cmpint(ex_run_string(c, "s x", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(save_calls, ==, 1);
    g_assert_cmpstr(save_path, ==, "x");

    /* shellcmd is the first sh* command */
    g_assert_cmpint(ex_run_string(c, "sh printf ok", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "ok");
    free_client(c);
}

static void test_open_and_tabopen(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "open http://example.org/", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(load_uri_calls, ==, 1);
    g_assert_cmpint(load_uri_target, ==, TARGET_CURRENT);
    g_assert_cmpstr(load_uri, ==, "http://example.org/");

    g_assert_cmpint(ex_run_string(c, "tabopen http://example.com/", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(load_uri_calls, ==, 2);
    g_assert_cmpint(load_uri_target, ==, TARGET_TAB);
    g_assert_cmpstr(load_uri, ==, "http://example.com/");

    /* the CMD flag keeps the pipe inside the uri and does not chain */
    g_assert_cmpint(ex_run_string(c, "open a|b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(load_uri_calls, ==, 3);
    g_assert_cmpstr(load_uri, ==, "a|b");

    /* without an argument an empty uri is passed on */
    g_assert_cmpint(ex_run_string(c, "open", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(load_uri_calls, ==, 4);
    g_assert_cmpstr(load_uri, ==, "");

    /* open has no EXP flag, so $VAR stays as it is typed */
    g_setenv("VIMB_TEST_EX_URL", "http://expanded/", TRUE);
    g_assert_cmpint(ex_run_string(c, "open $VIMB_TEST_EX_URL", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(load_uri_calls, ==, 5);
    g_assert_cmpstr(load_uri, ==, "$VIMB_TEST_EX_URL");
    g_unsetenv("VIMB_TEST_EX_URL");

    /* a failing load is reported as an error */
    load_uri_result = FALSE;
    g_assert_cmpint(ex_run_string(c, "open http://example.org/", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "tabopen http://example.org/", FALSE), ==, CMD_ERROR);
    free_client(c);
}

static void test_tab_commands(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "tabclose", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(tab_close_calls, ==, 1);
    g_assert_true(tab_close_client == c);

    g_assert_cmpint(ex_run_string(c, "tabnext", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(tab_next_calls, ==, 1);
    g_assert_cmpint(ex_run_string(c, "tabprev", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(tab_prev_calls, ==, 1);

    g_assert_cmpint(ex_run_string(c, "tabfirst", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(tab_goto_calls, ==, 1);
    g_assert_cmpint(tab_goto_page, ==, 0);

    /* the last tab is the page behind the last index of the tab count */
    tab_count = 4;
    g_assert_cmpint(ex_run_string(c, "tablast", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(tab_goto_calls, ==, 2);
    g_assert_cmpint(tab_goto_page, ==, 3);
    free_client(c);
}

static void test_save(void)
{
    Client *c = new_client();
    char *expected;

    g_assert_cmpint(ex_run_string(c, "save", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(save_calls, ==, 1);
    g_assert_cmpint(save_command, ==, COMMAND_SAVE_CURRENT);
    g_assert_cmpstr(save_path, ==, "");

    g_assert_cmpint(ex_run_string(c, "save page.html", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(save_calls, ==, 2);
    g_assert_cmpstr(save_path, ==, "page.html");

    /* the path is expanded: '~/' at the beginning of the path */
    g_assert_cmpint(ex_run_string(c, "save ~/page.html", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    expected = g_strconcat(g_get_home_dir(), "/page.html", NULL);
    g_assert_cmpstr(save_path, ==, expected);
    g_free(expected);

    /* and '$VAR' and '${VAR}' anywhere in the path */
    g_setenv("VIMB_TEST_EX_DIR", "/expanded", TRUE);
    g_assert_cmpint(ex_run_string(c, "save $VIMB_TEST_EX_DIR/page.html", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(save_path, ==, "/expanded/page.html");
    g_assert_cmpint(ex_run_string(c, "save ${VIMB_TEST_EX_DIR}/page.html", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(save_path, ==, "/expanded/page.html");

    /* an undefined variable expands to nothing */
    g_assert_cmpint(ex_run_string(c, "save a$VIMB_TEST_EX_UNSET b", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(save_path, ==, "a b");

    /* a backslash before the patterns disables the expansion */
    g_assert_cmpint(ex_run_string(c, "save \\$VIMB_TEST_EX_DIR/page.html", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(save_path, ==, "$VIMB_TEST_EX_DIR/page.html");
    g_assert_cmpint(ex_run_string(c, "save \\~/page.html", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(save_path, ==, "~/page.html");
    g_unsetenv("VIMB_TEST_EX_DIR");

    /* a '|' ends the rhs and starts the next command, '\|' is part of the path */
    g_assert_cmpint(ex_run_string(c, "save one | save two", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(save_calls, ==, 10);
    g_assert_cmpstr(save_path, ==, "two");
    g_assert_cmpint(ex_run_string(c, "save one\\|two", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(save_calls, ==, 11);
    g_assert_cmpstr(save_path, ==, "one|two");

    /* a failing save keeps the input box */
    save_result = FALSE;
    g_assert_cmpint(ex_run_string(c, "save fail", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    free_client(c);
}

static void test_bookmark(void)
{
    Client *c = new_client();
    char *content;

    setup_tmpdir();
    c->state.uri = g_strdup("http://example.org/");
    c->state.title = g_strdup("Example");
    vb.files[FILES_BOOKMARK] = tmp_path("bookmark");

    g_assert_cmpint(ex_run_string(c, "bma news tech", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_true(last_echo_forced);
    g_assert_cmpint(last_echo_type, ==, MSG_NORMAL);
    g_assert_true(last_echo_hide);
    g_assert_cmpstr(last_echo, ==, "  Bookmark added");
    content = read_tmp_file("bookmark");
    g_assert_cmpstr(content, ==, "http://example.org/\tExample\tnews tech\n");
    g_free(content);

    /* the current uri is removed when no argument is given */
    g_assert_cmpint(ex_run_string(c, "bmr", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "  Bookmark removed");
    content = read_tmp_file("bookmark");
    g_assert_cmpstr(content, ==, "");
    g_free(content);

    /* with an argument that uri is removed */
    g_assert_cmpint(ex_run_string(c, "bma other", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(ex_run_string(c, "bmr http://example.org/", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    content = read_tmp_file("bookmark");
    g_assert_cmpstr(content, ==, "");
    g_free(content);

    /* removing a bookmark that is not there is an error without echo */
    g_free(last_echo);
    last_echo = NULL;
    g_assert_cmpint(ex_run_string(c, "bmr http://example.org/", FALSE), ==, CMD_ERROR);
    g_assert_null(last_echo);

    /* and so is a bookmark that can not be written */
    g_free(vb.files[FILES_BOOKMARK]);
    vb.files[FILES_BOOKMARK] = NULL;
    g_assert_cmpint(ex_run_string(c, "bma tag", FALSE), ==, CMD_ERROR);
    free_client(c);
    teardown_tmpdir();
}

static void test_register(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "register", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_NORMAL);
    g_assert_false(last_echo_hide);
    g_assert_cmpstr(last_echo, ==, "-- Register --");

    /* the registers are shown in the order of REG_CHARS, newlines are
     * replaced to keep the output aligned */
    c->state.reg[0] = g_strdup("one\ntwo");
    c->state.reg[1] = g_strdup("alpha");
    c->state.reg[27] = g_strdup("cmd");
    g_assert_cmpint(ex_run_string(c, "register", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==,
        "-- Register --\n\"\"   one\n     two\n\"a   alpha\n\":   cmd");
    free_client(c);
}

static void test_handlers(void)
{
    Client *c = new_client();
    GListStore *store;

    c->handler = handler_new();

    g_assert_cmpint(ex_run_string(c, "handler-add", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "handler-remove", FALSE), ==, CMD_ERROR);
    /* a command without '=' is not a valid handler */
    g_assert_cmpint(ex_run_string(c, "handler-add mailto", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "handler-remove mailto", FALSE), ==, CMD_ERROR);

    g_assert_cmpint(ex_run_string(c, "handler-add mailto=urxvt -e mutt %s", FALSE), ==, CMD_SUCCESS);
    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(handler_fill_completion(c->handler, store, "mail"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_object_unref(store);

    /* the handler is stored with everything after the first '=' as command */
    g_assert_cmpint(ex_run_string(c, "handler-add ftp=wget -P ~/a=b %s", FALSE), ==, CMD_SUCCESS);
    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(handler_fill_completion(c->handler, store, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 2);
    g_object_unref(store);

    g_assert_cmpint(ex_run_string(c, "handler-remove mailto", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "handler-remove mailto", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "handler-remove ftp", FALSE), ==, CMD_SUCCESS);
    free_client(c);
}

static void test_shortcut(void)
{
    Client *c = new_client();
    char *uri;

    c->config.shortcuts = shortcut_new();

    g_assert_cmpint(ex_run_string(c, "shortcut-add", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "shortcut-remove", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "shortcut-default", FALSE), ==, CMD_ERROR);
    /* a shortcut without '=' is not added */
    g_assert_cmpint(ex_run_string(c, "shortcut-add noequals", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "shortcut-remove missing", FALSE), ==, CMD_ERROR);

    /* key and uri are stripped of the whitespace around the '=' */
    g_assert_cmpint(ex_run_string(c, "shortcut-add  dl  =  https://example.org/?q=$0  ", FALSE), ==, CMD_SUCCESS);
    uri = shortcut_get_uri(c->config.shortcuts, "dl search");
    g_assert_cmpstr(uri, ==, "https://example.org/?q=search");
    g_free(uri);

    g_assert_cmpint(ex_run_string(c, "shortcut-default dl", FALSE), ==, CMD_SUCCESS);
    uri = shortcut_get_uri(c->config.shortcuts, "anything else");
    g_assert_cmpstr(uri, ==, "https://example.org/?q=anything%20else");
    g_free(uri);

    g_assert_cmpint(ex_run_string(c, "shortcut-remove dl", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(ex_run_string(c, "shortcut-remove dl", FALSE), ==, CMD_ERROR);
    uri = shortcut_get_uri(c->config.shortcuts, "anything");
    g_assert_null(uri);
    g_free(uri);
    free_client(c);
}

static void test_cleardata(void)
{
    Client *c = new_client();    unsigned int i;
    struct {
        const char              *name;
        WebKitWebsiteDataTypes   type;
    } data[] = {
        {"memory-cache",              WEBKIT_WEBSITE_DATA_MEMORY_CACHE},
        {"disk-cache",                WEBKIT_WEBSITE_DATA_DISK_CACHE},
        {"offline-cache",             WEBKIT_WEBSITE_DATA_OFFLINE_APPLICATION_CACHE},
        {"session-storage",           WEBKIT_WEBSITE_DATA_SESSION_STORAGE},
        {"local-storage",             WEBKIT_WEBSITE_DATA_LOCAL_STORAGE},
        {"indexeddb-databases",       WEBKIT_WEBSITE_DATA_INDEXEDDB_DATABASES},
        {"cookies",                   WEBKIT_WEBSITE_DATA_COOKIES},
        {"hsts-cache",                WEBKIT_WEBSITE_DATA_HSTS_CACHE},
    };

    for (i = 0; i < LENGTH(data); i++) {
        char *cmd = g_strdup_printf("cleardata %s %s", data[i].name, data[i].name);

        clear_calls = 0;
        clear_types = 0;
        /* the type list is given twice, so the assertion holds for both the
         * lhs and the rhs being used as source of the types */
        g_assert_cmpint(ex_run_string(c, cmd, FALSE), ==, CMD_SUCCESS);
        g_assert_cmpint(clear_calls, ==, 1);
        g_assert_cmpuint(clear_types, ==, (unsigned int)data[i].type);
        g_free(cmd);
    }

    /* without arguments all known data types are cleared */
    clear_calls = 0;
    clear_types = 0;
    clear_timespan = 42;
    g_assert_cmpint(ex_run_string(c, "cleardata", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(clear_calls, ==, 1);
    g_assert_cmpuint(clear_types, ==, (unsigned int)WEBKIT_WEBSITE_DATA_ALL);
    g_assert_cmpint(clear_timespan, ==, 0);

    /* '-' is the placeholder for all types when a timespan is given */
    clear_calls = 0;
    clear_types = 0;
    g_assert_cmpint(ex_run_string(c, "cleardata - 5m", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(clear_calls, ==, 1);
    g_assert_cmpuint(clear_types, ==, (unsigned int)WEBKIT_WEBSITE_DATA_ALL);
    g_assert_cmpint(clear_timespan, ==, 5 * G_TIME_SPAN_MINUTE);

    clear_calls = 0;
    g_assert_cmpint(ex_run_string(c, "cleardata - 2d4h", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(clear_types, ==, (unsigned int)WEBKIT_WEBSITE_DATA_ALL);
    g_assert_cmpint(clear_timespan, ==, 2 * G_TIME_SPAN_DAY + 4 * G_TIME_SPAN_HOUR);

    /* a comma separated list of types is collected into one bit mask */
    clear_calls = 0;
    clear_types = 0;
    g_assert_cmpint(ex_run_string(c,
        "cleardata cookies,disk-cache cookies,disk-cache", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(clear_calls, ==, 1);
    g_assert_cmpuint(clear_types, ==,
        (unsigned int)(WEBKIT_WEBSITE_DATA_COOKIES | WEBKIT_WEBSITE_DATA_DISK_CACHE));

    /* an unknown type is reported but the command keeps the input box */
    g_assert_cmpint(ex_run_string(c, "cleardata bogus1 bogus2", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_nonnull(strstr(last_echo, "unknown data type(s):"));
    free_client(c);
}

static void test_eval(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "eval document.title", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(eval_calls, ==, 1);
    g_assert_cmpstr(eval_js, ==, "document.title");
    g_assert_true(eval_with_callback);

    /* with the bang the result of the script is not wanted */
    g_assert_cmpint(ex_run_string(c, "eval! document.title", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(eval_calls, ==, 2);
    g_assert_false(eval_with_callback);

    /* the CMD flag keeps the '|' inside the script */
    g_assert_cmpint(ex_run_string(c, "eval a | b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(eval_calls, ==, 3);
    g_assert_cmpstr(eval_js, ==, "a | b");

    /* but a newline ends the command */
    g_assert_cmpint(ex_run_string(c, "eval x\nnmap a b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(eval_calls, ==, 4);
    g_assert_cmpstr(eval_js, ==, "x");
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    free_client(c);
}

static void test_shellcmd(void)
{
    Client *c = new_client();
    char *expected;

    /* without a command nothing is run */
    g_assert_cmpint(ex_run_string(c, "shellcmd", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "shellcmd!", FALSE), ==, CMD_ERROR);

    /* the output of the command is printed into the input box */
    g_assert_cmpint(ex_run_string(c, "shellcmd printf hello", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_NORMAL);
    g_assert_false(last_echo_hide);
    g_assert_cmpstr(last_echo, ==, "hello");

    g_assert_cmpint(ex_run_string(c, "shellcmd sh -c 'printf oops >&2; exit 3'", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_true(last_echo_hide);
    g_assert_cmpstr(last_echo, ==, "[3] oops");

    /* the selection of the page is exported into the environment */
    current_selection = g_strdup("chosen text");
    g_assert_cmpint(ex_run_string(c, "shellcmd sh -c 'printenv VIMB_SELECTION'", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "chosen text\n");
    g_assert_cmpstr(g_getenv("VIMB_SELECTION"), ==, "chosen text");

    /* without a selection the variable is set to an empty string */
    g_free(current_selection);
    current_selection = NULL;
    g_assert_cmpint(ex_run_string(c, "shellcmd sh -c 'printenv VIMB_SELECTION'", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "\n");
    g_assert_cmpstr(g_getenv("VIMB_SELECTION"), ==, "");
    g_unsetenv("VIMB_SELECTION");

    /* the patterns of the EXP flag are expanded before the command is run */
    g_setenv("VIMB_TEST_EX_OUT", "expanded", TRUE);
    g_assert_cmpint(ex_run_string(c, "shellcmd printf %s $VIMB_TEST_EX_OUT", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "expanded");
    g_assert_cmpint(ex_run_string(c, "shellcmd printf %s \\$VIMB_TEST_EX_OUT", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "$VIMB_TEST_EX_OUT");
    g_unsetenv("VIMB_TEST_EX_OUT");

    g_assert_cmpint(ex_run_string(c, "shellcmd printf %s ~/vimb-ex-tilde", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    expected = g_strconcat(g_get_home_dir(), "/vimb-ex-tilde", NULL);
    g_assert_cmpstr(last_echo, ==, expected);
    g_free(expected);

    /* with the bang the command runs asynchronous and prints nothing */
    g_free(last_echo);
    last_echo = NULL;
    g_assert_cmpint(ex_run_string(c, "shellcmd! true", FALSE), ==, CMD_SUCCESS);
    g_assert_null(last_echo);

    /* a program that can not be spawned is an error */
    g_test_expect_message(NULL, G_LOG_LEVEL_WARNING, "*Can't run*");
    g_assert_cmpint(ex_run_string(c, "shellcmd! /nonexistent/vimb-test-command", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_test_assert_expected_messages();
    free_client(c);
}

static void test_shellex(void)
{
    Client *c = new_client();

    g_assert_cmpint(ex_run_string(c, "shellex", FALSE), ==, CMD_ERROR);

    /* every line of the output is run as an ex command */
    g_assert_cmpint(ex_run_string(c, "shellex printf 'nmap a b\\nnmap c d\\n'", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 2);
    g_assert_cmpstr(nth_map(c, 0)->in, ==, "c");
    g_assert_cmpstr(nth_map(c, 1)->in, ==, "a");

    /* a failing command stops the processing of the following lines */
    g_assert_cmpint(ex_run_string(c, "shellex printf 'nmap e f\\nbogus\\nnmap g h\\n'", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 3);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Unknown command: bogus");

    /* a command without output runs nothing but is successful */
    g_assert_cmpint(ex_run_string(c, "shellex true", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 3);

    /* the error output of a failing command is reported */
    g_assert_cmpint(ex_run_string(c, "shellex sh -c 'printf bad >&2; exit 4'", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "[4] bad");
    free_client(c);
}

static void test_set(void)
{
    Client *c = new_client();
    Setting *flag;
    Setting *count;
    Setting *text;

    c->config.settings = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, free_setting);
    flag = add_bool(c, "flag", TRUE);
    count = add_int(c, "count", 7);
    text = add_string(c, "text", "init", NULL);
    add_string(c, "bad", "init", reject_setter);

    /* without a right hand side the command has nothing to do */
    g_assert_cmpint(ex_run_string(c, "set", FALSE), ==, CMD_ERROR);

    /* a name without value shows the current one and keeps the input */
    g_assert_cmpint(ex_run_string(c, "set flag", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_NORMAL);
    g_assert_cmpstr(last_echo, ==, "  flag=true");

    /* the whitespace around the '=' is removed from name and value */
    g_assert_cmpint(ex_run_string(c, "set  text  =  hello world  ", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpstr(text->value.s, ==, "hello world");

    /* only the first '=' divides name and value */
    g_assert_cmpint(ex_run_string(c, "set text=a=b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpstr(text->value.s, ==, "a=b");

    g_assert_cmpint(ex_run_string(c, "set flag=false", FALSE), ==, CMD_SUCCESS);
    g_assert_false(flag->value.b);
    g_assert_cmpint(ex_run_string(c, "set count=42", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(count->value.i, ==, 42);

    /* the modifiers are part of the name and handed over to setting_run() */
    g_assert_cmpint(ex_run_string(c, "set flag!", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_true(flag->value.b);
    g_assert_cmpint(ex_run_string(c, "set count+=8", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(count->value.i, ==, 50);
    g_assert_cmpint(ex_run_string(c, "set count-=10", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(count->value.i, ==, 40);
    g_assert_cmpint(ex_run_string(c, "set text&", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(text->value.s, ==, "init");
    g_assert_cmpint(ex_run_string(c, "set text?", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "  text=init");

    /* a rejected value is an error that keeps the input */
    g_assert_cmpint(ex_run_string(c, "set bad=1", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Could not set bad");

    g_assert_cmpint(ex_run_string(c, "set nope=1", FALSE), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Config 'nope' not found");

    /* a '|' chains the commands, an escaped one is part of the value */
    g_assert_cmpint(ex_run_string(c, "set count=1 | set count=2", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(count->value.i, ==, 2);
    g_assert_cmpint(ex_run_string(c, "set text=a\\|b", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpstr(text->value.s, ==, "a|b");
    free_client(c);
}

static void test_queue(void)
{
    Client *c = new_client();
    char *content;

    setup_tmpdir();
    c->state.uri = g_strdup("http://current.example.org/");
    vb.files[FILES_QUEUE] = tmp_path("queue");

    /* the given uri and, without argument, the current one is pushed */
    g_assert_cmpint(ex_run_string(c, "qpush http://a/", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_NORMAL);
    g_assert_cmpstr(last_echo, ==, "Pushed to queue");
    g_assert_cmpint(ex_run_string(c, "qpush", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    content = read_tmp_file("queue");
    g_assert_cmpstr(content, ==, "http://a/\nhttp://current.example.org/\n");
    g_free(content);

    /* qunshift puts the uri at the beginning of the queue */
    g_assert_cmpint(ex_run_string(c, "qunshift http://z/", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    content = read_tmp_file("queue");
    g_assert_cmpstr(content, ==, "http://z/\nhttp://a/\nhttp://current.example.org/\n");
    g_free(content);

    /* qpop loads the oldest entry and reports the remaining items */
    load_uri_result = TRUE;
    g_assert_cmpint(ex_run_string(c, "qpop", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(load_uri_calls, ==, 1);
    g_assert_cmpint(load_uri_target, ==, TARGET_CURRENT);
    g_assert_cmpstr(load_uri, ==, "http://z/");
    g_assert_cmpstr(last_echo, ==, "Queue length 2");
    content = read_tmp_file("queue");
    g_assert_cmpstr(content, ==, "http://a/\nhttp://current.example.org/\n");
    g_free(content);

    /* qclear empties the queue file and reports it */
    ex_run_string(c, "qclear", FALSE);
    g_assert_cmpint(last_echo_type, ==, MSG_NORMAL);
    g_assert_cmpstr(last_echo, ==, "Queue cleared");
    content = read_tmp_file("queue");
    g_assert_cmpstr(content, ==, "");
    g_free(content);

    /* popping an empty queue is an error and loads nothing */
    g_assert_cmpint(ex_run_string(c, "qpop", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(load_uri_calls, ==, 1);
    g_assert_cmpstr(last_echo, ==, "Queue length 0");

    /* a failing load makes qpop fail as well */
    g_assert_cmpint(ex_run_string(c, "qpush http://b/", FALSE), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    load_uri_result = FALSE;
    g_assert_cmpint(ex_run_string(c, "qpop", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(load_uri_calls, ==, 2);
    g_assert_cmpstr(load_uri, ==, "http://b/");

    /* an unwritable queue file is reported as error */
    g_free(vb.files[FILES_QUEUE]);
    vb.files[FILES_QUEUE] = tmp_path("missing-dir/queue");
    g_assert_cmpint(ex_run_string(c, "qpush http://a/", FALSE), ==, CMD_ERROR);
    g_assert_cmpint(ex_run_string(c, "qclear", FALSE), ==, CMD_ERROR);

    free_client(c);
    g_free(vb.files[FILES_QUEUE]);
    vb.files[FILES_QUEUE] = NULL;
    teardown_tmpdir();
}

static void test_chaining_and_errors(void)
{
    Client *c = new_client();
    char *uri;

    c->config.shortcuts = shortcut_new();
    c->config.settings = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, free_setting);

    /* a '|' behind a command without a right hand side starts the next one */
    g_assert_cmpint(ex_run_string(c, "register | quit", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpstr(last_echo, ==, "-- Register --");
    g_assert_cmpint(quit_calls, ==, 1);

    /* and it divides the rhs of a command without the CMD flag */
    g_assert_cmpint(ex_run_string(c, "shortcut-add a=http://a/ | shortcut-add b=http://b/", FALSE), ==, CMD_SUCCESS);
    uri = shortcut_get_uri(c->config.shortcuts, "a");
    g_assert_cmpstr(uri, ==, "http://a/");
    g_free(uri);
    uri = shortcut_get_uri(c->config.shortcuts, "b");
    g_assert_cmpstr(uri, ==, "http://b/");
    g_free(uri);

    /* an error without CMD_KEEPINPUT stops the command list */
    g_assert_cmpint(ex_run_string(c, "shortcut-add noequals | shortcut-remove b", FALSE), ==, CMD_ERROR);
    uri = shortcut_get_uri(c->config.shortcuts, "b");
    g_assert_cmpstr(uri, ==, "http://b/");
    g_free(uri);

    /* but an error that keeps the input lets the list continue */
    g_assert_cmpint(ex_run_string(c, "set nope=1 | shortcut-remove a", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Config 'nope' not found");
    uri = shortcut_get_uri(c->config.shortcuts, "a");
    g_assert_null(uri);
    free_client(c);
}

static void test_run_file(void)
{
    Client *c;
    char *path;

    setup_tmpdir();
    c = new_client();

    /* comments and empty lines are skipped, the commands are run */
    write_tmp_file("config", "# a comment\n\nnmap a b\n\nimap c d\n");
    path = tmp_path("config");
    g_assert_cmpint(ex_run_file(c, path), ==, CMD_SUCCESS);
    g_free(path);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 2);
    g_assert_cmpint(nth_map(c, 0)->mode, ==, 'i');

    /* a missing file is not an error */
    path = tmp_path("missing");
    g_assert_cmpint(ex_run_file(c, path), ==, CMD_SUCCESS);
    g_free(path);
    g_assert_cmpint(ex_run_file(c, NULL), ==, CMD_SUCCESS);

    /* an invalid line is reported and the rest of the file is still run */
    write_tmp_file("invalid", "nmap x y\nbogus\nnmap z w\n");
    path = tmp_path("invalid");
    g_test_expect_message(NULL, G_LOG_LEVEL_WARNING, "*Invalid command in *line #2*bogus*");
    g_assert_cmpint(ex_run_file(c, path), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_test_assert_expected_messages();
    g_free(path);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 4);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Unknown command: bogus");
    free_client(c);
    teardown_tmpdir();
}

static void test_source(void)
{
    Client *c;
    char *path;

    setup_tmpdir();
    c = new_client();

    write_tmp_file("conf", "nmap a b\n");
    path = tmp_path("conf");
    g_setenv("VIMB_TEST_EX_SRC", path, TRUE);

    /* the file name is expanded for the source command */
    g_assert_cmpint(ex_run_string(c, "source $VIMB_TEST_EX_SRC", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    g_assert_cmpint(ex_run_string(c, "source ${VIMB_TEST_EX_SRC}", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);

    /* a backslash disables the expansion - the literal name is no file */
    g_assert_cmpint(ex_run_string(c, "source \\$VIMB_TEST_EX_SRC", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);

    /* a file that does not exist is not reported as an error */
    g_assert_cmpint(ex_run_string(c, "source $VIMB_TEST_EX_SRC/missing", FALSE), ==, CMD_SUCCESS);
    g_assert_cmpuint(g_slist_length(c->map.list), ==, 1);
    g_free(path);

    g_unsetenv("VIMB_TEST_EX_SRC");
    free_client(c);
    teardown_tmpdir();
}

static void test_autocmd_errors(void)
{
    Client *c = new_client();

    augroup_result = FALSE;
    g_assert_cmpint(ex_run_string(c, "augroup grp", FALSE), ==, CMD_ERROR);
    g_assert_cmpstr(augroup_name, ==, "grp");

    autocmd_result = FALSE;
    g_assert_cmpint(ex_run_string(c, "autocmd LoadFinished * set scripts=off", FALSE), ==, CMD_ERROR);
    g_assert_cmpstr(autocmd_text, ==, "LoadFinished * set scripts=off");
    free_client(c);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/test-ex/parse/abbreviation", test_command_abbreviation);
    g_test_add_func("/test-ex/parse/leading-colons-whitespace-count", test_leading_colons_whitespace_and_count);
    g_test_add_func("/test-ex/parse/lhs-escaping", test_lhs_escaping);
    g_test_add_func("/test-ex/parse/rhs-cmd-flag", test_rhs_keeps_pipe_and_spaces_for_cmd_flag);
    g_test_add_func("/test-ex/parse/newline-separated", test_multiple_commands_separated_by_newline);
    g_test_add_func("/test-ex/parse/chaining-and-errors", test_chaining_and_errors);
    g_test_add_func("/test-ex/parse/command-name-precedence", test_command_name_precedence);
    g_test_add_func("/test-ex/unmap", test_unmap);
    g_test_add_func("/test-ex/unmap/other-modes", test_unmap_other_modes);
    g_test_add_func("/test-ex/missing-arguments", test_missing_arguments);
    g_test_add_func("/test-ex/unknown-command", test_unknown_command);
    g_test_add_func("/test-ex/empty-input", test_empty_input);
    g_test_add_func("/test-ex/bang/quit", test_bang_quit);
    g_test_add_func("/test-ex/bang/normal", test_bang_normal);
    g_test_add_func("/test-ex/bang/autocmd", test_bang_autocmd);
    g_test_add_func("/test-ex/bang/not-allowed", test_bang_not_allowed);
    g_test_add_func("/test-ex/autocmd/errors", test_autocmd_errors);
    g_test_add_func("/test-ex/history-and-register", test_history_and_register);
    g_test_add_func("/test-ex/normal/enters-and-pipe", test_normal_enters_and_keeps_pipe);
    g_test_add_func("/test-ex/open", test_open_and_tabopen);
    g_test_add_func("/test-ex/tab", test_tab_commands);
    g_test_add_func("/test-ex/save/expansion", test_save);
    g_test_add_func("/test-ex/bookmark", test_bookmark);
    g_test_add_func("/test-ex/register", test_register);
    g_test_add_func("/test-ex/handlers", test_handlers);
    g_test_add_func("/test-ex/shortcut", test_shortcut);
    g_test_add_func("/test-ex/cleardata", test_cleardata);
    g_test_add_func("/test-ex/eval", test_eval);
    g_test_add_func("/test-ex/shellcmd", test_shellcmd);
    g_test_add_func("/test-ex/shellex", test_shellex);
    g_test_add_func("/test-ex/set", test_set);
    g_test_add_func("/test-ex/queue", test_queue);
    g_test_add_func("/test-ex/run-file", test_run_file);
    g_test_add_func("/test-ex/source", test_source);
    g_test_add_func("/test-ex/input/leave", test_ex_enter_leaves);
    g_test_add_func("/test-ex/input/printable", test_ex_keypress_printable);
    g_test_add_func("/test-ex/input/editing", test_ex_keypress_editing);
    g_test_add_func("/test-ex/input/register", test_ex_keypress_register);
    g_test_add_func("/test-ex/input/command", test_ex_keypress_command);
    g_test_add_func("/test-ex/input/completion", test_ex_keypress_completion);
    g_test_add_func("/test-ex/input/history", test_ex_keypress_history);
    g_test_add_func("/test-ex/input/changed", test_ex_input_changed);

    return g_test_run();
}
