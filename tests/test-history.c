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
#include <src/config.h>
#include <src/completion.h>
#include <src/history.h>
#include <src/file-storage.h>

/* provide a minimal Vimb struct required by history.c */
struct Vimb vb;

static void setup(guint max)
{
    memset(&vb, 0, sizeof(vb));
    vb.config.history_max = max;
    /* read only storages keep the data in memory and never touch the disk */
    vb.storage[STORAGE_COMMAND] = file_storage_new("/nonexistent", "command", TRUE);
    vb.storage[STORAGE_SEARCH]  = file_storage_new("/nonexistent", "search", TRUE);
    vb.storage[STORAGE_HISTORY] = file_storage_new("/nonexistent", "history", TRUE);
}

static void teardown(void)
{
    file_storage_free(vb.storage[STORAGE_COMMAND]);
    file_storage_free(vb.storage[STORAGE_SEARCH]);
    file_storage_free(vb.storage[STORAGE_HISTORY]);
}

static const char *nth_first(GListStore *store, guint n)
{
    CompletionItem *item = g_list_model_get_item(G_LIST_MODEL(store), n);
    const char *first = completion_item_get_first(item);

    /* the store holds the reference, so the pointer stays valid */
    g_object_unref(item);

    return first;
}

static void test_get_list_prepends_query_and_filters(void)
{
    GList *l;

    setup(100);
    history_add(NULL, HISTORY_COMMAND, "set a", NULL);
    history_add(NULL, HISTORY_COMMAND, "open b", NULL);
    history_add(NULL, HISTORY_COMMAND, "set c", NULL);

    l = history_get_list(INPUT_COMMAND, "se");
    g_assert_cmpuint(g_list_length(l), ==, 3);
    /* the original query is the first item, followed by newest match first */
    g_assert_cmpstr(l->data, ==, "se");
    g_assert_cmpstr(l->next->data, ==, "set c");
    g_assert_cmpstr(l->next->next->data, ==, "set a");
    g_list_free_full(l, g_free);

    teardown();
}

static void test_get_list_empty_query_returns_all(void)
{
    GList *l;

    setup(100);
    history_add(NULL, HISTORY_COMMAND, "one", NULL);
    history_add(NULL, HISTORY_COMMAND, "two", NULL);

    l = history_get_list(INPUT_COMMAND, "");
    g_assert_cmpuint(g_list_length(l), ==, 3);
    g_assert_cmpstr(l->data, ==, "");
    g_list_free_full(l, g_free);

    teardown();
}

static void test_get_list_no_history(void)
{
    GList *l;

    setup(100);
    l = history_get_list(INPUT_COMMAND, "x");
    g_assert_cmpuint(g_list_length(l), ==, 1);
    g_assert_cmpstr(l->data, ==, "x");
    g_list_free_full(l, g_free);

    teardown();
}

static void test_get_list_unique_keeps_latest(void)
{
    GList *l;

    setup(100);
    history_add(NULL, HISTORY_COMMAND, "dup", NULL);
    history_add(NULL, HISTORY_COMMAND, "other", NULL);
    history_add(NULL, HISTORY_COMMAND, "dup", NULL);

    l = history_get_list(INPUT_COMMAND, "");
    g_assert_cmpuint(g_list_length(l), ==, 3);
    /* the duplicate is kept at its latest position: newest first */
    g_assert_cmpstr(l->next->data, ==, "dup");
    g_assert_cmpstr(l->next->next->data, ==, "other");
    g_list_free_full(l, g_free);

    teardown();
}

static void test_get_list_search_types_use_search_history(void)
{
    GList *l;

    setup(100);
    history_add(NULL, HISTORY_COMMAND, "cmd", NULL);
    history_add(NULL, HISTORY_SEARCH, "needle", NULL);

    l = history_get_list(INPUT_SEARCH_FORWARD, "");
    g_assert_cmpuint(g_list_length(l), ==, 2);
    g_assert_cmpstr(l->next->data, ==, "needle");
    g_list_free_full(l, g_free);

    l = history_get_list(INPUT_SEARCH_BACKWARD, "");
    g_assert_cmpuint(g_list_length(l), ==, 2);
    g_assert_cmpstr(l->next->data, ==, "needle");
    g_list_free_full(l, g_free);

    teardown();
}

static void test_get_list_unknown_type(void)
{
    setup(100);
    history_add(NULL, HISTORY_COMMAND, "cmd", NULL);
    g_assert_null(history_get_list(INPUT_UNKNOWN, ""));
    teardown();
}

static void test_add_disabled_when_max_zero(void)
{
    GList *l;

    setup(0);
    history_add(NULL, HISTORY_COMMAND, "ignored", NULL);

    l = history_get_list(INPUT_COMMAND, "");
    g_assert_cmpuint(g_list_length(l), ==, 1);
    g_list_free_full(l, g_free);

    teardown();
}

static void test_max_limits_items_to_newest(void)
{
    GList *l;

    setup(2);
    history_add(NULL, HISTORY_COMMAND, "a", NULL);
    history_add(NULL, HISTORY_COMMAND, "b", NULL);
    history_add(NULL, HISTORY_COMMAND, "c", NULL);

    l = history_get_list(INPUT_COMMAND, "");
    g_assert_cmpuint(g_list_length(l), ==, 3);
    g_assert_cmpstr(l->next->data, ==, "c");
    g_assert_cmpstr(l->next->next->data, ==, "b");
    g_list_free_full(l, g_free);

    teardown();
}

static void test_completion_url_tags(void)
{
    GListStore *store;

    setup(100);
    history_add(NULL, HISTORY_URL, "https://example.org/foo", "Example Title");
    history_add(NULL, HISTORY_URL, "https://other.net/", "Another Page");

    /* no input returns everything, newest first, with title as second column */
    store = completion_store_new();
    g_assert_true(history_fill_completion(store, HISTORY_URL, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 2);
    g_assert_cmpstr(nth_first(store, 0), ==, "https://other.net/");
    g_assert_cmpstr(nth_first(store, 1), ==, "https://example.org/foo");
    g_object_unref(store);

    /* match in uri */
    store = completion_store_new();
    g_assert_true(history_fill_completion(store, HISTORY_URL, "example"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_assert_cmpstr(nth_first(store, 0), ==, "https://example.org/foo");
    g_object_unref(store);

    /* all tags must match, case insensitive, in uri or title */
    store = completion_store_new();
    g_assert_true(history_fill_completion(store, HISTORY_URL, "EXAMPLE title"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_object_unref(store);

    store = completion_store_new();
    g_assert_false(history_fill_completion(store, HISTORY_URL, "example another"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);

    teardown();
}

static void test_completion_command_prefix(void)
{
    GListStore *store;

    setup(100);
    history_add(NULL, HISTORY_COMMAND, "set a", NULL);
    history_add(NULL, HISTORY_COMMAND, "open b", NULL);

    store = completion_store_new();
    g_assert_true(history_fill_completion(store, HISTORY_COMMAND, "se"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_assert_cmpstr(nth_first(store, 0), ==, "set a");
    g_object_unref(store);

    /* non-URL types match by prefix, not by substring */
    store = completion_store_new();
    g_assert_false(history_fill_completion(store, HISTORY_COMMAND, "et"));
    g_object_unref(store);

    teardown();
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/test-history/get-list/query-and-filter", test_get_list_prepends_query_and_filters);
    g_test_add_func("/test-history/get-list/empty-query", test_get_list_empty_query_returns_all);
    g_test_add_func("/test-history/get-list/no-history", test_get_list_no_history);
    g_test_add_func("/test-history/get-list/unique-keeps-latest", test_get_list_unique_keeps_latest);
    g_test_add_func("/test-history/get-list/search-types", test_get_list_search_types_use_search_history);
    g_test_add_func("/test-history/get-list/unknown-type", test_get_list_unknown_type);
    g_test_add_func("/test-history/add/disabled-when-max-zero", test_add_disabled_when_max_zero);
    g_test_add_func("/test-history/add/max-limits-items", test_max_limits_items_to_newest);
    g_test_add_func("/test-history/completion/url-tags", test_completion_url_tags);
    g_test_add_func("/test-history/completion/command-prefix", test_completion_command_prefix);

    return g_test_run();
}
