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
#include <src/ascii.h>
#include <src/main.h>

/*
 * The helpers under test are static or only reachable through the browser
 * setup. main.c is compiled into the test binary; main() is renamed to avoid a
 * clash with the test's entry point. The dynamic linker prefers the vb_*
 * definitions of this binary over the ones in vimb.so, so calls from other
 * vimb.so modules also run the instrumented copies.
 */
#define main vimb_unused_main
#include <src/main.c>
#undef main

static gboolean have_display;
static VbResult mode_key_result;

/* fake GtkNotebook to test the tab helpers without a display */
typedef struct {
    GTypeInstance parent;
    int           current_page;
    int           n_pages;
    GtkWidget     *pages[8];
} FakeNotebook;

static GTypeClass fake_notebook_class;
static FakeNotebook fake_notebook;

int gtk_notebook_get_current_page(GtkNotebook *notebook)
{
    FakeNotebook *nb = (FakeNotebook*)notebook;

    return nb->current_page;
}

int gtk_notebook_get_n_pages(GtkNotebook *notebook)
{
    FakeNotebook *nb = (FakeNotebook*)notebook;

    return nb->n_pages;
}

void gtk_notebook_set_current_page(GtkNotebook *notebook, int page_num)
{
    FakeNotebook *nb = (FakeNotebook*)notebook;

    nb->current_page = page_num;
}

GtkWidget *gtk_notebook_get_nth_page(GtkNotebook *notebook, int page_num)
{
    FakeNotebook *nb = (FakeNotebook*)notebook;

    if (page_num < 0 || page_num >= nb->n_pages) {
        return NULL;
    }

    return nb->pages[page_num];
}

static void fake_notebook_init(int n_pages, int current_page)
{
    memset(&fake_notebook, 0, sizeof(fake_notebook));
    fake_notebook.parent.g_class = &fake_notebook_class;
    fake_notebook_class.g_type  = GTK_TYPE_NOTEBOOK;
    fake_notebook.n_pages      = n_pages;
    fake_notebook.current_page = current_page;
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    return c;
}

static void free_client(Client *c)
{
    register_cleanup(c);
    g_free(c);
}

static void assert_argv(char **actual, const char **expected)
{
    guint i;

    for (i = 0; expected[i]; i++) {
        g_assert_nonnull(actual[i]);
        g_assert_cmpstr(actual[i], ==, expected[i]);
    }
    g_assert_null(actual[i]);
}

static void test_register_disabled(void)
{
    Client *c = new_client();

    c->state.enable_register = FALSE;
    vb_register_add(c, 'a', "value");
    g_assert_null(vb_register_get(c, 'a'));

    /* a missing register name is ignored even if registers are enabled */
    c->state.enable_register = TRUE;
    vb_register_add(c, 0, "value");
    g_assert_null(c->state.reg[1]);

    free_client(c);
}

static void test_register_overwrite(void)
{
    Client *c = new_client();

    c->state.enable_register = TRUE;
    vb_register_add(c, 'a', "one");
    g_assert_cmpstr(vb_register_get(c, 'a'), ==, "one");

    /* lower case writes overwrite the previous content */
    vb_register_add(c, 'a', "two");
    g_assert_cmpstr(vb_register_get(c, 'a'), ==, "two");

    free_client(c);
}

static void test_register_append(void)
{
    Client *c = new_client();

    c->state.enable_register = TRUE;

    /* upper case on an empty register just stores the value */
    vb_register_add(c, 'A', "one");
    g_assert_cmpstr(vb_register_get(c, 'a'), ==, "one");

    /* upper case appends separated by a newline */
    vb_register_add(c, 'A', "two");
    g_assert_cmpstr(vb_register_get(c, 'a'), ==, "one\ntwo");
    vb_register_add(c, 'A', "three");
    g_assert_cmpstr(vb_register_get(c, 'a'), ==, "one\ntwo\nthree");

    /* an upper case name reads the lower case register */
    g_assert_cmpstr(vb_register_get(c, 'A'), ==, "one\ntwo\nthree");

    /* the upper case names are no registers of their own */
    g_assert_null(strchr(REG_CHARS, 'A'));
    g_assert_null(strchr(REG_CHARS, 'Z'));

    free_client(c);
}

static void test_register_null_value(void)
{
    Client *c = new_client();

    c->state.enable_register = TRUE;
    vb_register_add(c, 'a', "one");
    /* a NULL value overwrites and clears the register */
    vb_register_add(c, 'a', NULL);
    g_assert_null(vb_register_get(c, 'a'));

    /* appending NULL to an empty register leaves it empty */
    vb_register_add(c, 'B', NULL);
    g_assert_null(vb_register_get(c, 'b'));

    free_client(c);
}

static void test_register_invalid_chars(void)
{
    Client *c = new_client();
    const char invalid[] = {'!', '0', '9', '<', '`', '{', '~'};
    guint i;

    c->state.enable_register = TRUE;

    /* chars just outside of the valid registers are ignored */
    for (i = 0; i < LENGTH(invalid); i++) {
        vb_register_add(c, invalid[i], "value");
        g_assert_null(vb_register_get(c, invalid[i]));
    }
    for (i = 0; i < REG_SIZE; i++) {
        g_assert_null(c->state.reg[i]);
    }

    /* the terminating NUL is no register, neither for reading */
    g_assert_null(vb_register_get(c, 0));

    free_client(c);
}

static void test_register_cleanup(void)
{
    Client *c = new_client();

    c->state.enable_register = TRUE;
    vb_register_add(c, 'a', "one");
    vb_register_add(c, '"', "two");
    /* frees the filled registers and skips the empty ones */
    register_cleanup(c);
    /* cleanup does not reset the pointers, so avoid running it again */
    g_free(c);
}

static void test_register_boundaries(void)
{
    Client *c = new_client();

    c->state.enable_register = TRUE;

    /* first and last char of REG_CHARS are valid registers */
    g_assert_cmpint(REG_CHARS[0], ==, '"');
    g_assert_cmpint(REG_CHARS[REG_SIZE - 1], ==, ';');

    vb_register_add(c, '"', "quote");
    g_assert_cmpstr(vb_register_get(c, '"'), ==, "quote");
    g_assert_cmpstr(c->state.reg[0], ==, "quote");

    vb_register_add(c, ';', "semicolon");
    g_assert_cmpstr(vb_register_get(c, ';'), ==, "semicolon");
    g_assert_cmpstr(c->state.reg[REG_SIZE - 1], ==, "semicolon");

    /* read only registers and aliases are stored too */
    vb_register_add(c, ':', "cmd");
    vb_register_add(c, '%', "uri");
    vb_register_add(c, '/', "search");
    g_assert_cmpstr(vb_register_get(c, ':'), ==, "cmd");
    g_assert_cmpstr(vb_register_get(c, '%'), ==, "uri");
    g_assert_cmpstr(vb_register_get(c, '/'), ==, "search");

    /* upper case maps to the lower case register */
    vb_register_add(c, 'Z', "zed");
    g_assert_cmpstr(vb_register_get(c, 'z'), ==, "zed");

    /* an invalid lookup returns NULL */
    g_assert_null(vb_register_get(c, '0'));

    free_client(c);
}

static void test_is_plausible_uri(void)
{
    guint i;
    struct {
        gboolean    expected;
        const char  *path;
    } data[] = {
        {FALSE, ""},
        {FALSE, "word"},
        {FALSE, "foo bar"},
        {FALSE, "foo bar.com"},
        {FALSE, "localhostx"},
        {FALSE, "xlocalhost"},
        {FALSE, "foo:localhostbar"},
        {FALSE, "2001:db8::1"},
        {FALSE, "[abc]"},
        {TRUE, "foo.localhost"},
        {TRUE, "localhost.org"},
        {TRUE, "example.com"},
        {TRUE, "."},
        {TRUE, "localhost"},
        {TRUE, "localhost/foo"},
        {TRUE, "localhost:8080"},
        {TRUE, "http://localhost"},
        {TRUE, "/localhost/foo"},
        {TRUE, "user@localhost"},
        {TRUE, "user@localhost:80"},
        {TRUE, "[::1]"},
        {TRUE, "[::1]:8080"},
        {TRUE, "prefix[::1]suffix"},
    };

    for (i = 0; i < LENGTH(data); i++) {
        g_assert_cmpint(is_plausible_uri(data[i].path), ==, data[i].expected);
    }
}

static void test_download_argv_direct(void)
{
    char *argv[] = {"curl", "-sL", "-o", "file", "%s", NULL};
    const char *expected[] = {
        "curl", "-sL", "-o", "file", "http://example.com/a?b=c&d=e", NULL
    };
    char **out = download_command_build_argv(argv, 5,
        "http://example.com/a?b=c&d=e");

    assert_argv(out, expected);
    g_strfreev(out);
}

static void test_download_argv_multiple(void)
{
    char *argv[] = {"wget", "%s", "--out=%s", "%s-%s", NULL};
    const char *expected[] = {
        "wget", "http://x/a", "--out=http://x/a",
        "http://x/a-http://x/a", NULL
    };
    char **out = download_command_build_argv(argv, 4, "http://x/a");

    assert_argv(out, expected);
    g_strfreev(out);
}

static void test_download_argv_no_placeholder(void)
{
    char *argv[] = {"echo", "nothing", NULL};
    const char *expected[] = {"echo", "nothing", NULL};
    char **out = download_command_build_argv(argv, 2, "http://x/a");

    assert_argv(out, expected);
    g_strfreev(out);
}

static void test_download_argv_shell_script(void)
{
    char *argv[] = {"sh", "-c", "curl -o file %s", NULL};
    const char *expected[] = {
        "sh", "-c", "curl -o file \"$1\"", "sh", "http://x/a b", NULL
    };
    char **out = download_command_build_argv(argv, 3, "http://x/a b");

    assert_argv(out, expected);
    g_strfreev(out);
}

static void test_download_argv_shell_paths(void)
{
    const char *shells[] = {
        "sh", "/bin/sh", "/bin/bash", "/usr/bin/dash", "zsh", "ksh"
    };
    const char *uri = "http://x/a";
    guint i;

    for (i = 0; i < LENGTH(shells); i++) {
        char *argv[] = {g_strdup(shells[i]), "-c", "echo %s", NULL};
        const char *expected[] = {
            shells[i], "-c", "echo \"$1\"", shells[i], uri, NULL
        };
        char **out;

        out = download_command_build_argv(argv, 3, uri);
        assert_argv(out, expected);
        g_strfreev(out);
        g_free(argv[0]);
    }
}

static void test_download_argv_shell_existing_arg(void)
{
    char *argv[] = {"bash", "-c", "echo %s %s", "%s", "extra", NULL};
    const char *expected[] = {
        "bash", "-c", "echo \"$1\" \"$1\"", "%s", "http://x/a", "extra", NULL
    };
    char **out = download_command_build_argv(argv, 5, "http://x/a");

    assert_argv(out, expected);
    g_strfreev(out);
}

static void test_download_argv_shell_without_placeholder(void)
{
    char *argv[] = {"sh", "-c", "echo hi", NULL};
    const char *expected[] = {
        "sh", "-c", "echo hi", "sh", "http://x/a", NULL
    };
    char **out = download_command_build_argv(argv, 3, "http://x/a");

    assert_argv(out, expected);
    g_strfreev(out);
}

static void test_download_argv_not_a_script(void)
{
    char *argv[] = {"sh", "script.sh", "%s", NULL};
    const char *expected[] = {"sh", "script.sh", "http://x/a", NULL};
    char **out = download_command_build_argv(argv, 3, "http://x/a");

    assert_argv(out, expected);
    g_strfreev(out);

    /* a shell like argv that lacks the script argument is no script call */
    {
        char *short_argv[] = {"sh", "-c", NULL};
        const char *short_expected[] = {"sh", "-c", NULL};
        char **short_out = download_command_build_argv(short_argv, 2, "http://x/a");

        assert_argv(short_out, short_expected);
        g_strfreev(short_out);
    }

    /* non shell commands using -c get the uri in each argument directly */
    {
        char *py_argv[] = {"python3", "-c", "print('%s')", NULL};
        const char *py_expected[] = {"python3", "-c", "print('http://x/a')", NULL};
        char **py_out = download_command_build_argv(py_argv, 3, "http://x/a");

        assert_argv(py_out, py_expected);
        g_strfreev(py_out);
    }
}

static void test_marks_clear(void)
{
    Client *c = new_client();
    guint i;

    c->state.marks[0]              = 42;
    c->state.marks[MARK_SIZE - 1]  = 7;
    marks_clear(c);

    for (i = 0; i < MARK_SIZE; i++) {
        g_assert_cmpuint(c->state.marks[i], ==, (guint64)-1);
    }
    free_client(c);
}

static void dummy_transition(Client *c)
{
}

static void dummy_input_changed(Client *c, const char *text)
{
}

static VbResult dummy_keypress(Client *c, int key)
{
    return mode_key_result;
}

static void test_mode_add_and_free(void)
{
    Mode *mode;

    memset(&vb, 0, sizeof(vb));
    vb_mode_add('n', dummy_transition, NULL, dummy_keypress, NULL);
    vb_mode_add('i', NULL, dummy_transition, NULL, dummy_input_changed);

    g_assert_nonnull(vb.modes);
    mode = g_hash_table_lookup(vb.modes, GINT_TO_POINTER('n'));
    g_assert_nonnull(mode);
    g_assert_cmpint(mode->id, ==, 'n');
    g_assert_true(mode->enter == dummy_transition);
    g_assert_null(mode->leave);
    g_assert_true(mode->keypress == dummy_keypress);
    g_assert_null(mode->input_changed);
    g_assert_cmpuint(mode->flags, ==, 0);

    mode = g_hash_table_lookup(vb.modes, GINT_TO_POINTER('i'));
    g_assert_nonnull(mode);
    g_assert_true(mode->leave == dummy_transition);
    g_assert_true(mode->input_changed == dummy_input_changed);

    /* adding the same id replaces the old mode, mode_free runs as destroy
     * notifier for the replaced and for the remaining modes */
    vb_mode_add('n', NULL, NULL, NULL, NULL);
    g_hash_table_destroy(vb.modes);
    vb.modes = NULL;
}

static void test_mode_handle_key(void)
{
    Client c;
    Mode mode;
    VbResult res;

    memset(&c, 0, sizeof(c));
    memset(&mode, 0, sizeof(mode));
    mode.id      = 'n';
    mode.keypress = dummy_keypress;
    c.mode = &mode;
    mode_key_result = RESULT_COMPLETE;

    /* a pending <C-V> consumes the next key without calling the mode */
    c.state.ctrlv         = TRUE;
    c.state.processed_key = TRUE;
    res = vb_mode_handle_key(&c, 'x');
    g_assert_cmpint(res, ==, RESULT_COMPLETE);
    g_assert_false(c.state.ctrlv);
    g_assert_false(c.state.processed_key);

    /* <C-V> in a non passthrough mode sets the flag and asks for more */
    mode.flags = 0;
    res = vb_mode_handle_key(&c, CTRL('V'));
    g_assert_cmpint(res, ==, RESULT_MORE);
    g_assert_true(mode.flags & FLAG_NOMAP);
    g_assert_true(c.state.ctrlv);

    /* in passthrough mode <C-V> is handed to the mode key handler */
    c.state.ctrlv = FALSE;
    mode.id       = 'p';
    mode.flags    = 0;
    mode_key_result = RESULT_MORE;
    res = vb_mode_handle_key(&c, CTRL('V'));
    g_assert_cmpint(res, ==, RESULT_MORE);
    g_assert_false(mode.flags & FLAG_NOMAP);
    g_assert_false(c.state.ctrlv);

    /* a mode without keypress cannot handle keys */
    mode.id       = 'n';
    mode.keypress = NULL;
    res = vb_mode_handle_key(&c, 'a');
    g_assert_cmpint(res, ==, RESULT_ERROR);
}

static void test_get_client_for_page_id(void)
{
    Client c1, c2, c3;

    memset(&c1, 0, sizeof(c1));
    memset(&c2, 0, sizeof(c2));
    memset(&c3, 0, sizeof(c3));
    c1.page_id = 10;
    c2.page_id = 20;
    c3.page_id = 30;
    c1.next    = &c2;
    c2.next    = &c3;
    vb.clients = &c1;

    g_assert_true(vb_get_client_for_page_id(10) == &c1);
    g_assert_true(vb_get_client_for_page_id(20) == &c2);
    g_assert_true(vb_get_client_for_page_id(30) == &c3);
    g_assert_null(vb_get_client_for_page_id(40));

    vb.clients = NULL;
    g_assert_null(vb_get_client_for_page_id(10));
}

static void test_tabs_without_notebook(void)
{
    Client c;

    memset(&c, 0, sizeof(c));
    memset(&vb, 0, sizeof(vb));
    vb.clients = &c;

    g_assert_cmpint(vb_get_tab_count(), ==, 0);
    vb_tab_next();
    vb_tab_prev();
    vb_tab_goto(2);
    g_assert_true(vb_get_current_client() == &c);
}

static void test_tabs_switch(void)
{
    memset(&vb, 0, sizeof(vb));
    fake_notebook_init(3, 0);

    /* without notebook the tab count is zero */
    g_assert_cmpint(vb_get_tab_count(), ==, 0);
    vb.notebook = (GtkWidget*)&fake_notebook;
    g_assert_cmpint(vb_get_tab_count(), ==, 3);

    /* next advances and wraps around */
    vb_tab_next();
    g_assert_cmpint(fake_notebook.current_page, ==, 1);
    vb_tab_next();
    g_assert_cmpint(fake_notebook.current_page, ==, 2);
    vb_tab_next();
    g_assert_cmpint(fake_notebook.current_page, ==, 0);

    /* prev goes back and wraps to the last tab */
    vb_tab_prev();
    g_assert_cmpint(fake_notebook.current_page, ==, 2);
    vb_tab_prev();
    g_assert_cmpint(fake_notebook.current_page, ==, 1);
    vb_tab_prev();
    g_assert_cmpint(fake_notebook.current_page, ==, 0);
}

static void test_tabs_goto(void)
{
    memset(&vb, 0, sizeof(vb));
    fake_notebook_init(3, 0);
    vb.notebook = (GtkWidget*)&fake_notebook;

    vb_tab_goto(2);
    g_assert_cmpint(fake_notebook.current_page, ==, 2);

    /* out of range targets are ignored */
    vb_tab_goto(-1);
    g_assert_cmpint(fake_notebook.current_page, ==, 2);
    vb_tab_goto(3);
    g_assert_cmpint(fake_notebook.current_page, ==, 2);

    vb_tab_goto(0);
    g_assert_cmpint(fake_notebook.current_page, ==, 0);
}

static void test_tabs_current_client(void)
{
    Client c1, c2;
    static char page_tags[8];

    memset(&c1, 0, sizeof(c1));
    memset(&c2, 0, sizeof(c2));
    c1.next    = &c2;
    c1.tab_box = (GtkWidget*)&page_tags[0];
    c2.tab_box = (GtkWidget*)&page_tags[1];
    memset(&vb, 0, sizeof(vb));
    vb.clients = &c1;
    fake_notebook_init(3, 1);
    fake_notebook.pages[0] = c1.tab_box;
    fake_notebook.pages[1] = c2.tab_box;
    vb.notebook = (GtkWidget*)&fake_notebook;

    g_assert_true(vb_get_current_client() == &c2);
    fake_notebook.current_page = 0;
    g_assert_true(vb_get_current_client() == &c1);

    /* missing or unknown pages fall back to the head of the client list */
    fake_notebook.current_page = -1;
    g_assert_true(vb_get_current_client() == &c1);
    fake_notebook.current_page = 2;
    g_assert_true(vb_get_current_client() == &c1);
    fake_notebook.pages[2] = (GtkWidget*)&page_tags[2];
    g_assert_true(vb_get_current_client() == &c1);
}

static void test_input_text(void)
{
    Client *c = new_client();
    char *text;

    c->buffer = gtk_text_buffer_new(NULL);
    c->config.input_autohide = FALSE;

    vb_input_set_text(c, "hello");
    text = vb_input_get_text(c);
    g_assert_cmpstr(text, ==, "hello");
    g_free(text);

    vb_input_set_text(c, "");
    text = vb_input_get_text(c);
    g_assert_cmpstr(text, ==, "");
    g_free(text);

    /* replace longer content with shorter one */
    vb_input_set_text(c, "abcdef");
    vb_input_set_text(c, "xy");
    text = vb_input_get_text(c);
    g_assert_cmpstr(text, ==, "xy");
    g_free(text);

    g_object_unref(c->buffer);
    free_client(c);
}

static void test_input_autohide(void)
{
    Client *c;
    GtkWidget *view;

    if (!have_display) {
        g_test_skip("no display available");
        return;
    }

    c = new_client();
    view = g_object_ref_sink(gtk_text_view_new());
    c->input = view;
    c->buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    c->config.input_autohide = TRUE;

    vb_input_set_text(c, "shown");
    g_assert_true(gtk_widget_get_visible(view));

    vb_input_set_text(c, "");
    g_assert_false(gtk_widget_get_visible(view));

    g_object_unref(view);
    free_client(c);
}

static void test_input_print_timer(void)
{
    Client *c = new_client();
    char *text;
    guint first_timer;

    c->buffer = gtk_text_buffer_new(NULL);
    c->config.input_autohide = FALSE;
    c->state.input_type = MSG_NORMAL;

    /* normal message without hide does not schedule a timer */
    input_print(c, MSG_NORMAL, FALSE, "one");
    text = vb_input_get_text(c);
    g_assert_cmpstr(text, ==, "one");
    g_free(text);
    g_assert_cmpuint(c->state.input_timer, ==, 0);

    /* hide schedules a clear timeout */
    input_print(c, MSG_NORMAL, TRUE, "two");
    first_timer = c->state.input_timer;
    g_assert_cmpuint(first_timer, >, 0);

    /* a second hide message replaces the pending timeout */
    input_print(c, MSG_NORMAL, TRUE, "three");
    g_assert_cmpuint(c->state.input_timer, >, 0);
    g_assert_cmpuint(c->state.input_timer, !=, first_timer);

    /* a message without hide removes the pending timeout */
    input_print(c, MSG_NORMAL, FALSE, "four");
    g_assert_cmpuint(c->state.input_timer, ==, 0);
    text = vb_input_get_text(c);
    g_assert_cmpstr(text, ==, "four");
    g_free(text);

    /* changing the type updates the style state */
    input_print(c, MSG_ERROR, FALSE, "err");
    g_assert_cmpint(c->state.input_type, ==, MSG_ERROR);

    g_object_unref(c->buffer);
    free_client(c);
}

static void test_option_callbacks(void)
{
    GSList *l;

    memset(&vb, 0, sizeof(vb));

    g_assert_true(profileOptionArgFunc("profile", "a/b/c", NULL, NULL));
    g_assert_cmpstr(vb.profile, ==, "a_b_c");
    g_free(vb.profile);
    vb.profile = NULL;

    g_assert_true(autocmdOptionArgFunc("cmd", "set a", NULL, NULL));
    g_assert_true(autocmdOptionArgFunc("cmd", "set b", NULL, NULL));
    g_assert_cmpuint(g_slist_length(vb.cmdargs), ==, 2);
    l = vb.cmdargs;
    g_assert_cmpstr(l->data, ==, "set a");
    l = l->next;
    g_assert_cmpstr(l->data, ==, "set b");
    g_slist_free_full(vb.cmdargs, g_free);
    vb.cmdargs = NULL;
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    have_display = gtk_init_check();
    memset(&vb, 0, sizeof(vb));

    g_test_add_func("/test-main/register/disabled", test_register_disabled);
    g_test_add_func("/test-main/register/overwrite", test_register_overwrite);
    g_test_add_func("/test-main/register/append", test_register_append);
    g_test_add_func("/test-main/register/null-value", test_register_null_value);
    g_test_add_func("/test-main/register/invalid-chars", test_register_invalid_chars);
    g_test_add_func("/test-main/register/boundaries", test_register_boundaries);
    g_test_add_func("/test-main/register/cleanup", test_register_cleanup);
    g_test_add_func("/test-main/plausible-uri", test_is_plausible_uri);
    g_test_add_func("/test-main/download-argv/direct", test_download_argv_direct);
    g_test_add_func("/test-main/download-argv/multiple", test_download_argv_multiple);
    g_test_add_func("/test-main/download-argv/no-placeholder", test_download_argv_no_placeholder);
    g_test_add_func("/test-main/download-argv/shell-script", test_download_argv_shell_script);
    g_test_add_func("/test-main/download-argv/shell-paths", test_download_argv_shell_paths);
    g_test_add_func("/test-main/download-argv/shell-existing-arg", test_download_argv_shell_existing_arg);
    g_test_add_func("/test-main/download-argv/shell-without-placeholder", test_download_argv_shell_without_placeholder);
    g_test_add_func("/test-main/download-argv/not-a-script", test_download_argv_not_a_script);
    g_test_add_func("/test-main/marks/clear", test_marks_clear);
    g_test_add_func("/test-main/mode/add-and-free", test_mode_add_and_free);
    g_test_add_func("/test-main/mode/handle-key", test_mode_handle_key);
    g_test_add_func("/test-main/client-for-page-id", test_get_client_for_page_id);
    g_test_add_func("/test-main/tabs/no-notebook", test_tabs_without_notebook);
    g_test_add_func("/test-main/tabs/switch", test_tabs_switch);
    g_test_add_func("/test-main/tabs/goto", test_tabs_goto);
    g_test_add_func("/test-main/tabs/current-client", test_tabs_current_client);
    g_test_add_func("/test-main/input/text", test_input_text);
    g_test_add_func("/test-main/input/autohide", test_input_autohide);
    g_test_add_func("/test-main/input/print-timer", test_input_print_timer);
    g_test_add_func("/test-main/option-callbacks", test_option_callbacks);

    return g_test_run();
}
