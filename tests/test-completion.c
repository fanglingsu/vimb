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

static gboolean have_display;
static GPtrArray *selected;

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

/* the select function records the values the completion offers */
static void record_select(Client *c, char *match)
{
    g_ptr_array_add(selected, g_strdup(match));
}

static void assert_last_selected(const char *expected)
{
    g_assert_cmpuint(selected->len, >, 0);
    g_assert_cmpstr(g_ptr_array_index(selected, selected->len - 1), ==, expected);
}

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    c->mode = g_new0(Mode, 1);
    completion_init(c);
    selected = g_ptr_array_new_with_free_func(g_free);

    return c;
}

static void free_client(Client *c)
{
    completion_cleanup(c);
    g_ptr_array_free(selected, TRUE);
    g_free(c->mode);
    g_free(c);
}

/* The completion list is a real widget inside the box of the status bar. */
static Client *new_widget_client(GtkWidget **parent)
{
    Client *c = new_client();

    *parent = g_object_ref_sink(gtk_box_new(GTK_ORIENTATION_VERTICAL, 0));
    c->window = g_object_ref_sink(gtk_window_new());
    gtk_window_set_default_size(GTK_WINDOW(c->window), 600, 300);
    c->statusbar.box = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));
    gtk_box_append(GTK_BOX(*parent), GTK_WIDGET(c->statusbar.box));

    return c;
}

static void free_widget_client(Client *c, GtkWidget *parent)
{
    completion_clean(c);
    g_object_unref(c->window);
    g_object_unref(parent);
    free_client(c);
}

static GListStore *store_of(const char *first, ...)
{
    va_list args;
    const char *value;
    GListStore *store = completion_store_new();

    va_start(args, first);
    for (value = first; value; value = va_arg(args, const char*)) {
        CompletionItem *item = completion_item_new(value, NULL);
        g_list_store_append(store, item);
        g_object_unref(item);
    }
    va_end(args);

    return store;
}

static void test_create_single_item_is_selected_directly(void)
{
    Client *c = new_client();
    GListStore *store = store_of("only", NULL);
    gpointer weak = store;

    g_object_add_weak_pointer(G_OBJECT(store), &weak);
    /* no list is shown, the only match is used and the store is consumed */
    g_assert_false(completion_create(c, store, record_select, FALSE));
    g_assert_cmpuint(selected->len, ==, 1);
    assert_last_selected("only");
    g_assert_null(weak);
    g_assert_false(c->mode->flags & FLAG_COMPLETION);
    free_client(c);
}

static void test_next_without_list_does_nothing(void)
{
    Client *c = new_client();

    g_assert_false(completion_next(c, FALSE));
    g_assert_false(completion_next(c, TRUE));
    g_assert_cmpuint(selected->len, ==, 0);
    free_client(c);
}

static void test_clean_without_list_resets_flag(void)
{
    Client *c = new_client();

    c->mode->flags |= FLAG_COMPLETION | FLAG_HINTING;
    completion_clean(c);
    g_assert_false(c->mode->flags & FLAG_COMPLETION);
    /* other flags stay */
    g_assert_true(c->mode->flags & FLAG_HINTING);
    free_client(c);
}

static void test_cleanup_frees_completion(void)
{
    Client *c = new_client();

    g_assert_nonnull(c->comp);
    completion_cleanup(c);
    g_assert_null(c->comp);
    /* a second cleanup is harmless */
    completion_cleanup(c);
    g_ptr_array_free(selected, TRUE);
    g_free(c->mode);
    g_free(c);
}

static void test_list_forward_cycle(void)
{
    GtkWidget *parent;
    Client *c;

    if (!have_display) {
        g_test_skip("no display available");
        return;
    }
    c = new_widget_client(&parent);

    g_assert_true(completion_create(c, store_of("a", "b", "c", NULL), record_select, FALSE));
    g_assert_true(c->mode->flags & FLAG_COMPLETION);
    /* the first item is selected at once */
    g_assert_cmpuint(selected->len, ==, 1);
    assert_last_selected("a");

    g_assert_true(completion_next(c, FALSE));
    assert_last_selected("b");
    g_assert_true(completion_next(c, FALSE));
    assert_last_selected("c");

    /* stepping behind the last item shows the typed text again ... */
    g_assert_false(completion_next(c, FALSE));
    g_assert_cmpuint(selected->len, ==, 3);
    /* ... and the next step starts again at the first item */
    g_assert_true(completion_next(c, FALSE));
    assert_last_selected("a");

    free_widget_client(c, parent);
}

static void test_list_backward_cycle(void)
{
    GtkWidget *parent;
    Client *c;

    if (!have_display) {
        g_test_skip("no display available");
        return;
    }
    c = new_widget_client(&parent);

    /* backward starts at the last item */
    g_assert_true(completion_create(c, store_of("a", "b", "c", NULL), record_select, TRUE));
    assert_last_selected("c");
    g_assert_true(completion_next(c, TRUE));
    assert_last_selected("b");
    g_assert_true(completion_next(c, TRUE));
    assert_last_selected("a");

    /* stepping before the first item shows the typed text again */
    g_assert_false(completion_next(c, TRUE));
    g_assert_cmpuint(selected->len, ==, 3);
    g_assert_true(completion_next(c, TRUE));
    assert_last_selected("c");

    free_widget_client(c, parent);
}

static void test_list_clean_removes_widget(void)
{
    GtkWidget *parent;
    Client *c;

    if (!have_display) {
        g_test_skip("no display available");
        return;
    }
    c = new_widget_client(&parent);

    completion_create(c, store_of("a", "b", NULL), record_select, FALSE);
    /* status bar and list are children of the parent */
    g_assert_nonnull(gtk_widget_get_next_sibling(gtk_widget_get_first_child(parent)));

    completion_clean(c);
    g_assert_null(gtk_widget_get_next_sibling(gtk_widget_get_first_child(parent)));
    g_assert_false(c->mode->flags & FLAG_COMPLETION);
    /* no further steps after the list is gone */
    g_assert_false(completion_next(c, FALSE));
    /* and a second clean is harmless */
    completion_clean(c);

    free_widget_client(c, parent);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    have_display = gtk_init_check();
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

    g_test_add_func("/test-completion/create/single-item", test_create_single_item_is_selected_directly);
    g_test_add_func("/test-completion/next/without-list", test_next_without_list_does_nothing);
    g_test_add_func("/test-completion/clean/without-list", test_clean_without_list_resets_flag);
    g_test_add_func("/test-completion/cleanup", test_cleanup_frees_completion);
    g_test_add_func("/test-completion/list/forward-cycle", test_list_forward_cycle);
    g_test_add_func("/test-completion/list/backward-cycle", test_list_backward_cycle);
    g_test_add_func("/test-completion/list/clean-removes-widget", test_list_clean_removes_widget);

    return g_test_run();
}
