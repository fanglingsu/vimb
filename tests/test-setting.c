/**
 * vimb - a webkit based vim like browser.
 *
 * Copyright (C) 2012-2026 Daniel Carl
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
#include <src/completion.h>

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

static Setting *add_list(Client *c, const char *name, const char *value, int flags)
{
    Setting *s = add_string(c, name, value, NULL);

    s->flags = flags;

    return s;
}

static void test_get_prints_value(void)
{
    Client *c = new_client();

    add_bool(c, "flag", TRUE);
    add_int(c, "count", 7);
    add_string(c, "text", "hello", NULL);

    /* without value the setting is printed, the input stays visible */
    g_assert_cmpint(run(c, "flag", NULL), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_NORMAL);
    g_assert_cmpstr(last_echo, ==, "  flag=true");
    run(c, "count?", NULL);
    g_assert_cmpstr(last_echo, ==, "  count=7");
    run(c, "text", NULL);
    g_assert_cmpstr(last_echo, ==, "  text=hello");
    free_client(c);
}

static void test_set_boolean(void)
{
    unsigned int i;
    struct {
        const char *param;
        gboolean    value;
    } data[] = {
        {"true", TRUE}, {"TRUE", TRUE}, {"on", TRUE}, {"On", TRUE},
        {"false", FALSE}, {"off", FALSE}, {"yes", FALSE}, {"", FALSE},
    };
    Client *c = new_client();
    Setting *s = add_bool(c, "flag", FALSE);

    for (i = 0; i < LENGTH(data); i++) {
        s->value.b = !data[i].value;
        g_assert_true(run(c, "flag", data[i].param) & CMD_SUCCESS);
        g_assert_cmpint(s->value.b, ==, data[i].value);
    }
    free_client(c);
}

static void test_toggle(void)
{
    Client *c = new_client();
    Setting *b = add_bool(c, "flag", FALSE);

    g_assert_cmpint(run(c, "flag!", NULL), ==, CMD_SUCCESS | CMD_KEEPINPUT);
    g_assert_true(b->value.b);
    g_assert_cmpstr(last_echo, ==, "  flag=true");
    run(c, "flag!", NULL);
    g_assert_false(b->value.b);

    /* only booleans can be toggled */
    add_int(c, "count", 1);
    g_assert_cmpint(run(c, "count!", NULL), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_nonnull(strstr(last_echo, "none boolean count"));
    free_client(c);
}

static void test_integer_operations(void)
{
    Client *c = new_client();
    Setting *s = add_int(c, "count", 7);

    run(c, "count", "10");
    g_assert_cmpint(s->value.i, ==, 10);
    run(c, "count+", "5");
    g_assert_cmpint(s->value.i, ==, 15);
    /* ^= multiplies */
    run(c, "count^", "2");
    g_assert_cmpint(s->value.i, ==, 30);
    run(c, "count-", "4");
    g_assert_cmpint(s->value.i, ==, 26);
    free_client(c);
}

static void test_string_operations(void)
{
    Client *c = new_client();
    Setting *s = add_string(c, "text", "foo", NULL);

    run(c, "text+", "bar");
    g_assert_cmpstr(s->value.s, ==, "foobar");
    run(c, "text^", "x");
    g_assert_cmpstr(s->value.s, ==, "xfoobar");
    /* without list flag the part is removed wherever it is found */
    run(c, "text-", "ob");
    g_assert_cmpstr(s->value.s, ==, "xfoar");
    /* removing something that isn't there keeps the value */
    run(c, "text-", "zzz");
    g_assert_cmpstr(s->value.s, ==, "xfoar");
    free_client(c);
}

static void test_empty_string_operations(void)
{
    Client *c = new_client();
    Setting *s = add_list(c, "list", "", FLAG_LIST);

    /* no separator is added to an empty list */
    run(c, "list+", "a");
    g_assert_cmpstr(s->value.s, ==, "a");
    run(c, "list-", "a");
    g_assert_cmpstr(s->value.s, ==, "");
    run(c, "list^", "b");
    g_assert_cmpstr(s->value.s, ==, "b");
    run(c, "list-", "x");
    g_assert_cmpstr(s->value.s, ==, "b");
    free_client(c);
}

static void test_list_operations(void)
{
    Client *c = new_client();
    Setting *s = add_list(c, "list", "a,b,c", FLAG_LIST);

    run(c, "list+", "d");
    g_assert_cmpstr(s->value.s, ==, "a,b,c,d");
    run(c, "list^", "z");
    g_assert_cmpstr(s->value.s, ==, "z,a,b,c,d");
    /* the separator is removed together with the item */
    run(c, "list-", "b");
    g_assert_cmpstr(s->value.s, ==, "z,a,c,d");
    run(c, "list-", "z");
    g_assert_cmpstr(s->value.s, ==, "a,c,d");
    run(c, "list-", "d");
    g_assert_cmpstr(s->value.s, ==, "a,c");
    /* without the NODUP flag duplicates are allowed */
    run(c, "list+", "a");
    g_assert_cmpstr(s->value.s, ==, "a,c,a");
    /* an appended empty value adds no separator */
    run(c, "list+", "");
    g_assert_cmpstr(s->value.s, ==, "a,c,a");
    free_client(c);
}

static void test_list_removes_whole_items_only(void)
{
    Client *c = new_client();
    Setting *s = add_list(c, "list", "ab,abc,b", FLAG_LIST);

    run(c, "list-", "a");
    g_assert_cmpstr(s->value.s, ==, "ab,abc,b");
    run(c, "list-", "b");
    g_assert_cmpstr(s->value.s, ==, "ab,abc");
    run(c, "list-", "abc");
    g_assert_cmpstr(s->value.s, ==, "ab");
    free_client(c);
}

static void test_list_nodup(void)
{
    Client *c = new_client();
    Setting *s = add_list(c, "list", "a,b", FLAG_LIST|FLAG_NODUP);

    run(c, "list+", "b");
    g_assert_cmpstr(s->value.s, ==, "a,b");
    run(c, "list^", "a");
    g_assert_cmpstr(s->value.s, ==, "a,b");
    run(c, "list+", "c");
    g_assert_cmpstr(s->value.s, ==, "a,b,c");
    /* a longer item containing the value is not a duplicate */
    run(c, "list+", "ab");
    g_assert_cmpstr(s->value.s, ==, "a,b,c,ab");
    free_client(c);
}

static void test_setter_rejects_new_value(void)
{
    Client *c = new_client();
    Setting *s = add_string(c, "text", "init", recording_setter);

    setter_accepts = FALSE;
    g_assert_cmpint(run(c, "text", "new"), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpstr(s->value.s, ==, "init");
    g_assert_cmpint(last_echo_type, ==, MSG_ERROR);
    g_assert_cmpstr(last_echo, ==, "Could not set text");

    /* the setter sees the computed value of an append, not the argument */
    setter_accepts = TRUE;
    run(c, "text+", "er");
    g_assert_cmpstr(setter_seen, ==, "initer");
    g_assert_cmpstr(s->value.s, ==, "initer");
    free_client(c);
}

static void test_string_nodup(void)
{
    Client *c = new_client();
    Setting *s = add_list(c, "text", "abc", FLAG_NODUP);

    /* a value already contained in the setting is not appended again */
    g_assert_true(run(c, "text+", "abc") & CMD_SUCCESS);
    g_assert_cmpstr(s->value.s, ==, "abc");
    g_assert_true(run(c, "text^", "abc") & CMD_SUCCESS);
    g_assert_cmpstr(s->value.s, ==, "abc");
    free_client(c);
}

static void test_run_errors(void)
{
    Client *c = new_client();

    add_string(c, "text", "init", NULL);

    g_assert_cmpint(run(c, "", "x"), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpint(run(c, "missing", "x"), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "Config 'missing' not found");
    /* modifiers need a value */
    g_assert_cmpint(run(c, "text+", NULL), ==, CMD_ERROR | CMD_KEEPINPUT);
    g_assert_cmpstr(last_echo, ==, "No valid value");
    free_client(c);
}

static void test_fill_completion(void)
{
    GListStore *store;
    Client *c = new_client();
    CompletionItem *item;

    add_bool(c, "tabs", TRUE);
    add_bool(c, "tabbar", TRUE);
    add_int(c, "zoom", 1);

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(setting_fill_completion(c, store, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 3);
    g_object_unref(store);

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(setting_fill_completion(c, store, "tab"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 2);
    g_object_unref(store);

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(setting_fill_completion(c, store, "zo"));
    item = g_list_model_get_item(G_LIST_MODEL(store), 0);
    g_assert_cmpstr(completion_item_get_first(item), ==, "zoom");
    g_object_unref(item);
    g_object_unref(store);

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_false(setting_fill_completion(c, store, "x"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);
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

    g_test_add_func("/test-setting/get/prints-value", test_get_prints_value);
    g_test_add_func("/test-setting/set/boolean", test_set_boolean);
    g_test_add_func("/test-setting/toggle", test_toggle);
    g_test_add_func("/test-setting/integer/operations", test_integer_operations);
    g_test_add_func("/test-setting/string/operations", test_string_operations);
    g_test_add_func("/test-setting/string/empty-operations", test_empty_string_operations);
    g_test_add_func("/test-setting/list/operations", test_list_operations);
    g_test_add_func("/test-setting/list/whole-items-only", test_list_removes_whole_items_only);
    g_test_add_func("/test-setting/list/nodup", test_list_nodup);
    g_test_add_func("/test-setting/string/nodup", test_string_nodup);
    g_test_add_func("/test-setting/setter-rejects", test_setter_rejects_new_value);
    g_test_add_func("/test-setting/run-errors", test_run_errors);
    g_test_add_func("/test-setting/fill-completion", test_fill_completion);

    return g_test_run();
}
