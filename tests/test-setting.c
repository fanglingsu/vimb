/**
 * vimb - a webkit based vim like browser.
 *
 * Copyright (C) 2012-2018 Daniel Carl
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
#include <src/main.h>
#include <src/setting.h>

/* provide a minimal Vimb struct */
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

static char *setter_seen;
static gboolean setter_accepts;

static int recording_setter(Client *c, const char *name, DataType type, void *value, void *data)
{
    g_free(setter_seen);
    setter_seen = type == TYPE_CHAR ? g_strdup((char*)value) : NULL;

    return setter_accepts ? CMD_SUCCESS : CMD_ERROR;
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    c->config.settings = g_hash_table_new(g_str_hash, g_str_equal);
    setter_accepts     = TRUE;

    return c;
}

static void free_client(Client *c)
{
    GHashTableIter iter;
    gpointer value;

    g_hash_table_iter_init(&iter, c->config.settings);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        Setting *s = value;

        if (s->type == TYPE_CHAR) {
            g_free(s->value.s);
            g_free(s->init.s);
        }
        g_free(s);
    }
    g_hash_table_destroy(c->config.settings);
    g_free(c);
    g_clear_pointer(&setter_seen, g_free);
    g_clear_pointer(&last_echo, g_free);
}

static Setting *add_bool(Client *c, const char *name, gboolean value)
{
    Setting *s = g_new0(Setting, 1);

    s->name    = name;
    s->type    = TYPE_BOOLEAN;
    s->value.b = value;
    g_hash_table_insert(c->config.settings, (char*)name, s);

    return s;
}

static Setting *add_int(Client *c, const char *name, int value)
{
    Setting *s = g_new0(Setting, 1);

    s->name    = name;
    s->type    = TYPE_INTEGER;
    s->value.i = value;
    g_hash_table_insert(c->config.settings, (char*)name, s);

    return s;
}

static Setting *add_string(Client *c, const char *name, const char *value, SettingFunction setter)
{
    Setting *s = g_new0(Setting, 1);

    s->name    = name;
    s->type    = TYPE_CHAR;
    s->value.s = g_strdup(value);
    s->setter  = setter;
    g_hash_table_insert(c->config.settings, (char*)name, s);

    return s;
}

/* setting_run modifies the name in place */
static VbCmdResult run(Client *c, const char *name, const char *param)
{
    char *copy = g_strdup(name);
    VbCmdResult res = setting_run(c, copy, param);

    g_free(copy);

    return res;
}

static void test_reset_restores_snapshot_values(void)
{
    Client *c = new_client();
    Setting *b = add_bool(c, "flag", TRUE);
    Setting *i = add_int(c, "count", 7);
    Setting *s = add_string(c, "text", "init", NULL);

    setting_snapshot_init(c);

    run(c, "flag", "off");
    run(c, "count", "99");
    run(c, "text", "changed");
    g_assert_false(b->value.b);
    g_assert_cmpint(i->value.i, ==, 99);
    g_assert_cmpstr(s->value.s, ==, "changed");

    g_assert_true(run(c, "flag&", NULL) & CMD_SUCCESS);
    g_assert_true(run(c, "count&", NULL) & CMD_SUCCESS);
    g_assert_true(run(c, "text&", NULL) & CMD_SUCCESS);
    g_assert_true(b->value.b);
    g_assert_cmpint(i->value.i, ==, 7);
    g_assert_cmpstr(s->value.s, ==, "init");
    free_client(c);
}

static void test_reset_uses_latest_snapshot(void)
{
    Client *c = new_client();
    Setting *s = add_string(c, "text", "default", NULL);

    /* the value present at the snapshot is the one to restore, not the
     * initial default */
    run(c, "text", "from-config");
    setting_snapshot_init(c);
    run(c, "text", "runtime");
    run(c, "text&", NULL);
    g_assert_cmpstr(s->value.s, ==, "from-config");
    free_client(c);
}

static void test_reset_twice_keeps_init_value(void)
{
    Client *c = new_client();
    Setting *s = add_string(c, "text", "init", NULL);

    setting_snapshot_init(c);
    run(c, "text", "a");
    run(c, "text&", NULL);
    g_assert_true(s->value.s != s->init.s);

    /* a later change of the value must not leak into the stored init value */
    run(c, "text", "b");
    run(c, "text&", NULL);
    g_assert_cmpstr(s->value.s, ==, "init");
    free_client(c);
}

static void test_reset_calls_setter_with_init_value(void)
{
    Client *c = new_client();
    Setting *s = add_string(c, "text", "init", recording_setter);

    setting_snapshot_init(c);
    run(c, "text", "changed");
    g_assert_cmpstr(setter_seen, ==, "changed");

    run(c, "text&", NULL);
    g_assert_cmpstr(setter_seen, ==, "init");
    g_assert_cmpstr(s->value.s, ==, "init");
    free_client(c);
}

static void test_reset_rejected_by_setter_keeps_value(void)
{
    Client *c = new_client();
    Setting *s = add_string(c, "text", "init", recording_setter);

    setting_snapshot_init(c);
    run(c, "text", "changed");

    setter_accepts = FALSE;
    run(c, "text&", NULL);
    g_assert_cmpstr(s->value.s, ==, "changed");
    free_client(c);
}

static void test_reset_unknown_setting_is_error(void)
{
    Client *c = new_client();

    g_assert_false(run(c, "missing&", NULL) & CMD_SUCCESS);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_nonnull(strstr(last_echo, "'missing' not found"));
    free_client(c);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/test-setting/reset/restores-snapshot-values", test_reset_restores_snapshot_values);
    g_test_add_func("/test-setting/reset/uses-latest-snapshot", test_reset_uses_latest_snapshot);
    g_test_add_func("/test-setting/reset/twice-keeps-init-value", test_reset_twice_keeps_init_value);
    g_test_add_func("/test-setting/reset/calls-setter", test_reset_calls_setter_with_init_value);
    g_test_add_func("/test-setting/reset/setter-rejects", test_reset_rejected_by_setter_keeps_value);
    g_test_add_func("/test-setting/reset/unknown-setting", test_reset_unknown_setting_is_error);

    return g_test_run();
}
