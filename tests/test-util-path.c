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
#include <src/util.h>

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

static void test_create_dir_nested_and_idempotent(void)
{
    char *tmp  = g_dir_make_tmp("vimb-test-XXXXXX", NULL);
    char *path = g_build_filename(tmp, "a", "b", "c", NULL);

    g_assert_true(util_create_dir_if_not_exists(path));
    g_assert_true(g_file_test(path, G_FILE_TEST_IS_DIR));

    /* creating an existing directory is not an error */
    g_assert_true(util_create_dir_if_not_exists(path));

    g_free(path);
    rm_rf(tmp);
    g_free(tmp);
}

static void test_create_dir_fails_below_file(void)
{
    char *tmp  = g_dir_make_tmp("vimb-test-XXXXXX", NULL);
    char *file = g_build_filename(tmp, "file", NULL);
    char *path = g_build_filename(file, "sub", NULL);

    g_assert_true(g_file_set_contents(file, "x", -1, NULL));

    g_test_expect_message(NULL, G_LOG_LEVEL_CRITICAL, "*Could not create directory*");
    g_assert_false(util_create_dir_if_not_exists(path));
    g_test_assert_expected_messages();

    g_free(path);
    g_free(file);
    rm_rf(tmp);
    g_free(tmp);
}

static void test_build_path_absolute_ignores_dir(void)
{
    char *tmp  = g_dir_make_tmp("vimb-test-XXXXXX", NULL);
    char *in   = g_build_filename(tmp, "x", "y", "file.txt", NULL);
    char *dir  = g_build_filename(tmp, "ignored", NULL);
    char *out  = util_build_path(in, dir);
    char *made = g_build_filename(tmp, "x", "y", NULL);

    g_assert_cmpstr(out, ==, in);
    /* the directory part is created, the file itself is not */
    g_assert_true(g_file_test(made, G_FILE_TEST_IS_DIR));
    g_assert_false(g_file_test(in, G_FILE_TEST_EXISTS));
    g_assert_false(g_file_test(dir, G_FILE_TEST_EXISTS));

    g_free(made);
    g_free(out);
    g_free(dir);
    g_free(in);
    rm_rf(tmp);
    g_free(tmp);
}

static void test_build_path_relative_uses_dir(void)
{
    char *tmp  = g_dir_make_tmp("vimb-test-XXXXXX", NULL);
    char *out  = util_build_path("sub/file.txt", tmp);
    char *want = g_build_filename(tmp, "sub", "file.txt", NULL);
    char *made = g_build_filename(tmp, "sub", NULL);

    g_assert_cmpstr(out, ==, want);
    g_assert_true(g_file_test(made, G_FILE_TEST_IS_DIR));

    g_free(made);
    g_free(want);
    g_free(out);
    rm_rf(tmp);
    g_free(tmp);
}

static void test_build_path_relative_without_dir_uses_cwd(void)
{
    char *cwd  = g_get_current_dir();
    char *want = g_build_filename(cwd, "vimb-test-file", NULL);
    char *out  = util_build_path("vimb-test-file", NULL);

    g_assert_cmpstr(out, ==, want);
    g_free(out);

    /* an empty dir behaves like no dir */
    out = util_build_path("vimb-test-file", "");
    g_assert_cmpstr(out, ==, want);

    g_free(out);
    g_free(want);
    g_free(cwd);
}

static void test_build_path_expands_variables(void)
{
    char *tmp  = g_dir_make_tmp("vimb-test-XXXXXX", NULL);
    char *want = g_build_filename(tmp, "x", "f", NULL);
    char *out;

    g_assert_true(g_setenv("VIMB_TEST_DIR", tmp, TRUE));

    out = util_build_path("$VIMB_TEST_DIR/x/f", NULL);
    g_assert_cmpstr(out, ==, want);
    g_free(out);

    /* the dir argument is expanded too */
    out = util_build_path("x/f", "$VIMB_TEST_DIR");
    g_assert_cmpstr(out, ==, want);
    g_free(out);

    g_unsetenv("VIMB_TEST_DIR");
    g_free(want);
    rm_rf(tmp);
    g_free(tmp);
}

static void test_build_path_fails_if_parent_is_file(void)
{
    char *tmp  = g_dir_make_tmp("vimb-test-XXXXXX", NULL);
    char *file = g_build_filename(tmp, "file", NULL);
    char *in   = g_build_filename(file, "sub", "x", NULL);

    g_assert_true(g_file_set_contents(file, "x", -1, NULL));

    g_test_expect_message(NULL, G_LOG_LEVEL_CRITICAL, "*Could not create directory*");
    g_assert_null(util_build_path(in, NULL));
    g_test_assert_expected_messages();

    g_free(in);
    g_free(file);
    rm_rf(tmp);
    g_free(tmp);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/test-util-path/create-dir/nested", test_create_dir_nested_and_idempotent);
    g_test_add_func("/test-util-path/create-dir/below-file", test_create_dir_fails_below_file);
    g_test_add_func("/test-util-path/build-path/absolute", test_build_path_absolute_ignores_dir);
    g_test_add_func("/test-util-path/build-path/relative", test_build_path_relative_uses_dir);
    g_test_add_func("/test-util-path/build-path/cwd", test_build_path_relative_without_dir_uses_cwd);
    g_test_add_func("/test-util-path/build-path/variables", test_build_path_expands_variables);
    g_test_add_func("/test-util-path/build-path/parent-is-file", test_build_path_fails_if_parent_is_file);

    return g_test_run();
}
