/**
 * vimb - a webkit based vim like browser.
 *
 * Copyright (C) 2012-2018 Daniel Carl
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

#include "ascii.h"
#include "command.h"
#include "config.h"
#include "input.h"
#include "main.h"
#include "normal.h"
#include "util.h"
#include "ext-proxy.h"
#include "hints.h"

/* Identifies an editing of a text field to match the answers of the page. */
static guint editor_token = 0;

static void input_editor_formfiller(const char *text, Client *c, gpointer data);

/**
 * Function called when vimb enters the input mode.
 */
void input_enter(Client *c)
{
    /* switch focus first to make sure we can write to the inputbox without
     * disturbing the user */
    gtk_widget_grab_focus(GTK_WIDGET(c->webview));
    vb_modelabel_update(c, "-- INPUT --");
    ext_proxy_eval_script(c, "var vimb_input_mode_element = document.activeElement;", NULL);
}

/**
 * Called when the input mode is left.
 */
void input_leave(Client *c)
{
    ext_proxy_eval_script(c,
        "if (typeof vimb_input_mode_element !== 'undefined' && vimb_input_mode_element) vimb_input_mode_element.blur();",
        NULL);
    vb_modelabel_update(c, "");
}

/**
 * Handles the keypress events from webview and inputbox.
 */
VbResult input_keypress(Client *c, int key)
{
    static gboolean ctrlo = FALSE;

    if (ctrlo) {
        /* if we are in ctrl-O mode perform the next keys as normal mode
         * commands until the command is complete or error */
        VbResult res = normal_keypress(c, key);
        if (res != RESULT_MORE) {
            ctrlo = FALSE;
            /* Don't overwrite the mode label in case we landed in another
             * mode. This might occurre by CTRL-0 CTRL-Z or after running ex
             * command, where we mainly end up in normal mode. */
            if (c->mode->id == 'i') {
                /* reenter the input mode */
                input_enter(c);
            }
        }
        return res;
    }

    switch (key) {
        case CTRL('['): /* esc */
            vb_enter(c, 'n');
            return RESULT_COMPLETE;

        case CTRL('O'):
            /* enter CTRL-0 mode to execute next command in normal mode */
            ctrlo           = TRUE;
            c->mode->flags |= FLAG_NOMAP;
            vb_modelabel_update(c, "-- (input) --");
            return RESULT_MORE;

        case CTRL('T'):
            return input_open_editor(c);

        case CTRL('Z'):
            vb_enter(c, 'p');
            return RESULT_COMPLETE;
    }

    c->state.processed_key = FALSE;
    return RESULT_ERROR;
}

/**
 * Starts editing the focused text field in the external editor. The script of
 * the page that owns the field reports its text, that input_editor_start()
 * gets to hand over to the editor.
 */
VbResult input_open_editor(Client *c)
{
    char *js;

    g_assert(c);

    js = g_strdup_printf("hints.edit(\"open\",%u,null);", ++editor_token);
    hints_run(c, js);
    g_free(js);

    return RESULT_COMPLETE;
}

/**
 * Runs the external editor on the text, that the script reported for an
 * editor opened by input_open_editor(). The message looks like "TOKEN:TEXT".
 */
void input_editor_start(Client *c, const char *message)
{
    char *end, *js, *text;
    guint64 token = g_ascii_strtoull(message, &end, 10);

    if (*end != ':') {
        return;
    }

    text = g_strdup(end + 1);
    if (command_spawn_editor(c, &((Arg){0, text}), input_editor_formfiller, GUINT_TO_POINTER((guint)token))) {
        /* disable the field while the editor runs */
        js = g_strdup_printf("hints.edit(\"lock\",%u,null);", (guint)token);
    } else {
        js = g_strdup_printf("hints.edit(\"close\",%u,null);", (guint)token);
    }
    hints_run(c, js);
    g_free(js);
    g_free(text);
}

static void input_editor_formfiller(const char *text, Client *c, gpointer data)
{
    char *escaped, *js;

    /* put the text back into the field and enable it */
    if (text) {
        escaped = util_strescape(text, NULL);
        js = g_strdup_printf("hints.edit(\"close\",%u,\"%s\");", GPOINTER_TO_UINT(data), escaped);
        g_free(escaped);
    } else {
        js = g_strdup_printf("hints.edit(\"close\",%u,null);", GPOINTER_TO_UINT(data));
    }
    hints_run(c, js);
    g_free(js);
}
