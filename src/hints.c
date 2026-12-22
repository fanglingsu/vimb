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

#include "config.h"
#include <string.h>
#include <webkit/webkit.h>
#include <jsc/jsc.h>
#include "hints.h"
#include "main.h"
#include "ascii.h"
#include "command.h"
#include "input.h"
#include "map.h"
#include "util.h"
#include "normal.h"
#include "scripts/scripts.h"

/* Maximum time in milliseconds to wait for the web process to answer. */
#define HINTS_EVAL_TIMEOUT 3000
/* Time in milliseconds to keep JavaScript enabled after the hints are cleared. */
#define HINTS_JS_RESTORE_DELAY 300

static struct {
    char           mode;      /* mode identifying char - that last char of the hint prompt */
    int            promptlen; /* length of the hint prompt chars 2 or 3 */
    gboolean       gmode;     /* indicate if the hints 'g' mode is used */
    /* holds the setting if JavaScript can open windows automatically that we
     * have to change to open windows via hinting */
    gboolean       allow_open_win;
    gboolean       allow_javascript;
    guint          timeout_id;
    Client         *timeout_client; /* client the pending timeout fires on */
    guint          restore_id;      /* pending restore of the JavaScript setting */
    Client         *restore_client; /* client the setting is restored on */
} hints;

/* Data of a synchronous evaluation. It is heap allocated, because the result
 * may arrive after the caller gave up waiting. */
typedef struct {
    char     *value;
    gboolean done;
    gboolean timed_out;
    gboolean abandoned;     /* caller does no longer wait, callback frees data */
} HintsEval;

extern struct Vimb vb;

static gboolean call_hints_function(Client *c, const char *func, const char* args,
        gboolean sync);
static char *eval_script_sync(Client *c, const char *js);
static void on_hint_function_finished(GObject *source_object,
        GAsyncResult *result, gpointer user_data);
static void restore_javascript(void);
static gboolean restore_javascript_cb(gpointer data);
static void fire_timeout(Client *c, gboolean on);
static gboolean fire_cb(gpointer data);


VbResult hints_keypress(Client *c, int key)
{
    if (key == KEY_CR) {
        hints_fire(c);

        return RESULT_COMPLETE;
    } else if (key == CTRL('H')) { /* backspace */
        fire_timeout(c, FALSE);
        if (call_hints_function(c, "update", "null", TRUE)) {
            return RESULT_COMPLETE;
        }
    } else if (key == KEY_TAB) {
        fire_timeout(c, FALSE);
        hints_focus_next(c, FALSE);

        return RESULT_COMPLETE;
    } else if (key == KEY_SHIFT_TAB) {
        fire_timeout(c, FALSE);
        hints_focus_next(c, TRUE);

        return RESULT_COMPLETE;
    } else if (key == CTRL('D') || key == CTRL('F') || key == CTRL('B') || key == CTRL('U')) {
        return normal_keypress(c, key);
    } else if (key == CTRL('J') || key == CTRL('K')) {
        return normal_keypress(c, UNCTRL(key));
    } else {
        fire_timeout(c, TRUE);
        /* try to handle the key by the javascript */
        if (call_hints_function(c, "update", (char[]){'"', key, '"', '\0'}, TRUE)) {
            return RESULT_COMPLETE;
        }
    }

    fire_timeout(c, FALSE);
    return RESULT_ERROR;
}

void hints_clear(Client *c)
{
    if (c->mode->flags & FLAG_HINTING) {
        c->mode->flags &= ~FLAG_HINTING;
        /* Note: We intentionally do NOT clear the open_in_new_tab state here.
         * It is consumed by decide_navigation_action after it opens the
         * new tab (or kept across fires in g-mode). If we clear it here,
         * there's a race condition: the JavaScript navigation (from
         * setTimeout(0)) may trigger during the synchronous hints.clear()
         * call below, and if open_in_new_tab was already cleared, the link
         * opens in the current tab instead of a new tab. The state will
         * naturally be consumed when the navigation happens, or will be
         * harmless if no navigation occurs. */
        /* If this was a g-mode (extended) hinting session, the
         * open_in_new_tab / open_in_background flags were kept set across
         * multiple fires so every hinted element opens in a background tab.
         * When the session ends without consuming the flags (e.g. the user
         * aborts with ESC after having fired nothing), reset them so a later
         * normal navigation does not unexpectedly open a background tab. This
         * must not run unconditionally: in regular ;t mode the flags are
         * cleared by decide_navigation_action when the pending navigation
         * fires, and clearing them here would race that navigation. */
        if (hints.gmode) {
            c->state.open_in_new_tab = FALSE;
            c->state.open_in_background = FALSE;
        }
        vb_input_set_text(c, "");

        /* Run this sync else we would disable JavaScript before the hint is
         * fired. */
        call_hints_function(c, "clear", "true", TRUE);

        /* if open window was not allowed for JavaScript, restore this */
        WebKitSettings *setting = webkit_web_view_get_settings(c->webview);
        if (!hints.allow_open_win) {
            g_object_set(G_OBJECT(setting), "javascript-can-open-windows-automatically", hints.allow_open_win, NULL);
        }
        /* The frames need JavaScript for a while to remove their hints and to
         * fire the hinted element. */
        if (!hints.allow_javascript) {
            hints.restore_client = c;
            hints.restore_id = g_timeout_add(HINTS_JS_RESTORE_DELAY, restore_javascript_cb, NULL);
        }
    }
}

/**
 * Cancel a pending hint timeout that would fire on the given client. Must be
 * called before the client is freed.
 */
void hints_cleanup(Client *c)
{
    if (hints.timeout_id && hints.timeout_client == c) {
        g_source_remove(hints.timeout_id);
        hints.timeout_id = 0;
        hints.timeout_client = NULL;
    }
    if (hints.restore_id && hints.restore_client == c) {
        g_source_remove(hints.restore_id);
        hints.restore_id = 0;
        hints.restore_client = NULL;
    }
}

/**
 * Disable JavaScript again that was enabled for the hinting, if the user has
 * it turned off. It is also done early if there is a delayed restore pending.
 */
static void restore_javascript(void)
{
    if (hints.restore_id) {
        g_source_remove(hints.restore_id);
        hints.restore_id = 0;
        g_object_set(G_OBJECT(webkit_web_view_get_settings(hints.restore_client->webview)),
                "enable-javascript", FALSE, NULL);
        hints.restore_client = NULL;
    }
}

static gboolean restore_javascript_cb(gpointer data)
{
    /* The source is removed by returning FALSE. */
    g_object_set(G_OBJECT(webkit_web_view_get_settings(hints.restore_client->webview)),
            "enable-javascript", FALSE, NULL);
    hints.restore_id     = 0;
    hints.restore_client = NULL;

    return G_SOURCE_REMOVE;
}

/**
 * Return whether the currently active hinting runs in extended (g-) mode.
 *
 * @return TRUE if the active hint session was started in g-mode hinting.
 */
gboolean hints_is_gmode(void)
{
    return hints.gmode;
}

void hints_create(Client *c, const char *input)
{
    char *jsargs;

    /* check if the input contains a valid hinting prompt */
    if (!hints_parse_prompt(input, &hints.mode, &hints.gmode)) {
        /* if input is not valid, clear possible previous hint mode */
        if (c->mode->flags & FLAG_HINTING) {
            vb_enter(c, 'n');
        }
        return;
    }

    if (!(c->mode->flags & FLAG_HINTING)) {
        c->mode->flags |= FLAG_HINTING;

        /* For 't' and 'o' in g-mode (extended hint mode), set flags so that
         * the link is opened in a new background tab that does NOT steal focus.
         * This lets the user continue hinting more links without leaving the
         * current page or hint mode. In g-mode, 'o' opens a bg tab (unlike
         * regular ';o' which navigates the current tab). */
        if (hints.gmode) {
            /* In extended hint mode, even 'o' opens in a background tab */
            if (hints.mode == 'o' || hints.mode == 't') {
                c->state.open_in_new_tab = TRUE;
                c->state.open_in_background = TRUE;
            }
        } else if (hints.mode == 't') {
            /* Regular non-g 't' mode: open in new tab, activate it */
            c->state.open_in_new_tab = TRUE;
        }

        WebKitSettings *setting = webkit_web_view_get_settings(c->webview);

        /* a delayed restore of the last hinting would be taken for the setting */
        restore_javascript();

        /* before we enable JavaScript to open new windows, we save the actual
         * value to be able restore it after hints where fired */
        g_object_get(G_OBJECT(setting),
                "javascript-can-open-windows-automatically", &(hints.allow_open_win),
                "enable-javascript", &(hints.allow_javascript),
                NULL);

        /* if window open is already allowed there's no need to allow it again */
        if (!hints.allow_open_win) {
            g_object_set(G_OBJECT(setting), "javascript-can-open-windows-automatically", TRUE, NULL);
        }
        /* TODO This might be a security issue to toggle JavaScript
         * temporarily on. */
        /* This is a hack to allow window.setTimeout() and scroll observers in
         * hinting script which does not work when JavaScript is disabled. */
        if (!hints.allow_javascript) {
            g_object_set(G_OBJECT(setting), "enable-javascript", TRUE, NULL);
        }

        hints.promptlen = hints.gmode ? 3 : 2;

        jsargs = g_strdup_printf("'%s', %s, %d, '%s', %s, %s",
            (char[]){hints.mode, '\0'},
            hints.gmode ? "true" : "false",
            MAXIMUM_HINTS,
            GET_CHAR(c, "hint-keys"),
            GET_BOOL(c, "hint-follow-last") ? "true" : "false",
            GET_BOOL(c, "hint-keys-same-length") ? "true" : "false"
        );

        call_hints_function(c, "init", jsargs, FALSE);
        g_free(jsargs);

        /* if hinting is started there won't be any additional filter given and
         * we can go out of this function */
        return;
    }

    if (GET_BOOL(c, "hint-match-element")) {
        char *filter = util_strescape(input + hints.promptlen, NULL);

        jsargs = g_strdup_printf("\"%s\"", filter);
        call_hints_function(c, "filter", jsargs, FALSE);
        g_free(jsargs);
        g_free(filter);
    }
}

void hints_focus_next(Client *c, const gboolean back)
{
    call_hints_function(c, "focus", back ? "true" : "false", FALSE);
}

void hints_fire(Client *c)
{
    call_hints_function(c, "fire", "", FALSE);
}

void hints_follow_link(Client *c, const gboolean back, int count)
{
    /* TODO implement outside of hints.c */
    /* We would previously "piggyback" on hints.js for the "js" part of this feature
     * but this would actually be more elegant in its own JS file. This has nothing
     * to do with hints.
     */
    /* char *json = g_strdup_printf(                            */
    /*     "[%s]",                                              */
    /*     back ? vb.config.prevpattern : vb.config.nextpattern */
    /* );                                                       */

    /* JSValueRef arguments[] = {                               */
    /*     js_string_to_ref(hints.ctx, back ? "prev" : "next"), */
    /*     js_object_to_ref(hints.ctx, json),                   */
    /*     JSValueMakeNumber(hints.ctx, count)                  */
    /* };                                                       */
    /* g_free(json);                                            */

    /* call_hints_function(c, "followLink", 3, arguments);         */
}

void hints_increment_uri(Client *c, int count)
{
    char *jsargs;

    jsargs = g_strdup_printf("%d", count);
    call_hints_function(c, "incrementUri", jsargs, FALSE);
    g_free(jsargs);
}

/**
 * Checks if the given hint prompt belong to a known and valid hints mode and
 * parses the mode and is_gmode into given pointers.
 *
 * The given prompt sting may also contain additional chars after the prompt.
 *
 * @prompt:   String to be parsed as prompt. The Prompt can be followed by
 *            additional characters.
 * @mode:     Pointer to char that will be filled with mode char if prompt was
 *            valid and given pointer is not NULL.
 * @is_gmode: Pointer to gboolean to be filled with the flag to indicate gmode
 *            hinting.
 */
gboolean hints_parse_prompt(const char *prompt, char *mode, gboolean *is_gmode)
{
    gboolean res;
    char pmode = '\0';
#ifdef FEATURE_QUEUE
    static char *modes   = "eiIkoOpPstTxyY";
    static char *g_modes = "IopPstyY";
#else
    static char *modes   = "eiIkoOstTxyY";
    static char *g_modes = "IostyY";
#endif

    if (!prompt) {
        return FALSE;
    }

    /* get the mode identifying char from prompt */
    if (*prompt == ';') {
        pmode = prompt[1];
    } else if (*prompt == 'g' && strlen(prompt) >= 3) {
        /* get mode for g;X hint modes */
        pmode = prompt[2];
    }

    /* no mode found in prompt */
    if (!pmode) {
        return FALSE;
    }

    res = *prompt == 'g'
        ? strchr(g_modes, pmode) != NULL
        : strchr(modes, pmode) != NULL;

    /* fill pointer only if the prompt was valid */
    if (res) {
        if (mode != NULL) {
            *mode = pmode;
        }
        if (is_gmode != NULL) {
            *is_gmode = *prompt == 'g';
        }
    }

    return res;
}

/**
 * Runs the script in the script world of the hints script and ignores its
 * result.
 */
void hints_run(Client *c, const char *js)
{
    webkit_web_view_evaluate_javascript(c->webview, js, -1, HINTS_SCRIPT_WORLD,
        NULL, NULL, NULL, NULL);
}

static gboolean call_hints_function(Client *c, const char *func, const char* args,
        gboolean sync)
{
    char *jscode;
    char *value;
    /* Default value is only return in case of async call. */
    gboolean success = TRUE;

    jscode = g_strdup_printf("hints.%s(%s);", func, args);
    if (sync) {
        value   = eval_script_sync(c, jscode);
        success = hints_handle_result(c, value);
        g_free(value);
    } else {
        webkit_web_view_evaluate_javascript(c->webview, jscode, -1,
            HINTS_SCRIPT_WORLD, NULL, NULL, on_hint_function_finished, c);
    }
    g_free(jscode);

    return success;
}

/**
 * Get the string a finished evaluation returned. Returns NULL on failure.
 * Anything but a string is turned into an empty string.
 */
static char *eval_result_string(WebKitWebView *webview, GAsyncResult *result)
{
    GError *error = NULL;
    JSCValue *value;
    char *str = NULL;

    value = webkit_web_view_evaluate_javascript_finish(webview, result, &error);
    if (error) {
        g_warning("Hint function failed: %s", error->message);
        g_error_free(error);
    } else {
        str = (value && jsc_value_is_string(value))
            ? jsc_value_to_string(value)
            : g_strdup("");
    }
    g_clear_object(&value);

    return str;
}

static void on_hint_function_finished(GObject *source_object,
        GAsyncResult *result, gpointer user_data)
{
    Client *c = (Client *)user_data;
    Client *p;
    char *value;

    value = eval_result_string(WEBKIT_WEB_VIEW(source_object), result);

    /* The tab might be closed in the meantime. */
    for (p = vb.clients; p; p = p->next) {
        if (p == c) {
            break;
        }
    }
    if (p && value && (p->mode->flags & FLAG_HINTING)) {
        /* A result that arrives after the hinting was left is outdated. */
        hints_handle_result(c, value);
    }
    g_free(value);
}

static void on_hint_function_finished_sync(GObject *source_object,
        GAsyncResult *result, gpointer user_data)
{
    HintsEval *data = (HintsEval *)user_data;

    data->value = eval_result_string(WEBKIT_WEB_VIEW(source_object), result);
    data->done  = TRUE;
    if (data->abandoned) {
        g_free(data->value);
        g_free(data);
    }
}

static gboolean on_hint_function_timeout(gpointer user_data)
{
    ((HintsEval *)user_data)->timed_out = TRUE;

    return G_SOURCE_REMOVE;
}

/**
 * Evaluate the script in the script world of the hints and wait for the result.
 * The main loop is iterated while waiting, but after HINTS_EVAL_TIMEOUT we give
 * up, so a hanging web process does not freeze the UI. The client is kept alive
 * while waiting, see tab_free().
 *
 * Returns the result as newly allocated string or NULL on failure.
 */
static char *eval_script_sync(Client *c, const char *js)
{
    HintsEval *data;
    char *value = NULL;
    guint timeout_id;

    data = g_new0(HintsEval, 1);
    webkit_web_view_evaluate_javascript(c->webview, js, -1, HINTS_SCRIPT_WORLD,
        NULL, NULL, on_hint_function_finished_sync, data);

    timeout_id = g_timeout_add(HINTS_EVAL_TIMEOUT, on_hint_function_timeout, data);
    c->state.sync_waits++;
    while (!data->done && !data->timed_out) {
        g_main_context_iteration(NULL, TRUE);
    }
    c->state.sync_waits--;

    if (data->done) {
        if (!data->timed_out) {
            g_source_remove(timeout_id);
        }
        value = data->value;
        g_free(data);
    } else {
        g_warning("Timeout while waiting for the web process to evaluate a hint function");
        data->abandoned = TRUE;
    }

    return value;
}

/**
 * Handle the result of a hint function. It is the return value of the function
 * or, if the result was not known by then, it is sent by the script later.
 *
 * Returns FALSE if the result is an error or missing.
 */
gboolean hints_handle_result(Client *c, char *value)
{
    if (!value || !strncmp(value, "ERROR:", 6)) {
        vb_statusbar_show_hover_url(c, LINK_TYPE_NONE, NULL);
        return FALSE;
    }
    if (!strncmp(value, "OVER:", 5)) {
        /* If focused elements src is given fire mouse-target-changed signal
         * to show its uri in the statusbar. */
        if (*(value + 7)) {
            /* We get OVER:{I,A}:element-url so we use byte 6 to check for the
             * hinted element type image I or link A. */
            if (*(value + 5) == 'I') {
                vb_statusbar_show_hover_url(c, LINK_TYPE_IMAGE, value + 7);
            } else {
                vb_statusbar_show_hover_url(c, LINK_TYPE_LINK, value + 7);
            }
        }
    } else if (!strncmp(value, "DONE:", 5)) {
        fire_timeout(c, FALSE);
        /* Change to normal mode only if we are currently in command mode and
         * we are not in g-mode hinting. This is required to not switch to
         * normal mode when the hinting triggered a click that set focus on
         * editable element that lead vimb to switch to input mode. */
        if (!hints.gmode && c->mode->id == 'c') {
            vb_enter(c, 'n');
        }
        /* Note: For 't' mode (open in new tab), the open_in_new_tab flag is
         * already set in hints_create() on the client state. We don't need to
         * set it again here. The flag is on the client, not the mode, to avoid
         * affecting other tabs. */
    } else if (!strncmp(value, "INSERT:", 7)) {
        fire_timeout(c, FALSE);
        vb_enter(c, 'i');
        if (hints.mode == 'e') {
            input_open_editor(c);
        }
    } else if (!strncmp(value, "DATA:", 5)) {
        fire_timeout(c, FALSE);
        /* switch first to normal mode - else we would clear the inputbox
         * on switching mode also if we want to show yanked data */
        if (!hints.gmode) {
            vb_enter(c, 'n');
        }

        char *v = (value + 5);
        Arg a   = {0};
        /* put the hinted value into register "; */
        vb_register_add(c, ';', v);
        switch (hints.mode) {
            /* used if images should be opened */
            case 'i':
            case 'I':
                a.s = v;
                if (hints.mode == 'I') {
                    /* 'I': open image in new tab. In g-mode (extended hint mode),
                     * use background tab so focus stays on current page/hints. */
                    a.i = hints.gmode ? TARGET_TAB_BG : TARGET_TAB;
                } else {
                    a.i = TARGET_CURRENT;
                }
                vb_load_uri(c, &a);
                break;

            case 'O':
            case 'T':
                vb_echo(c, MSG_NORMAL, FALSE, "%s %s", (hints.mode == 'T') ? ":tabopen" : ":open", v);
                if (!hints.gmode) {
                    vb_enter(c, 'c');
                }
                break;

            case 's':
                a.s = v;
                a.i = COMMAND_SAVE_URI;
                command_save(c, &a);
                break;

            case 'x':
                map_handle_string(c, GET_CHAR(c, "x-hint-command"), TRUE);
                break;

            case 'y':
            case 'Y':
                a.i = COMMAND_YANK_ARG;
                a.s = v;
                command_yank(c, &a, c->state.current_register);
                break;

#ifdef FEATURE_QUEUE
            case 'p':
            case 'P':
                a.s = v;
                a.i = (hints.mode == 'P') ? COMMAND_QUEUE_UNSHIFT : COMMAND_QUEUE_PUSH;
                command_queue(c, &a);
                break;
#endif
        }
    }

    return TRUE;
}

static void fire_timeout(Client *c, gboolean on)
{
    int millis;
    /* remove possible timeout function */
    if (hints.timeout_id) {
        g_source_remove(hints.timeout_id);
        hints.timeout_id = 0;
    }

    if (on) {
        millis = GET_INT(c, "hint-timeout");
        if (millis) {
            hints.timeout_id = g_timeout_add(millis, (GSourceFunc)fire_cb, c);
            hints.timeout_client = c;
        }
    }
}

static gboolean fire_cb(gpointer data)
{
    hints_fire(data);

    /* remove timeout id for the timeout that is removed by return value of
     * false automatic */
    hints.timeout_id = 0;
    hints.timeout_client = NULL;
    return FALSE;
}
