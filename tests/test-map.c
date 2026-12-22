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
#include <src/ascii.h>
#include <src/map.h>

/* provide a minimal Vimb struct required by map.c */
struct Vimb vb;

static Client *test_client = NULL;
static gboolean have_display;

/* Replacements for the vimb.so functions that would need a running browser.
 * The mode handler records every key map.c resolved. */
static GArray *sent_keys;
static gboolean sent_typed_flags[64];
static VbResult handler_result = RESULT_COMPLETE;
static gboolean handler_processes = TRUE;

VbResult vb_mode_handle_key(Client *c, int key)
{
    if (sent_keys->len < G_N_ELEMENTS(sent_typed_flags)) {
        sent_typed_flags[sent_keys->len] = c->state.typed;
    }
    g_array_append_val(sent_keys, key);
    c->state.processed_key = handler_processes;

    return handler_result;
}

Client *vb_get_current_client(void)
{
    return test_client;
}

static void setup_client(void)
{
    test_client = g_new0(Client, 1);
    map_init(test_client);
}

static void teardown_client(void)
{
    map_cleanup(test_client);
    g_free(test_client);
    test_client = NULL;
}

static void test_map_insert_and_delete(void)
{
    setup_client();

    /* insert a mapping for normal mode 'n' */
    map_insert(test_client, "gg", "G", 'n', FALSE);

    /* the mapping should be in the list */
    g_assert_nonnull(test_client->map.list);
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 1);

    /* verify the mapping contents */
    Map *m = (Map*)test_client->map.list->data;
    g_assert_cmpint(m->inlen, ==, 2);
    g_assert_cmpint(m->mappedlen, ==, 1);
    g_assert_cmpint(m->mode, ==, 'n');
    g_assert_false(m->remap);

    /* delete the mapping */
    g_assert_true(map_delete(test_client, "gg", 'n'));

    /* list should be empty */
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 0);

    teardown_client();
}

static void test_map_delete_nonexistent(void)
{
    setup_client();

    /* deleting a mapping that was never inserted should return FALSE */
    g_assert_false(map_delete(test_client, "xx", 'n'));

    teardown_client();
}

static void test_map_insert_multiple_modes(void)
{
    setup_client();

    /* insert mappings for different modes */
    map_insert(test_client, "dd", "delete-line", 'n', FALSE);
    map_insert(test_client, "jj", "<Esc>", 'i', FALSE);
    map_insert(test_client, "qq", "quit", 'c', TRUE);

    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 3);

    /* delete only the insert mode mapping */
    g_assert_true(map_delete(test_client, "jj", 'i'));
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 2);

    /* deleting same mapping again should fail */
    g_assert_false(map_delete(test_client, "jj", 'i'));

    /* the normal mode mapping should still be there */
    g_assert_true(map_delete(test_client, "dd", 'n'));
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 1);

    /* the command mode mapping with remap should still be there */
    Map *m = (Map*)test_client->map.list->data;
    g_assert_true(m->remap);
    g_assert_cmpint(m->mode, ==, 'c');

    teardown_client();
}

static void test_map_insert_overwrite(void)
{
    setup_client();

    /* insert a mapping and then overwrite with a new rhs */
    map_insert(test_client, "gg", "old-mapping", 'n', FALSE);
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 1);

    /* overwrite the same lhs */
    map_insert(test_client, "gg", "new-mapping", 'n', TRUE);

    /* should still be just 1 mapping (the old was removed) */
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 1);

    /* verify the new mapping is in effect */
    Map *m = (Map*)test_client->map.list->data;
    g_assert_true(m->remap);

    teardown_client();
}

static void test_map_delete_wrong_mode(void)
{
    setup_client();

    /* insert for normal mode */
    map_insert(test_client, "gg", "top", 'n', FALSE);

    /* deleting for insert mode should fail */
    g_assert_false(map_delete(test_client, "gg", 'i'));

    /* original mapping still there */
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 1);

    teardown_client();
}

static void test_map_special_keys(void)
{
    setup_client();

    /* test mapping with special key labels like <CR> */
    map_insert(test_client, "<CR>", "enter-action", 'n', FALSE);
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 1);

    /* the <CR> label should have been converted to internal representation */
    Map *m = (Map*)test_client->map.list->data;
    /* <CR> becomes \x0d which is 1 byte */
    g_assert_cmpint(m->inlen, ==, 1);
    g_assert_cmpint(m->in[0], ==, '\x0d');

    /* delete using the same key label */
    g_assert_true(map_delete(test_client, "<CR>", 'n'));
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 0);

    teardown_client();
}

static void test_map_ctrl_key(void)
{
    setup_client();

    /* test mapping with <C-x> style control keys */
    map_insert(test_client, "<C-f>", "page-down", 'n', FALSE);
    g_assert_cmpint(g_slist_length(test_client->map.list), ==, 1);

    Map *m = (Map*)test_client->map.list->data;
    /* <C-f> = 'f' - 0x60 = 0x06, so inlen should be 1 */
    g_assert_cmpint(m->inlen, ==, 1);

    g_assert_true(map_delete(test_client, "<C-f>", 'n'));

    teardown_client();
}

static void test_map_init_cleanup(void)
{
    Client *c = g_new0(Client, 1);

    map_init(c);

    /* queue should be initialized */
    g_assert_nonnull(c->map.queue);
    g_assert_cmpint(c->map.timeoutlen, ==, 1000);

    map_cleanup(c);

    g_free(c);
}

/* The status bar label of the typed keys is a real widget. */
static gboolean setup_key_client(void)
{
    if (!have_display) {
        g_test_skip("no display available");
        return FALSE;
    }
    setup_client();
    test_client->mode = g_new0(Mode, 1);
    test_client->mode->id = 'n';
    test_client->statusbar.cmd = g_object_ref_sink(gtk_label_new(NULL));
    sent_keys = g_array_new(FALSE, FALSE, sizeof(int));
    handler_result    = RESULT_COMPLETE;
    handler_processes = TRUE;

    return TRUE;
}

static void teardown_key_client(void)
{
    g_array_free(sent_keys, TRUE);
    g_object_unref(test_client->statusbar.cmd);
    g_free(test_client->mode);
    teardown_client();
}

static void assert_sent(const int *expected, guint n)
{
    g_assert_cmpuint(sent_keys->len, ==, n);
    for (guint i = 0; i < n; i++) {
        g_assert_cmpint(g_array_index(sent_keys, int, i), ==, expected[i]);
    }
}

static void test_convert_keys(void)
{
    unsigned int i;
    struct {
        const char *in;
        const char *out;
        int         len;
    } data[] = {
        {"abc", "abc", 3},
        {"<Space>", " ", 1},
        {"<Bslash>", "\\", 1},
        {"<Esc>", "\x1b", 1},
        {"<BS>", "\x08", 1},
        {"<Tab>", "\t", 1},
        {"<Left>", CSI_STR "kl", 3},
        {"<S-Tab>", CSI_STR "kB", 3},
        {"<F10>", CSI_STR "k;", 3},
        {"<PageDown>", CSI_STR "kN", 3},
        {"x<CR>y", "x\ry", 3},
        /* control keys, upper and lower case */
        {"<C-a>", "\x01", 1},
        {"<C-A>", "\x01", 1},
        {"<C-z>", "\x1a", 1},
        /* what is no known key label stays literal */
        {"<C-1>", "<C-1>", 5},
        {"<unknown>", "<unknown>", 9},
        {"<Esc", "<Esc", 4},
        {"a<b c>", "a<b c>", 6},
        {"<<Esc>", "<\x1b", 2},
        /* an escaped < is no start of a key label */
        {"\\<Esc>", "<Esc>", 5},
    };

    setup_client();
    for (i = 0; i < LENGTH(data); i++) {
        Map *m;

        map_insert(test_client, data[i].in, "x", 'n', TRUE);
        m = test_client->map.list->data;
        g_assert_cmpint(m->inlen, ==, data[i].len);
        g_assert_cmpint(memcmp(m->in, data[i].out, data[i].len), ==, 0);
        map_delete(test_client, data[i].in, 'n');
    }
    teardown_client();
}

static void test_handle_keys_unmapped(void)
{
    const int expected[] = {'a', 'b', 'c'};

    if (!setup_key_client()) {
        return;
    }
    g_assert_cmpint(map_handle_keys(test_client, (guchar*)"abc", 3, TRUE), ==, MAP_NOMATCH);
    assert_sent(expected, 3);
    teardown_key_client();
}

static void test_handle_keys_mapped(void)
{
    const int expected[] = {'G'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "gg", "G", 'n', FALSE);
    g_assert_cmpint(map_handle_keys(test_client, (guchar*)"gg", 2, TRUE), ==, MAP_DONE);
    assert_sent(expected, 1);
    /* the mapped keys are not seen as typed */
    g_assert_false(sent_typed_flags[0]);
    teardown_key_client();
}

static void test_handle_keys_use_map_false(void)
{
    const int expected[] = {'g', 'g'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "gg", "G", 'n', FALSE);
    map_handle_keys(test_client, (guchar*)"gg", 2, FALSE);
    assert_sent(expected, 2);
    teardown_key_client();
}

static void test_handle_keys_other_mode_ignored(void)
{
    const int expected[] = {'a'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "a", "b", 'i', FALSE);
    map_handle_keys(test_client, (guchar*)"a", 1, TRUE);
    assert_sent(expected, 1);
    teardown_key_client();
}

static void test_handle_keys_nomap_flag(void)
{
    const int expected[] = {'a'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "a", "b", 'n', FALSE);
    test_client->mode->flags |= FLAG_NOMAP;
    map_handle_keys(test_client, (guchar*)"a", 1, TRUE);
    assert_sent(expected, 1);
    /* the flag is consumed by the key */
    g_assert_false(test_client->mode->flags & FLAG_NOMAP);
    teardown_key_client();
}

static void test_handle_keys_remap(void)
{
    const int remapped[] = {'c'};
    const int noremap[]  = {'b'};

    if (!setup_key_client()) {
        return;
    }
    /* with remap the result of a map is mapped again */
    map_insert(test_client, "a", "b", 'n', TRUE);
    map_insert(test_client, "b", "c", 'n', FALSE);
    map_handle_keys(test_client, (guchar*)"a", 1, TRUE);
    assert_sent(remapped, 1);

    g_array_set_size(sent_keys, 0);
    map_insert(test_client, "a", "b", 'n', FALSE);
    map_handle_keys(test_client, (guchar*)"a", 1, TRUE);
    assert_sent(noremap, 1);
    teardown_key_client();
}

static void test_handle_keys_longest_match(void)
{
    const int expected[] = {'Y'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "g", "X", 'n', FALSE);
    map_insert(test_client, "gg", "Y", 'n', FALSE);
    map_handle_keys(test_client, (guchar*)"gg", 2, TRUE);
    assert_sent(expected, 1);
    teardown_key_client();
}

static void test_handle_keys_ambiguous_timeout(void)
{
    const int expected[] = {'g'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "gg", "G", 'n', FALSE);

    /* the first g could start the mapping, so nothing is sent */
    g_assert_cmpint(map_handle_keys(test_client, (guchar*)"g", 1, TRUE), ==, MAP_AMBIGUOUS);
    g_assert_cmpuint(sent_keys->len, ==, 0);
    g_assert_cmpstr(test_client->map.showcmd, ==, "g");
    g_assert_cmpuint(test_client->map.timout_id, !=, 0);

    /* a timeout flushes the typed keys unmapped */
    map_handle_keys(test_client, (guchar*)"", 0, TRUE);
    assert_sent(expected, 1);
    g_assert_cmpstr(test_client->map.showcmd, ==, "");
    teardown_key_client();
}

static void test_handle_keys_ambiguous_resolved_by_next_key(void)
{
    const int mapped[]   = {'G'};
    const int unmapped[] = {'g', 'x'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "gg", "G", 'n', FALSE);

    g_assert_cmpint(map_handle_keys(test_client, (guchar*)"g", 1, TRUE), ==, MAP_AMBIGUOUS);
    map_handle_keys(test_client, (guchar*)"g", 1, TRUE);
    assert_sent(mapped, 1);

    g_array_set_size(sent_keys, 0);
    map_handle_keys(test_client, (guchar*)"g", 1, TRUE);
    map_handle_keys(test_client, (guchar*)"x", 1, TRUE);
    assert_sent(unmapped, 2);
    teardown_key_client();
}

static void test_handle_keys_csi_sequences(void)
{
    const int unmapped[] = {KEY_UP};
    const int mapped[]   = {'k'};

    if (!setup_key_client()) {
        return;
    }
    /* unmapped special keys reach the mode as termcap key */
    map_handle_keys(test_client, (guchar*)CSI_STR "ku", 3, TRUE);
    assert_sent(unmapped, 1);

    g_array_set_size(sent_keys, 0);
    map_insert(test_client, "<Up>", "k", 'n', FALSE);
    map_handle_keys(test_client, (guchar*)CSI_STR "ku", 3, TRUE);
    assert_sent(mapped, 1);
    teardown_key_client();
}

static void test_handle_keys_showcmd_translation(void)
{
    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "<C-a>b", "x", 'n', FALSE);
    map_handle_keys(test_client, (guchar*)"\x01", 1, TRUE);
    g_assert_cmpstr(test_client->map.showcmd, ==, "^A");
    /* a key the mode wants more of is shown, too */
    map_handle_keys(test_client, (guchar*)"", 0, TRUE);
    g_assert_cmpstr(test_client->map.showcmd, ==, "");
    teardown_key_client();
}

static void test_handle_string(void)
{
    const int ctrl[]    = {1, 'x'};
    const int literal[] = {'<', 'E', 's', 'c', '>'};

    if (!setup_key_client()) {
        return;
    }
    map_handle_string(test_client, "<C-a>x", TRUE);
    assert_sent(ctrl, 2);

    g_array_set_size(sent_keys, 0);
    map_handle_string(test_client, "\\<Esc>", TRUE);
    assert_sent(literal, 5);
    teardown_key_client();
}

static void test_key_pressed(void)
{
    unsigned int i;
    struct {
        guint           keyval;
        GdkModifierType state;
        int             keys[4];
        int             n;
    } data[] = {
        {GDK_KEY_a, 0, {'a'}, 1},
        {GDK_KEY_A, GDK_SHIFT_MASK, {'A'}, 1},
        {GDK_KEY_Return, 0, {0x0d}, 1},
        {GDK_KEY_Escape, 0, {0x1b}, 1},
        {GDK_KEY_BackSpace, 0, {0x08}, 1},
        {GDK_KEY_Tab, 0, {'\t'}, 1},
        {GDK_KEY_a, GDK_CONTROL_MASK, {0x01}, 1},
        /* the special keys are translated into termcap keys */
        {GDK_KEY_Up, 0, {KEY_UP}, 1},
        {GDK_KEY_F5, 0, {KEY_F5}, 1},
        {GDK_KEY_ISO_Left_Tab, GDK_SHIFT_MASK, {KEY_SHIFT_TAB}, 1},
    };

    if (!setup_key_client()) {
        return;
    }
    for (i = 0; i < LENGTH(data); i++) {
        g_array_set_size(sent_keys, 0);
        g_assert_true(on_map_key_pressed(NULL, data[i].keyval, 0, data[i].state, NULL));
        assert_sent(data[i].keys, data[i].n);
        /* typed by the user - but only while the key is processed */
        g_assert_true(sent_typed_flags[0]);
        g_assert_false(test_client->state.typed);
    }
    teardown_key_client();
}

static void test_key_pressed_multibyte(void)
{
    if (!setup_key_client()) {
        return;
    }
    /* a multibyte char is sent byte by byte, the utf-8 bytes of the a with
     * diaeresis are 0xc3 0xa4 */
    g_assert_true(on_map_key_pressed(NULL, GDK_KEY_adiaeresis, 0, 0, NULL));
    g_assert_cmpuint(sent_keys->len, ==, 2);
    g_assert_cmpint(g_array_index(sent_keys, int, 0) & 0xff, ==, 0xc3);
    g_assert_cmpint(g_array_index(sent_keys, int, 1) & 0xff, ==, 0xa4);
    teardown_key_client();
}

static void test_key_pressed_unknown_key_is_unhandled(void)
{
    if (!setup_key_client()) {
        return;
    }
    g_assert_false(on_map_key_pressed(NULL, GDK_KEY_Shift_L, 0, 0, NULL));
    g_assert_cmpuint(sent_keys->len, ==, 0);
    teardown_key_client();
}

static void test_key_pressed_mode_does_not_handle_key(void)
{
    if (!setup_key_client()) {
        return;
    }
    /* keys the mode does not process are given back to gtk */
    handler_processes = FALSE;
    g_assert_false(on_map_key_pressed(NULL, GDK_KEY_a, 0, 0, NULL));
    g_assert_cmpuint(sent_keys->len, ==, 1);
    teardown_key_client();
}

static void test_key_pressed_mapped(void)
{
    const int expected[] = {'G'};

    if (!setup_key_client()) {
        return;
    }
    map_insert(test_client, "gg", "G", 'n', FALSE);
    on_map_key_pressed(NULL, GDK_KEY_g, 0, 0, NULL);
    g_assert_cmpuint(sent_keys->len, ==, 0);
    on_map_key_pressed(NULL, GDK_KEY_g, 0, 0, NULL);
    assert_sent(expected, 1);
    teardown_key_client();
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    have_display = gtk_init_check();
    memset(&vb, 0, sizeof(vb));

    g_test_add_func("/test-map/insert-and-delete", test_map_insert_and_delete);
    g_test_add_func("/test-map/delete-nonexistent", test_map_delete_nonexistent);
    g_test_add_func("/test-map/insert-multiple-modes", test_map_insert_multiple_modes);
    g_test_add_func("/test-map/insert-overwrite", test_map_insert_overwrite);
    g_test_add_func("/test-map/delete-wrong-mode", test_map_delete_wrong_mode);
    g_test_add_func("/test-map/special-keys", test_map_special_keys);
    g_test_add_func("/test-map/ctrl-key", test_map_ctrl_key);
    g_test_add_func("/test-map/init-cleanup", test_map_init_cleanup);

    g_test_add_func("/test-map/convert-keys", test_convert_keys);
    g_test_add_func("/test-map/handle-keys-unmapped", test_handle_keys_unmapped);
    g_test_add_func("/test-map/handle-keys-mapped", test_handle_keys_mapped);
    g_test_add_func("/test-map/handle-keys-use-map-false", test_handle_keys_use_map_false);
    g_test_add_func("/test-map/handle-keys-other-mode-ignored", test_handle_keys_other_mode_ignored);
    g_test_add_func("/test-map/handle-keys-nomap-flag", test_handle_keys_nomap_flag);
    g_test_add_func("/test-map/handle-keys-remap", test_handle_keys_remap);
    g_test_add_func("/test-map/handle-keys-longest-match", test_handle_keys_longest_match);
    g_test_add_func("/test-map/handle-keys-ambiguous-timeout", test_handle_keys_ambiguous_timeout);
    g_test_add_func("/test-map/handle-keys-ambiguous-resolved-by-next-key", test_handle_keys_ambiguous_resolved_by_next_key);
    g_test_add_func("/test-map/handle-keys-csi-sequences", test_handle_keys_csi_sequences);
    g_test_add_func("/test-map/handle-keys-showcmd-translation", test_handle_keys_showcmd_translation);
    g_test_add_func("/test-map/handle-string", test_handle_string);
    g_test_add_func("/test-map/key-pressed", test_key_pressed);
    g_test_add_func("/test-map/key-pressed-multibyte", test_key_pressed_multibyte);
    g_test_add_func("/test-map/key-pressed-unknown-key-is-unhandled", test_key_pressed_unknown_key_is_unhandled);
    g_test_add_func("/test-map/key-pressed-mode-does-not-handle-key", test_key_pressed_mode_does_not_handle_key);
    g_test_add_func("/test-map/key-pressed-mapped", test_key_pressed_mapped);

    return g_test_run();
}
