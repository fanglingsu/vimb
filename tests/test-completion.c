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
#include <glib/gstdio.h>
#include <string.h>
#include <src/main.h>
#include <src/completion.h>
#include <src/ex.h>
#include <src/setting.h>
#include <src/util.h>

/* provide a minimal Vimb struct */
struct Vimb vb;

static gboolean store_has(GListStore *store, const char *first)
{
    guint n = g_list_model_get_n_items(G_LIST_MODEL(store));

    for (guint i = 0; i < n; i++) {
        CompletionItem *item = g_list_model_get_item(G_LIST_MODEL(store), i);
        gboolean same = !g_strcmp0(completion_item_get_first(item), first);
        g_object_unref(item);
        if (same) {
            return TRUE;
        }
    }

    return FALSE;
}

static void rm_rf(const char *path)
{
    const char *name;
    GDir *dir = g_dir_open(path, 0, NULL);

    if (dir) {
        while ((name = g_dir_read_name(dir))) {
            char *child = g_build_filename(path, name, NULL);
            rm_rf(child);
            g_free(child);
        }
        g_dir_close(dir);
    }
    g_remove(path);
}

static void test_item_new(void)
{
    CompletionItem *item = completion_item_new("first", "second");

    g_assert_cmpstr(completion_item_get_first(item), ==, "first");
    g_assert_cmpstr(completion_item_get_second(item), ==, "second");
    g_object_unref(item);
}

static void test_item_null_second(void)
{
    CompletionItem *item = completion_item_new("first", NULL);

    g_assert_cmpstr(completion_item_get_first(item), ==, "first");
    g_assert_null(completion_item_get_second(item));
    g_object_unref(item);
}

static void test_item_properties(void)
{
    char *first = NULL, *second = NULL;
    CompletionItem *item = completion_item_new("a", "b");

    g_object_set(item, "first", "x", "second", "y", NULL);
    g_object_get(item, "first", &first, "second", &second, NULL);
    g_assert_cmpstr(first, ==, "x");
    g_assert_cmpstr(second, ==, "y");
    g_assert_cmpstr(completion_item_get_first(item), ==, "x");

    g_free(first);
    g_free(second);
    g_object_unref(item);
}

static void test_item_getter_rejects_non_item(void)
{
    g_test_expect_message(NULL, G_LOG_LEVEL_CRITICAL, "*COMPLETION_IS_ITEM*");
    g_assert_null(completion_item_get_first(NULL));
    g_test_expect_message(NULL, G_LOG_LEVEL_CRITICAL, "*COMPLETION_IS_ITEM*");
    g_assert_null(completion_item_get_second(NULL));
    g_test_assert_expected_messages();
}

static void test_store_item_type(void)
{
    GListStore *store = completion_store_new();

    g_assert_true(g_list_model_get_item_type(G_LIST_MODEL(store)) == COMPLETION_TYPE_ITEM);
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);
}

static void test_ex_completion_all(void)
{
    GListStore *store = completion_store_new();

    g_assert_true(ex_fill_completion(store, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), >, 10);
    g_assert_true(store_has(store, "set"));
    g_assert_true(store_has(store, "open"));
    g_object_unref(store);

    /* NULL input behaves like empty input */
    store = completion_store_new();
    g_assert_true(ex_fill_completion(store, NULL));
    g_assert_true(store_has(store, "quit"));
    g_object_unref(store);
}

static void test_ex_completion_prefix(void)
{
    guint n;
    GListStore *store = completion_store_new();

    g_assert_true(ex_fill_completion(store, "tab"));
    n = g_list_model_get_n_items(G_LIST_MODEL(store));
    g_assert_cmpuint(n, >=, 2);
    for (guint i = 0; i < n; i++) {
        CompletionItem *item = g_list_model_get_item(G_LIST_MODEL(store), i);
        g_assert_true(g_str_has_prefix(completion_item_get_first(item), "tab"));
        g_object_unref(item);
    }
    g_assert_true(store_has(store, "tabopen"));
    g_assert_false(store_has(store, "open"));
    g_object_unref(store);
}

static void test_ex_completion_no_match(void)
{
    GListStore *store = completion_store_new();

    g_assert_false(ex_fill_completion(store, "zzz-no-such-command"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);
}

static Client *settings_client(void)
{
    Client *c = g_new0(Client, 1);

    c->config.settings = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_hash_table_add(c->config.settings, g_strdup("scrollstep"));
    g_hash_table_add(c->config.settings, g_strdup("scroll-multiplier"));
    g_hash_table_add(c->config.settings, g_strdup("incsearch"));

    return c;
}

static void test_setting_completion(void)
{
    Client *c = settings_client();
    GListStore *store = completion_store_new();

    g_assert_true(setting_fill_completion(c, store, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 3);
    g_object_unref(store);

    store = completion_store_new();
    g_assert_true(setting_fill_completion(c, store, "scroll"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 2);
    g_assert_true(store_has(store, "scrollstep"));
    g_assert_true(store_has(store, "scroll-multiplier"));
    g_assert_false(store_has(store, "incsearch"));
    g_object_unref(store);

    store = completion_store_new();
    g_assert_false(setting_fill_completion(c, store, "nothing"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);

    g_hash_table_destroy(c->config.settings);
    g_free(c);
}

static void test_filename_completion(void)
{
    char *tmp = g_dir_make_tmp("vimb-test-XXXXXX", NULL);
    char *input, *path, *expect;
    GListStore *store;

    g_assert_nonnull(tmp);

    path = g_build_filename(tmp, "alpha.txt", NULL);
    g_assert_true(g_file_set_contents(path, "x", -1, NULL));
    g_free(path);
    path = g_build_filename(tmp, "beta.txt", NULL);
    g_assert_true(g_file_set_contents(path, "x", -1, NULL));
    g_free(path);
    path = g_build_filename(tmp, "alpine", NULL);
    g_assert_cmpint(g_mkdir(path, 0755), ==, 0);
    g_free(path);

    /* basename prefix filters, directories get a trailing slash */
    input = g_strconcat(tmp, "/al", NULL);
    store = completion_store_new();
    g_assert_true(util_filename_fill_completion(store, input));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 2);
    expect = g_strconcat(tmp, "/alpha.txt", NULL);
    g_assert_true(store_has(store, expect));
    g_free(expect);
    expect = g_strconcat(tmp, "/alpine/", NULL);
    g_assert_true(store_has(store, expect));
    g_free(expect);
    g_object_unref(store);
    g_free(input);

    /* empty basename lists the whole directory */
    input = g_strconcat(tmp, "/", NULL);
    store = completion_store_new();
    g_assert_true(util_filename_fill_completion(store, input));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 3);
    g_object_unref(store);
    g_free(input);

    /* no match */
    input = g_strconcat(tmp, "/zzz", NULL);
    store = completion_store_new();
    g_assert_false(util_filename_fill_completion(store, input));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);
    g_free(input);

    /* none existing directory */
    input = g_strconcat(tmp, "/missing/x", NULL);
    store = completion_store_new();
    g_assert_false(util_filename_fill_completion(store, input));
    g_object_unref(store);
    g_free(input);

    rm_rf(tmp);
    g_free(tmp);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    memset(&vb, 0, sizeof(vb));

    g_test_add_func("/test-completion/item-new", test_item_new);
    g_test_add_func("/test-completion/item-null-second", test_item_null_second);
    g_test_add_func("/test-completion/item-properties", test_item_properties);
    g_test_add_func("/test-completion/item-getter-rejects-non-item", test_item_getter_rejects_non_item);
    g_test_add_func("/test-completion/store-item-type", test_store_item_type);
    g_test_add_func("/test-completion/ex-all", test_ex_completion_all);
    g_test_add_func("/test-completion/ex-prefix", test_ex_completion_prefix);
    g_test_add_func("/test-completion/ex-no-match", test_ex_completion_no_match);
    g_test_add_func("/test-completion/setting", test_setting_completion);
    g_test_add_func("/test-completion/filename", test_filename_completion);

    return g_test_run();
}
