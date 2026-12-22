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

#include <glib.h>
#include <glib/gstdio.h>
#include <string.h>
#include <src/config.h>
#include <src/webextension/ext-util.h>

static void test_create_tmp_file(void)
{
    char *file = NULL, *content = NULL;

    g_assert_true(ext_util_create_tmp_file("hello\nworld", &file));
    g_assert_nonnull(file);
    g_assert_true(g_file_test(file, G_FILE_TEST_IS_REGULAR));
    g_assert_true(g_file_get_contents(file, &content, NULL, NULL));
    g_assert_cmpstr(content, ==, "hello\nworld");
    /* the file name carries the project prefix */
    g_assert_nonnull(strstr(file, PROJECT "-"));

    g_unlink(file);
    g_free(file);
    g_free(content);
}

static void test_create_tmp_file_empty_content(void)
{
    char *file = NULL, *content = NULL;
    gsize len = 1;

    g_assert_true(ext_util_create_tmp_file("", &file));
    g_assert_true(g_file_get_contents(file, &content, &len, NULL));
    g_assert_cmpuint(len, ==, 0);

    g_unlink(file);
    g_free(file);
    g_free(content);
}

static void test_create_tmp_file_unique_names(void)
{
    char *a = NULL, *b = NULL;

    g_assert_true(ext_util_create_tmp_file("a", &a));
    g_assert_true(ext_util_create_tmp_file("b", &b));
    g_assert_cmpstr(a, !=, b);

    g_unlink(a);
    g_unlink(b);
    g_free(a);
    g_free(b);
}

static void test_create_tmp_file_failure(void)
{
    if (g_test_subprocess()) {
        char *file = NULL;

        /* an unusable tmp dir makes the creation fail */
        g_setenv("TMPDIR", "/nonexistent/vimb-test", TRUE);
        g_assert_false(ext_util_create_tmp_file("x", &file));
        g_assert_null(file);
        return;
    }
    g_test_trap_subprocess(NULL, 0, 0);
    /* the failure is reported as critical, which is fatal in tests */
    g_test_trap_assert_failed();
    g_test_trap_assert_stderr("*Could not create temp file*");
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/test-ext-util/create-tmp-file", test_create_tmp_file);
    g_test_add_func("/test-ext-util/create-tmp-file/empty", test_create_tmp_file_empty_content);
    g_test_add_func("/test-ext-util/create-tmp-file/unique", test_create_tmp_file_unique_names);
    g_test_add_func("/test-ext-util/create-tmp-file/failure", test_create_tmp_file_failure);

    return g_test_run();
}
