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
#include <src/util.h>
#include <src/main.h>

/* Expands the whole string the way callers loop over util_parse_expansion. */
static char *expand(const char *in, int flags, const char *quoteable)
{
    GString *str = g_string_new("");
    const char *p;

    for (p = in; *p; p++) {
        util_parse_expansion(&p, str, flags, quoteable);
    }
    return g_string_free(str, FALSE);
}

static void test_expansion(void)
{
    unsigned int i;
    char *out, *exp_tilde;
    const int both = UTIL_EXP_TILDE | UTIL_EXP_DOLLAR;
    struct {
        const char *in;
        int         flags;
        const char *quoteable;
        const char *out;
    } data[] = {
        {"$VB_TEST_VAR", UTIL_EXP_DOLLAR, "", "value"},
        {"a$VB_TEST_VAR/b", UTIL_EXP_DOLLAR, "", "avalue/b"},
        {"${VB_TEST_VAR}x", UTIL_EXP_DOLLAR, "", "valuex"},
        /* unset variables expand to nothing */
        {"a$VB_TEST_UNSET.b", UTIL_EXP_DOLLAR, "", "a.b"},
        /* without the flag the text is taken as is */
        {"$VB_TEST_VAR", UTIL_EXP_TILDE, "", "$VB_TEST_VAR"},
        {"~/x", UTIL_EXP_DOLLAR, "", "~/x"},
        /* escaping */
        {"\\$VB_TEST_VAR", UTIL_EXP_DOLLAR, "", "$VB_TEST_VAR"},
        {"\\ a", UTIL_EXP_DOLLAR, " ", " a"},
        {"\\n", UTIL_EXP_DOLLAR, "", "\\n"},
        {"a\\", UTIL_EXP_DOLLAR, "", "a\\"},
        /* unknown user and lone tilde are kept */
        {"~", both, "", "~"},
        {"~vb_no_such_user_x", both, "", "~vb_no_such_user_x"},
    };

    g_setenv("VB_TEST_VAR", "value", TRUE);
    g_unsetenv("VB_TEST_UNSET");

    for (i = 0; i < LENGTH(data); i++) {
        out = expand(data[i].in, data[i].flags, data[i].quoteable);
        g_assert_cmpstr(out, ==, data[i].out);
        g_free(out);
    }

    /* ~/ expands to the home dir */
    out = expand("~/x", both, "");
    exp_tilde = g_strconcat(g_get_home_dir(), "/x", NULL);
    g_assert_cmpstr(out, ==, exp_tilde);
    g_free(out);
    g_free(exp_tilde);
}

static void test_expansion_return(void)
{
    GString *str = g_string_new("");
    const char *in = "$VB_TEST_VAR";

    g_setenv("VB_TEST_VAR", "value", TRUE);
    g_assert_true(util_parse_expansion(&in, str, UTIL_EXP_DOLLAR, ""));
    g_assert_cmpstr(str->str, ==, "value");
    /* pointer rests on the last consumed char */
    g_assert_cmpint(*in, ==, 'R');

    in = "plain";
    g_string_truncate(str, 0);
    g_assert_false(util_parse_expansion(&in, str, UTIL_EXP_DOLLAR, ""));
    g_assert_cmpstr(str->str, ==, "p");
    g_string_free(str, TRUE);
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/test-util-expansion/expand", test_expansion);
    g_test_add_func("/test-util-expansion/return", test_expansion_return);

    return g_test_run();
}
