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
#include <glib/gstdio.h>
#include <string.h>
#include <src/main.h>
#include <src/config.h>
#include <src/completion.h>
#include <src/bookmark.h>
#include <src/util.h>

/* provide a minimal Vimb struct required by bookmark.c */
struct Vimb vb;

static char *tmpdir;

static void setup(void)
{
    GError *err = NULL;

    memset(&vb, 0, sizeof(vb));
    tmpdir = g_dir_make_tmp("vimb-test-bookmark-XXXXXX", &err);
    g_assert_no_error(err);
    vb.files[FILES_BOOKMARK] = g_build_filename(tmpdir, "bookmark", NULL);
    vb.files[FILES_QUEUE]    = g_build_filename(tmpdir, "queue", NULL);
}

static void teardown(void)
{
    g_unlink(vb.files[FILES_BOOKMARK]);
    g_unlink(vb.files[FILES_QUEUE]);
    g_rmdir(tmpdir);
    g_free(vb.files[FILES_BOOKMARK]);
    g_free(vb.files[FILES_QUEUE]);
    g_free(tmpdir);
}

static char *file_content(const char *file)
{
    char *content = NULL;

    g_file_get_contents(file, &content, NULL, NULL);
    return content;
}

static const char *nth_first(GListStore *store, guint n)
{
    CompletionItem *item = g_list_model_get_item(G_LIST_MODEL(store), n);
    const char *first = completion_item_get_first(item);

    /* the store holds the reference, so the pointer stays valid */
    g_object_unref(item);

    return first;
}

static const char *nth_second(GListStore *store, guint n)
{
    CompletionItem *item = g_list_model_get_item(G_LIST_MODEL(store), n);
    const char *second = completion_item_get_second(item);

    g_object_unref(item);

    return second;
}

static void fill_three(void)
{
    g_assert_true(bookmark_add("http://a.example.org/", NULL, NULL));
    g_assert_true(bookmark_add("http://b.example.org/", "Title B", NULL));
    g_assert_true(bookmark_add("http://c.example.org/", "Title C", "news tech"));
}

static void test_add_formats(void)
{
    char *content;

    setup();
    fill_three();
    /* a missing title is written as empty field if tags are given */
    g_assert_true(bookmark_add("http://d.example.org/", NULL, "tech"));

    content = file_content(vb.files[FILES_BOOKMARK]);
    g_assert_cmpstr(content, ==,
        "http://a.example.org/\n"
        "http://b.example.org/\tTitle B\n"
        "http://c.example.org/\tTitle C\tnews tech\n"
        "http://d.example.org/\t\ttech\n");
    g_free(content);

    teardown();
}

static void test_remove(void)
{
    char *content;

    setup();
    fill_three();

    /* removes by uri independent of title or tags */
    g_assert_true(bookmark_remove("http://c.example.org/"));
    g_assert_true(bookmark_remove("http://a.example.org/"));
    content = file_content(vb.files[FILES_BOOKMARK]);
    g_assert_cmpstr(content, ==, "http://b.example.org/\tTitle B\n");
    g_free(content);

    teardown();
}

static void test_remove_not_found(void)
{
    char *content;

    setup();
    fill_three();

    g_assert_false(bookmark_remove("http://nope.example.org/"));
    /* only whole uris match, no prefixes */
    g_assert_false(bookmark_remove("http://a.example"));
    g_assert_false(bookmark_remove(NULL));
    content = file_content(vb.files[FILES_BOOKMARK]);
    g_assert_cmpstr(content, ==,
        "http://a.example.org/\n"
        "http://b.example.org/\tTitle B\n"
        "http://c.example.org/\tTitle C\tnews tech\n");
    g_free(content);

    teardown();
}

static void test_completion_all(void)
{
    GListStore *store;

    setup();
    fill_three();

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(bookmark_fill_completion(store, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 3);
    /* newest bookmark comes first */
    g_assert_cmpstr(nth_first(store, 0), ==, "http://c.example.org/");
    g_assert_cmpstr(nth_second(store, 0), ==, "Title C");
    g_assert_cmpstr(nth_first(store, 2), ==, "http://a.example.org/");
    g_object_unref(store);

    teardown();
}

static void test_completion_tags(void)
{
    GListStore *store;

    setup();
    fill_three();

    /* prefix match on tags if the bookmark has some */
    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(bookmark_fill_completion(store, "te"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_assert_cmpstr(nth_first(store, 0), ==, "http://c.example.org/");
    g_object_unref(store);

    /* all given tags must match */
    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(bookmark_fill_completion(store, "news tech"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_object_unref(store);

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_false(bookmark_fill_completion(store, "news sport"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);

    teardown();
}

static void test_completion_url_parts_without_tags(void)
{
    GListStore *store;

    setup();
    fill_three();

    /* bookmarks without tags are matched on the parts of the uri */
    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(bookmark_fill_completion(store, "b.example"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_assert_cmpstr(nth_first(store, 0), ==, "http://b.example.org/");
    g_object_unref(store);

    /* a match in the middle of a uri part is no prefix match */
    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_false(bookmark_fill_completion(store, "xample"));
    g_object_unref(store);

    teardown();
}

static void test_completion_no_file(void)
{
    GListStore *store;

    setup();

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_false(bookmark_fill_completion(store, ""));
    g_assert_false(bookmark_fill_tag_completion(store, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 0);
    g_object_unref(store);

    teardown();
}

static void test_tag_completion(void)
{
    GListStore *store;

    setup();
    fill_three();
    g_assert_true(bookmark_add("http://d.example.org/", "D", "tech tools"));

    /* distinct tags only: news, tech and tools */
    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(bookmark_fill_tag_completion(store, ""));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 3);
    g_object_unref(store);

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_true(bookmark_fill_tag_completion(store, "to"));
    g_assert_cmpuint(g_list_model_get_n_items(G_LIST_MODEL(store)), ==, 1);
    g_assert_cmpstr(nth_first(store, 0), ==, "tools");
    g_object_unref(store);

    store = g_list_store_new(COMPLETION_TYPE_ITEM);
    g_assert_false(bookmark_fill_tag_completion(store, "zzz"));
    g_object_unref(store);

    teardown();
}

#ifdef FEATURE_QUEUE
static void test_queue_order(void)
{
    char *uri;
    int count = -1;

    setup();

    g_assert_true(bookmark_queue_push("http://one/"));
    g_assert_true(bookmark_queue_push("http://two/"));
    g_assert_true(bookmark_queue_unshift("http://zero/"));

    /* pop returns the oldest entry and reports what is left */
    uri = bookmark_queue_pop(&count);
    g_assert_cmpstr(uri, ==, "http://zero/");
    g_assert_cmpint(count, ==, 2);
    g_free(uri);

    uri = bookmark_queue_pop(&count);
    g_assert_cmpstr(uri, ==, "http://one/");
    g_assert_cmpint(count, ==, 1);
    g_free(uri);

    uri = bookmark_queue_pop(NULL);
    g_assert_cmpstr(uri, ==, "http://two/");
    g_free(uri);

    teardown();
}

static void test_queue_empty(void)
{
    char *uri;
    int count = -1;

    setup();

    g_assert_true(bookmark_queue_push("http://one/"));
    g_assert_true(bookmark_queue_clear());
    uri = bookmark_queue_pop(&count);
    g_assert_null(uri);
    g_assert_cmpint(count, ==, 0);

    teardown();
}
#endif

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/test-bookmark/add/formats", test_add_formats);
    g_test_add_func("/test-bookmark/remove", test_remove);
    g_test_add_func("/test-bookmark/remove/not-found", test_remove_not_found);
    g_test_add_func("/test-bookmark/completion/all-newest-first", test_completion_all);
    g_test_add_func("/test-bookmark/completion/tags", test_completion_tags);
    g_test_add_func("/test-bookmark/completion/url-parts-without-tags", test_completion_url_parts_without_tags);
    g_test_add_func("/test-bookmark/completion/no-file", test_completion_no_file);
    g_test_add_func("/test-bookmark/completion/tag-list", test_tag_completion);
#ifdef FEATURE_QUEUE
    g_test_add_func("/test-bookmark/queue/order", test_queue_order);
    g_test_add_func("/test-bookmark/queue/empty", test_queue_empty);
#endif

    return g_test_run();
}
