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
#include <src/autocmd.h>
#include <src/main.h>
#include <src/ex.h>
#include <src/map.h>

/* provide a minimal Vimb struct required by ex.c and map.c */
struct Vimb vb;

static MessageType last_echo_type;
static char *last_echo;

/* Overrides the vb_echo of vimb.so, which needs a realized input box. */
void vb_echo(Client *c, MessageType type, gboolean hide, const char *error, ...)
{
    va_list args;

    va_start(args, error);
    g_free(last_echo);
    last_echo      = g_strdup_vprintf(error, args);
    last_echo_type = type;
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

void vb_enter(Client *c, char id)
{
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
    return TRUE;
}

gboolean autocmd_add(Client *c, char *name, gboolean delete)
{
    g_free(autocmd_text);
    autocmd_text   = g_strdup(name);
    autocmd_delete = delete;
    return TRUE;
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    map_init(c);
    g_free(last_echo);
    last_echo = NULL;
    quit_calls = quitall_calls = 0;
    quit_force = quitall_force = FALSE;
    OVERWRITE_STRING(normal_keys, NULL);
    OVERWRITE_STRING(augroup_name, NULL);
    OVERWRITE_STRING(autocmd_text, NULL);

    return c;
}

static void free_client(Client *c)
{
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

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/test-ex/parse/abbreviation", test_command_abbreviation);
    g_test_add_func("/test-ex/parse/leading-colons-whitespace-count", test_leading_colons_whitespace_and_count);
    g_test_add_func("/test-ex/parse/lhs-escaping", test_lhs_escaping);
    g_test_add_func("/test-ex/parse/rhs-cmd-flag", test_rhs_keeps_pipe_and_spaces_for_cmd_flag);
    g_test_add_func("/test-ex/parse/newline-separated", test_multiple_commands_separated_by_newline);
    g_test_add_func("/test-ex/unmap", test_unmap);
    g_test_add_func("/test-ex/missing-arguments", test_missing_arguments);
    g_test_add_func("/test-ex/unknown-command", test_unknown_command);
    g_test_add_func("/test-ex/empty-input", test_empty_input);
    g_test_add_func("/test-ex/bang/quit", test_bang_quit);
    g_test_add_func("/test-ex/bang/normal", test_bang_normal);
    g_test_add_func("/test-ex/bang/autocmd", test_bang_autocmd);
    g_test_add_func("/test-ex/bang/not-allowed", test_bang_not_allowed);

    return g_test_run();
}
