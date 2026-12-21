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

#ifdef FEATURE_AUTOCMD
#include <src/autocmd.h>
#include <src/completion.h>

/* provide a minimal Vimb struct */
struct Vimb vb;

#define BITS_LOAD_STARTED   0x0002
#define BITS_LOAD_FINISHED  0x0010
#define BITS_DOWNLOAD_FAILED 0x0100
#define BITS_ALL            0x01ff

static Client *new_client(void)
{
    Client *c = g_new0(Client, 1);

    autocmd_init(c);

    return c;
}

static void free_client(Client *c)
{
    autocmd_cleanup(c);
    g_free(c);
}

/* autocmd_add parses in place, so it needs a writable copy */
static gboolean add(Client *c, const char *line, gboolean del)
{
    char *copy = g_strdup(line);
    gboolean res = autocmd_add(c, copy, del);

    g_free(copy);

    return res;
}

static void test_init_creates_default_group(void)
{
    Client *c = new_client();

    g_assert_cmpuint(g_slist_length(c->autocmd.groups), ==, 1);
    g_assert_true(c->autocmd.curgroup == c->autocmd.groups->data);
    g_assert_cmpuint(c->autocmd.usedbits, ==, 0);
    free_client(c);
}

static void test_augroup_create_switch_delete(void)
{
    Client *c = new_client();
    void *dflt = c->autocmd.curgroup;

    g_assert_false(autocmd_augroup(c, "", FALSE));

    g_assert_true(autocmd_augroup(c, "g1", FALSE));
    g_assert_cmpuint(g_slist_length(c->autocmd.groups), ==, 2);
    g_assert_true(c->autocmd.curgroup != dflt);

    /* the same name again reuses the group */
    g_assert_true(autocmd_augroup(c, "g1", FALSE));
    g_assert_cmpuint(g_slist_length(c->autocmd.groups), ==, 2);

    /* "end" switches back to the default group */
    g_assert_true(autocmd_augroup(c, "end", FALSE));
    g_assert_true(c->autocmd.curgroup == dflt);

    /* deleting a none existing group is fine and changes nothing */
    g_assert_true(autocmd_augroup(c, "missing", TRUE));
    g_assert_cmpuint(g_slist_length(c->autocmd.groups), ==, 2);

    /* deleting the current group falls back to the default one */
    g_assert_true(autocmd_augroup(c, "g1", FALSE));
    g_assert_true(autocmd_augroup(c, "g1", TRUE));
    g_assert_cmpuint(g_slist_length(c->autocmd.groups), ==, 1);
    g_assert_true(c->autocmd.curgroup == dflt);

    free_client(c);
}

static void test_add_sets_used_bits(void)
{
    Client *c = new_client();

    g_assert_true(add(c, "LoadStarted * :set x", FALSE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, BITS_LOAD_STARTED);

    /* comma separated events are merged */
    g_assert_true(add(c, "LoadFinished,DownloadFailed *.org :open y", FALSE));
    g_assert_cmpuint(c->autocmd.usedbits, ==,
        BITS_LOAD_STARTED | BITS_LOAD_FINISHED | BITS_DOWNLOAD_FAILED);

    free_client(c);
}

static void test_add_wildcard_event(void)
{
    Client *c = new_client();

    g_assert_true(add(c, "* * :set x", FALSE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, BITS_ALL);
    free_client(c);
}

static void test_add_without_command_adds_nothing(void)
{
    Client *c = new_client();

    g_assert_true(add(c, "LoadStarted", FALSE));
    g_assert_true(add(c, "LoadStarted *.org", FALSE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, 0);
    free_client(c);
}

static void test_delete_removes_matching_commands(void)
{
    Client *c = new_client();

    g_assert_true(add(c, "LoadStarted *.org :set x", FALSE));
    g_assert_true(add(c, "LoadFinished *.com :set y", FALSE));

    /* a none matching pattern keeps the command */
    g_assert_true(add(c, "LoadStarted *.net", TRUE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, BITS_LOAD_STARTED | BITS_LOAD_FINISHED);

    /* a none matching event keeps the command */
    g_assert_true(add(c, "LoadFinished *.org", TRUE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, BITS_LOAD_STARTED | BITS_LOAD_FINISHED);

    g_assert_true(add(c, "LoadStarted *.org", TRUE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, BITS_LOAD_FINISHED);

    free_client(c);
}

static void test_add_to_named_group_and_delete_group(void)
{
    Client *c = new_client();

    g_assert_true(autocmd_augroup(c, "g1", FALSE));
    g_assert_true(autocmd_augroup(c, "end", FALSE));

    /* explicit group name in front of the event */
    g_assert_true(add(c, "g1 LoadStarted * :set x", FALSE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, BITS_LOAD_STARTED);

    /* removing the group drops its commands and rebuilds the used bits */
    g_assert_true(autocmd_augroup(c, "g1", TRUE));
    g_assert_cmpuint(c->autocmd.usedbits, ==, 0);

    free_client(c);
}

static void test_run_without_matching_commands(void)
{
    Client *c = new_client();

    /* nothing registered for the event: returns without running anything */
    g_assert_true(autocmd_run(c, AU_LOAD_STARTING, "http://example.org", NULL));

    free_client(c);
}

static guint count_items(GListStore *store)
{
    return g_list_model_get_n_items(G_LIST_MODEL(store));
}

static void test_group_completion(void)
{
    Client *c = new_client();
    GListStore *store;

    g_assert_true(autocmd_augroup(c, "mygroup", FALSE));
    g_assert_true(autocmd_augroup(c, "other", FALSE));

    store = completion_store_new();
    g_assert_true(autocmd_fill_group_completion(c, store, ""));
    g_assert_cmpuint(count_items(store), ==, 3);
    g_object_unref(store);

    store = completion_store_new();
    g_assert_true(autocmd_fill_group_completion(c, store, "my"));
    g_assert_cmpuint(count_items(store), ==, 1);
    g_object_unref(store);

    store = completion_store_new();
    g_assert_false(autocmd_fill_group_completion(c, store, "zzz"));
    g_assert_cmpuint(count_items(store), ==, 0);
    g_object_unref(store);

    free_client(c);
}

static void test_event_completion(void)
{
    Client *c = new_client();
    GListStore *store;

    store = completion_store_new();
    g_assert_true(autocmd_fill_event_completion(c, store, ""));
    g_assert_cmpuint(count_items(store), ==, 8);
    g_object_unref(store);

    store = completion_store_new();
    g_assert_true(autocmd_fill_event_completion(c, store, "Load"));
    g_assert_cmpuint(count_items(store), ==, 4);
    g_object_unref(store);

    store = completion_store_new();
    g_assert_true(autocmd_fill_event_completion(c, store, "Download"));
    g_assert_cmpuint(count_items(store), ==, 3);
    g_object_unref(store);

    store = completion_store_new();
    g_assert_false(autocmd_fill_event_completion(c, store, "Nope"));
    g_object_unref(store);

    free_client(c);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    memset(&vb, 0, sizeof(vb));

    g_test_add_func("/test-autocmd/init", test_init_creates_default_group);
    g_test_add_func("/test-autocmd/augroup", test_augroup_create_switch_delete);
    g_test_add_func("/test-autocmd/add/used-bits", test_add_sets_used_bits);
    g_test_add_func("/test-autocmd/add/wildcard-event", test_add_wildcard_event);
    g_test_add_func("/test-autocmd/add/no-command", test_add_without_command_adds_nothing);
    g_test_add_func("/test-autocmd/add/named-group", test_add_to_named_group_and_delete_group);
    g_test_add_func("/test-autocmd/delete", test_delete_removes_matching_commands);
    g_test_add_func("/test-autocmd/run-no-match", test_run_without_matching_commands);
    g_test_add_func("/test-autocmd/completion/group", test_group_completion);
    g_test_add_func("/test-autocmd/completion/event", test_event_completion);

    return g_test_run();
}
#else
int main(void)
{
    /* autocmd feature compiled out: nothing to test */
    return 0;
}
#endif
