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
#include <gtk/gtk.h>
#include <glib-unix.h>
#include <regex.h>
#include <libsoup/soup.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <signal.h>
#include <unistd.h>
#include <webkit/webkit.h>
#include <libintl.h>
#include "hints.h"
#include "../version.h"
#include "ascii.h"
#include "command.h"
#include "completion.h"
#include "ex.h"
#include "ext-proxy.h"
#include "handler.h"
#include "history.h"
#include "input.h"
#include "main.h"
#include "map.h"
#include "normal.h"
#include "setting.h"
#include "shortcut.h"
#include "util.h"
#include "autocmd.h"
#include "file-storage.h"
#include "context-menu.h"
#include "webextension/ext-main.h"

static void client_destroy(Client *c);
static Client *client_new(WebKitWebView *webview);
static void client_show(WebKitWebView *webview, Client *c);
static GtkWidget *create_window(Client *c);
static gboolean input_clear(Client *c);
static void input_print(Client *c, MessageType type, gboolean hide,
        const char *message);
static gboolean is_plausible_uri(const char *path);
static void marks_clear(Client *c);
static void mode_free(Mode *mode);
static void on_textbuffer_changed(GtkTextBuffer *textbuffer, gpointer user_data);
static gboolean on_input_key_pressed(GtkEventControllerKey *controller, guint keyval,
        guint keycode, GdkModifierType state, gpointer user_data);
/* WebKitGTK 6.0: download-started signal moved from WebKitWebContext to WebKitNetworkSession */
static void on_webctx_download_started(WebKitNetworkSession *session,
        WebKitDownload *download, gpointer user_data);
/* WebKitGTK 6.0: initialize-web-extensions signal removed - callback no longer needed */
/* static void on_webctx_init_web_extension(WebKitWebContext *webctx, gpointer data); */
static gboolean on_webdownload_decide_destination(WebKitDownload *download,
        gchar *suggested_filename, Client *c);
static void on_webdownload_response_received(WebKitDownload *download,
        GParamSpec *ps, Client *c);
static void spawn_download_command(Client *c, WebKitURIResponse *response);
static void on_webdownload_failed(WebKitDownload *download,
        GError *error, Client *c);
static void on_webdownload_finished(WebKitDownload *download, Client *c);
static void on_webdownload_received_data(WebKitDownload *download,
        guint64 data_length, Client *c);
static void on_webview_close(WebKitWebView *webview, Client *c);
static WebKitWebView *on_webview_create(WebKitWebView *webview,
        WebKitNavigationAction *navact, Client *c);
static gboolean on_webview_decide_policy(WebKitWebView *webview,
        WebKitPolicyDecision *dec, WebKitPolicyDecisionType type, Client *c);
static void decide_navigation_action(Client *c, WebKitPolicyDecision *dec);
static void decide_new_window_action(Client *c, WebKitPolicyDecision *dec);
static void decide_response(Client *c, WebKitPolicyDecision *dec);
static void on_webview_load_changed(WebKitWebView *webview,
        WebKitLoadEvent event, Client *c);
static void on_webview_mouse_target_changed(WebKitWebView *webview,
        WebKitHitTestResult *result, guint modifiers, Client *c);
static void on_webview_notify_estimated_load_progress(WebKitWebView *webview,
        GParamSpec *spec, Client *c);
static void on_webview_notify_title(WebKitWebView *webview, GParamSpec *pspec,
        Client *c);
static void on_webview_notify_uri(WebKitWebView *webview, GParamSpec *pspec,
        Client *c);
static void on_webview_ready_to_show(WebKitWebView *webview, Client *c);
/* WebKitGTK 6.0: web-process-crashed signal replaced with web-process-terminated */
static void on_webview_web_process_terminated(WebKitWebView *webview,
        WebKitWebProcessTerminationReason reason, Client *c);
static gboolean on_webview_authenticate(WebKitWebView *webview,
        WebKitAuthenticationRequest *request, Client *c);
static gboolean on_webview_enter_fullscreen(WebKitWebView *webview, Client *c);
static gboolean on_webview_leave_fullscreen(WebKitWebView *webview, Client *c);
/* GTK4: close-request signal doesn't take GdkEvent parameter */
static gboolean on_window_delete_event(GtkWidget *window, Client *c);
static void on_window_destroy(GtkWidget *window, Client *c);
static gboolean quit(Client *c);
static gboolean quit_force(Client *c);
static void tab_close(Client *c, gboolean force);
static void read_from_stdin(Client *c);
static void register_cleanup(Client *c);
static void update_title(Client *c);
static void update_urlbar(Client *c);
static void set_statusbar_style(Client *c, StatusType type);
static void set_title(Client *c, const char *title);
#ifdef FEATURE_NO_TABS
static void spawn_new_instance(const char *uri);
#endif
#ifdef FREE_ON_QUIT
static void vimb_cleanup(void);
#endif
static void vimb_setup(void);
static WebKitWebView *webview_new(Client *c, WebKitWebView *webview);
static void on_found_text(WebKitFindController *finder, guint count, Client *c);
static void on_failed_to_find_text(WebKitFindController *finder, Client *c);
static gboolean on_user_message_received(WebKitWebView *webview, WebKitUserMessage *message, Client *c);
static gboolean on_permission_request(WebKitWebView *webview,
        WebKitPermissionRequest *request, Client *c);
/* GTK4: Scroll handling changed - GdkEvent is opaque, may need event controller */
static gboolean on_scroll(GtkEventControllerScroll *controller, gdouble dx, gdouble dy, Client *c);
static void on_script_message_focus(WebKitUserContentManager *manager,
        JSCValue *value, gpointer data);
static void on_script_message_scroll(WebKitUserContentManager *manager,
        JSCValue *value, gpointer data);
static void on_script_message_hints(WebKitUserContentManager *manager,
        JSCValue *value, gpointer data);
static gboolean profileOptionArgFunc(const gchar *option_name,
        const gchar *value, gpointer data, GError **error);
static gboolean autocmdOptionArgFunc(const gchar *option_name,
        const gchar *value, gpointer data, GError **error);
/* Tab management */
static void create_main_window(void);
static void on_notebook_switch_page(GtkNotebook *notebook, GtkWidget *page,
        guint page_num, gpointer user_data);
static void update_tab_label(Client *c);
static gboolean on_main_window_delete_event(GtkWidget *window, gpointer data);
static void on_main_window_destroy(GtkWidget *window, gpointer data);

struct Vimb vb;

/* GTK4: Use GMainLoop instead of gtk_main */
static GMainLoop *main_loop = NULL;

/* Signal handler for graceful shutdown on CTRL-C */
static gboolean signal_handler_cb(gpointer user_data)
{
    if (main_loop && g_main_loop_is_running(main_loop)) {
        g_main_loop_quit(main_loop);
    }
    return G_SOURCE_REMOVE;
}

/**
 * Set the destination for a download according to suggested file name and
 * possible given path.
 */
gboolean vb_download_set_destination(Client *c, WebKitDownload *download,
    char *suggested_filename, const char *path)
{
    char *download_path, *dir, *file, *basename = NULL;

    download_path = GET_CHAR(c, "download-path");

    if (!suggested_filename || !*suggested_filename) {
        const char *download_uri;
        GUri *parsed_uri = NULL;
        char *decoded_uri;

        /* Try to find a matching name if there is no suggested filename. */
        download_uri = webkit_uri_request_get_uri(webkit_download_get_request(download));
        parsed_uri   = g_uri_parse(download_uri, G_URI_FLAGS_NONE, NULL);
        decoded_uri  = g_uri_to_string(parsed_uri);
        basename     = g_filename_display_basename(decoded_uri);

        suggested_filename = basename;

        g_uri_unref(parsed_uri);
        g_free(decoded_uri);
    }

    /* Prepare the path to save the download. */
    if (path && *path) {
        file = util_build_path(path, download_path);

        /* if file is an directory append a file name */
        if (file && g_file_test(file, (G_FILE_TEST_IS_DIR))) {
            dir  = file;
            file = g_build_filename(dir, suggested_filename, NULL);
            g_free(dir);
        }
    } else {
        file = util_build_path(suggested_filename, download_path);
    }

    g_free(basename);

    if (!file) {
        return FALSE;
    }

    /* If the filepath exists already insert numerical suffix before file
     * extension. */
    if (g_file_test(file, G_FILE_TEST_EXISTS)) {
        const char *dot_pos;
        char *num = NULL;
        GString *tmp;
        gssize suffix;
        int i = 1;

        /* position on .tar. (special case, extension with two dots),
         * position on last dot (if any) otherwise */
        const char *base = strrchr(file, '/');
        base = base ? base + 1 : file;
        if (!(dot_pos = strstr(base, ".tar."))) {
            dot_pos = strrchr(base, '.');
        }

        /* the position to insert the suffix at */
        if (dot_pos) {
            suffix = dot_pos - file;
        } else {
            suffix = strlen(file);
        }

        tmp = g_string_new(NULL);

        /* Construct a new complete download filepath with suffix before the
         * file extension. */
        do {
            num = g_strdup_printf("_%d", i++);
            g_string_assign(tmp, file);
            g_string_insert(tmp, suffix, num);
            g_free(num);
        } while (g_file_test(tmp->str, G_FILE_TEST_EXISTS));

        file = g_strdup(tmp->str);
        g_string_free(tmp, TRUE);
    }

    /* configure download */
    webkit_download_set_allow_overwrite(download, FALSE);
    webkit_download_set_destination(download, file);
    g_free(file);

    return TRUE;
}

/**
 * Write text to the inpubox if this isn't focused.
 */
void vb_echo(Client *c, MessageType type, gboolean hide, const char *error, ...)
{
    char *buffer;
    va_list args;
    /* Don't write to input box in case this is focused, might be the user is
     * typing in it. */
    if (gtk_widget_is_focus(GTK_WIDGET(c->input))) {
        return;
    }

    va_start(args, error);
    buffer = g_strdup_vprintf(error, args);
    va_end(args);

    input_print(c, type, hide, buffer);
    g_free(buffer);
}

/**
 * Write text to the inpubox independent if this is focused or not.
 * Note that this could disturb the user during typing into inputbox.
 */
void vb_echo_force(Client *c, MessageType type, gboolean hide, const char *error, ...)
{
    char *buffer;
    va_list args;

    va_start(args, error);
    buffer = g_strdup_vprintf(error, args);
    va_end(args);

    input_print(c, type, hide, buffer);
    g_free(buffer);
}

/**
 * Enter into the new given mode and leave possible active current mode.
 */
void vb_enter(Client *c, char id)
{
    Mode *new = g_hash_table_lookup(vb.modes, GINT_TO_POINTER(id));

    g_return_if_fail(new != NULL);

    if (c->mode) {
        /* don't do anything if the mode isn't a new one */
        if (c->mode == new) {
            return;
        }

        /* if there is a active mode, leave this first */
        if (c->mode->leave) {
            c->mode->leave(c);
        }
    }

    /* reset the flags of the new entered mode */
    new->flags = 0;

    /* set the new mode so that it is available also in enter function */
    c->mode = new;
    /* call enter only if the new mode isn't the current mode */
    if (new->enter) {
        new->enter(c);
    }

#ifndef TESTLIB
    vb_statusbar_update(c);
#endif
}

/**
 * Set the prompt chars and switch to new mode.
 *
 * @id:           Mode id.
 * @prompt:       Prompt string to set as current prompt.
 * @print_prompt: Indicates if the new set prompt should be put into inputbox
 *                after switching the mode.
 */
void vb_enter_prompt(Client *c, char id, const char *prompt, gboolean print_prompt)
{
    /* set the prompt to be accessible in vb_enter */
    g_strlcpy(c->state.prompt, prompt, PROMPT_SIZE);

    vb_enter(c, id);

    if (print_prompt) {
        /* set it after the mode was entered so that the modes input change
         * event listener could grep the new prompt */
        vb_echo_force(c, MSG_NORMAL, FALSE, "%s", c->state.prompt);
    }
}

/**
 * Returns the client for given page id.
 */
Client *vb_get_client_for_page_id(guint64 pageid)
{
    Client *c;
    /* Search for the client with the same page id. */
    for (c = vb.clients; c && c->page_id != pageid; c = c->next);

    if (c) {
        return c;
    }
    return NULL;
}

/**
 * Retrieves the content of the command line.
 * Returned string must be freed with g_free.
 */
char *vb_input_get_text(Client *c)
{
    GtkTextIter start, end;

    gtk_text_buffer_get_bounds(c->buffer, &start, &end);
    return gtk_text_buffer_get_text(c->buffer, &start, &end, FALSE);
}

/**
 * Writes given text into the command line.
 */
void vb_input_set_text(Client *c, const char *text)
{
    gtk_text_buffer_set_text(c->buffer, text, -1);
    if (c->config.input_autohide) {
        gtk_widget_set_visible(GTK_WIDGET(c->input), *text != '\0');
    }
}

/**
 * Set the style of the inputbox according to current input type (normal or
 * error).
 */
void vb_input_update_style(Client *c)
{
    /* GTK4: Check if widget still exists before accessing it */
    if (!c || !c->input || !GTK_IS_WIDGET(c->input)) {
        return;
    }

    MessageType type = c->state.input_type;

    /* GTK4: Use gtk_widget_add_css_class/remove_css_class instead of style context */
    if (type == MSG_ERROR) {
        gtk_widget_add_css_class(c->input, "error");
    } else {
        gtk_widget_remove_css_class(c->input, "error");
    }
}

/**
 * Load the a uri given in Arg. This function handles also shortcuts and local
 * file paths.
 *
 * If arg.i = TARGET_CURRENT, the url is opened into the current webview.
 * TARGET_TAB opens the url in a new tab and TARGET_TAB_BG in a background
 * tab; without tab support both spawn a new browser instance instead.
 */
gboolean vb_load_uri(Client *c, const Arg *arg)
{
    char *uri = NULL, *rp, *path = NULL;
    struct stat st;

    if (arg->s) {
        path = g_strstrip(arg->s);
    }
    if (!path || !*path) {
        path = GET_CHAR(c, "home-page");
    }

    /* If path contains :// but no space we open it direct. This is required
     * to use :// also with shortcuts */
    if ((strstr(path, "://") && !strchr(path, ' ')) || !strncmp(path, "about:", 6)) {
        uri = g_strdup(path);
    } else if (stat(path, &st) == 0) {
        /* check if the path is a file path */
        rp  = realpath(path, NULL);
        uri = g_strconcat("file://", rp, NULL);
        free(rp);
    } else if (!is_plausible_uri(path)) {
        /* use a shortcut if path contains spaces or doesn't contain typical
         * tokens ('.', [:] for IPv6 addresses, 'localhost') */
        uri = shortcut_get_uri(c->config.shortcuts, path);
    }

    if (!uri) {
        uri = g_strconcat("http://", path, NULL);
    }

    if (arg->i == TARGET_CURRENT) {
        /* Load the uri into the browser instance. */
        webkit_web_view_load_uri(c->webview, uri);
        set_title(c, uri);
    } else if (arg->i == TARGET_TAB) {
#ifdef FEATURE_NO_TABS
        /* With no-tabs feature, spawn a new browser instance instead */
        spawn_new_instance(uri);
#else
        /* Open in a new tab */
        Client *newclient = vb_tab_new(c, uri, TRUE);
        if (newclient) {
            webkit_web_view_load_uri(newclient->webview, uri);
            set_title(newclient, uri);
        }
#endif
    } else if (arg->i == TARGET_TAB_BG) {
#ifdef FEATURE_NO_TABS
        /* With no-tabs feature, spawn a new browser instance instead */
        spawn_new_instance(uri);
#else
        /* Open in a new tab in the background (don't activate) */
        Client *newclient = vb_tab_new(c, uri, FALSE);
        if (newclient) {
            webkit_web_view_load_uri(newclient->webview, uri);
            set_title(newclient, uri);
        }
#endif
    }
    g_free(uri);

    return TRUE;
}

/**
 * Creates and add a new mode with given callback functions.
 */
void vb_mode_add(char id, ModeTransitionFunc enter, ModeTransitionFunc leave,
    ModeKeyFunc keypress, ModeInputChangedFunc input_changed)
{
    Mode *new = g_slice_new(Mode);
    new->id            = id;
    new->enter         = enter;
    new->leave         = leave;
    new->keypress      = keypress;
    new->input_changed = input_changed;
    new->flags         = 0;

    /* Initialize the hashmap if this was not done before */
    if (!vb.modes) {
        vb.modes = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, (GDestroyNotify)mode_free);
    }
    g_hash_table_insert(vb.modes, GINT_TO_POINTER(id), new);
}

VbResult vb_mode_handle_key(Client *c, int key)
{
    VbResult res;

    if (c->state.ctrlv) {
        c->state.processed_key = FALSE;
        c->state.ctrlv         = FALSE;

        return RESULT_COMPLETE;
    }
    if (c->mode->id != 'p' && key == CTRL('V')) {
        c->mode->flags |= FLAG_NOMAP;
        c->state.ctrlv  = TRUE;

        return RESULT_MORE;
    }

    if (c->mode && c->mode->keypress) {
#ifdef DEBUGDISABLED
        int flags = c->mode->flags;
        int id    = c->mode->id;
        res = c->mode->keypress(c, key);
        if (c->mode) {
            PRINT_DEBUG(
                "%c[%d]: %#.2x '%c' -> %c[%d]",
                id - ' ', flags, key, (key >= 0x20 && key <= 0x7e) ? key : ' ',
                c->mode->id - ' ', c->mode->flags
            );
        }
#else
        res = c->mode->keypress(c, key);
#endif
        return res;
    }
    return RESULT_ERROR;
}

/**
 * Change the label for the current mode in inputbox or on the left of
 * statusbar if inputbox is in autohide mode.
 */
void vb_modelabel_update(Client *c, const char *label)
{
    if (c->config.input_autohide) {
        /* if the inputbox is potentially not shown write mode into statusbar */
        gtk_label_set_text(GTK_LABEL(c->statusbar.mode), label);
    } else {
        vb_echo(c, MSG_NORMAL, FALSE, "%s", label);
    }
}

/**
 * Close the given client instances window.
 */
gboolean vb_quit(Client *c, gboolean force)
{
    /* if not forced quit - don't quit if there are still running downloads */
    if (!force && c->state.downloads) {
        vb_echo_force(c, MSG_ERROR, TRUE, "Can't quit: there are running downloads. Use :q! to force quit");
        return FALSE;
    }

    /* Don't run the quit synchronously, because this could lead to access of
     * no more existing widget where some command response is written. */
    g_idle_add((GSourceFunc)(force ? quit_force : quit), c);

    return TRUE;
}

/**
 * Close all client instances (all tabs).
 */
gboolean vb_quit_all(gboolean force)
{
    Client *c;
    GSList *clients_to_quit = NULL;

    /* First check if any client has running downloads (unless forced) */
    if (!force) {
        for (c = vb.clients; c; c = c->next) {
            if (c->state.downloads) {
                vb_echo_force(c, MSG_ERROR, TRUE,
                    "Can't quit: there are running downloads. Use :quita! to force quit");
                return FALSE;
            }
        }
    }

    /* Build a list of all clients to quit */
    for (c = vb.clients; c; c = c->next) {
        clients_to_quit = g_slist_prepend(clients_to_quit, c);
    }

    /* Schedule quit for each client */
    for (GSList *l = clients_to_quit; l; l = l->next) {
        g_idle_add((GSourceFunc)(force ? quit_force : quit), l->data);
    }

    g_slist_free(clients_to_quit);

    return TRUE;
}

/**
 * Adds content to a named register.
 */
void vb_register_add(Client *c, char buf, const char *value)
{
    char *mark;
    int idx;
    bool shouldAppend = false;

    if (!c->state.enable_register || !buf) {
        return;
    }

    /* check if its capital letter, if yes - append, don't overwrite */
    if(buf >= 'A' && buf <= 'Z') {
      shouldAppend = true;
      // 32 is the magic number - ASCII offset from start of uppercase
      // to lowercase letters
      buf = buf + 32;
    }

    /* make sure the mark is a valid mark char */
    if ((mark = strchr(REG_CHARS, buf))) {
        /* get the index of the mark char */
        idx = mark - REG_CHARS;

        if (shouldAppend && c->state.reg[idx]) {
            gchar *newcontents = g_strjoin("\n", c->state.reg[idx], value, NULL);
            OVERWRITE_STRING(c->state.reg[idx], newcontents);
            g_free(newcontents);
        } else {
            OVERWRITE_STRING(c->state.reg[idx], value);
        }
    }
}

/**
 * Lookup register entry by it's name.
 */
const char *vb_register_get(Client *c, char buf)
{
    char *mark;
    int idx;

    /* make sure the mark is a valid mark char */
    if ((mark = strchr(REG_CHARS, buf))) {
        /* get the index of the mark char */
        idx = mark - REG_CHARS;

        return c->state.reg[idx];
    }

    return NULL;
}

static void statusbar_update_downloads(Client *c, GString *status)
{
    GList *list;
    guint list_length, remaining_max = 0;
    gdouble progress, elapsed, total, remaining;
    WebKitDownload *download;

    g_assert(c);
    g_assert(status);

    if (c->state.downloads) {
        list_length = g_list_length(c->state.downloads);
        g_assert(list_length);

        /* get highest ETA value of all downloads based on each download's
         * current progress fraction and time elapsed */
        for (list = c->state.downloads; list != NULL; list = list->next) {
            download = (WebKitDownload *)list->data;
            g_assert(download);

            progress = webkit_download_get_estimated_progress(download);

            /* avoid dividing by zero */
            if (progress == 0.0) {
                continue;
            }

            elapsed = webkit_download_get_elapsed_time(download);
            total = (1.0 / progress) * elapsed;
            remaining = total - elapsed;

            remaining_max = MAX(remaining, remaining_max);
        }

        g_string_append_printf(status, " %d %s (ETA %us)",
                list_length, list_length == 1? "dnld" : "dnlds", remaining_max);
    }
}

void vb_statusbar_update(Client *c)
{
    GString *status;

    if (!gtk_widget_get_visible(GTK_WIDGET(c->statusbar.box))) {
        return;
    }

    status = g_string_new("");

    /* show the number of matches search results */
    if (c->state.search.active && c->state.search.matches) {
        if (c->state.search.matches == G_MAXUINT) {
            g_string_append_printf(status, " (>%d)", INCSEARCH_MATCHES_LIMIT);
        } else {
            g_string_append_printf(status, " (%d)", c->state.search.matches);
        }
    }

    /* show load status of page or the downloads */
    if (c->state.progress != 100) {
#ifdef FEATURE_WGET_PROGRESS_BAR
        char bar[PROGRESS_BAR_LEN + 1];
        int i, state;

        state = c->state.progress * PROGRESS_BAR_LEN / 100;
        for (i = 0; i < state; i++) {
            bar[i] = PROGRESS_BAR[0];
        }
        bar[i++] = PROGRESS_BAR[1];
        for (; i < PROGRESS_BAR_LEN; i++) {
            bar[i] = PROGRESS_BAR[2];
        }
        bar[i] = '\0';
        g_string_append_printf(status, " [%s]", bar);
#else
        g_string_append_printf(status, " [%i%%]", c->state.progress);
#endif
    }

    statusbar_update_downloads(c, status);

    /* These architectures have different kinds of issues with scroll
     * percentage, this is a somewhat clean fix that doesn't affect others.  */
#if defined(_ARCH_PPC64) || defined(_ARCH_PPC) | defined(_ARCH_ARM)
    /* force the scroll percent to be 16-bit */
    c->state.scroll_percent = *(guint16*)(&c->state.scroll_percent);
#endif

#ifdef STATUS_VARAIBLE_SHOW
    if (c->config.statusbar_show_settings) {
        g_string_append_printf(status, STATUS_VARAIBLE_SHOW);
    }
#endif

    /* show the scroll status */
    if (c->state.scroll_max == 0) {
        g_string_append(status, " All");
    } else if (c->state.scroll_percent == 0) {
        g_string_append(status, " Top");
    } else if (c->state.scroll_percent == 100) {
        g_string_append(status, " Bot");
    } else {
        g_string_append_printf(status, " %d%%", c->state.scroll_percent);
    }

    gtk_label_set_text(GTK_LABEL(c->statusbar.right), status->str);
    g_string_free(status, TRUE);
}

/**
 * Show the given url on the left of statusbar.
 */
void vb_statusbar_show_hover_url(Client *c, VbLinkType type, const char *uri)
{
    char *sanitized_uri,
         *msg;
    const char *type_label;

    /* No uri given - show the current URI. */
    if (!uri || !*uri) {
        update_urlbar(c);
        return;
    }

    switch (type) {
        case LINK_TYPE_LINK:
            type_label = "Link: ";
            break;
        case LINK_TYPE_IMAGE:
            type_label = "Image: ";
            break;
        default:
            return;
    }

    sanitized_uri = util_sanitize_uri(uri);
    msg           = g_strconcat(type_label, sanitized_uri, NULL);
    gtk_label_set_text(GTK_LABEL(c->statusbar.left), msg);
    g_free(msg);
    g_free(sanitized_uri);
}

/**
 * Destroys given client and removed it from client queue. If no client is
 * there in queue, quit the gtk main loop.
 */
__attribute__((used)) static void client_destroy(Client *c)
{
    Client *p;

    /* Check if client is valid before accessing its members */
    if (!c) {
        return;
    }

    /* Stop loading before destroying widgets */
    if (c->webview) {
        webkit_web_view_stop_loading(c->webview);
    }

    /* Write last URL into file for recreation.
     * The URL is only stored if the closed-max-items is not 0 and the file
     * exists. */
    if (c->state.uri && vb.config.closed_max && vb.files[FILES_CLOSED]) {
        util_file_prepend_line(vb.files[FILES_CLOSED], c->state.uri,
                vb.config.closed_max);
    }

    /* GTK4: Use gtk_window_destroy for windows - check if window still exists and isn't already being destroyed */
    if (c->window && GTK_IS_WINDOW(c->window)) {
        /* Disconnect destroy signal to prevent recursive call */
        g_signal_handlers_disconnect_by_func(c->window, G_CALLBACK(on_window_destroy), c);
        gtk_window_destroy(GTK_WINDOW(c->window));
        c->window = NULL;  /* Mark as destroyed */
    }

    /* Look for the client in the list, if we searched through the list and
     * didn't find it the client must be the first item. */
    for (p = vb.clients; p && p->next != c; p = p->next);
    if (p) {
        p->next = c->next;
    } else {
        vb.clients = c->next;
    }

    if (c->state.search.last_query) {
        g_free(c->state.search.last_query);
    }
    if (c->state.hit_test_result) {
        g_object_unref(c->state.hit_test_result);
    }
    if (c->state.uri) {
        g_free(c->state.uri);
    }
    if (c->state.title) {
        g_free(c->state.title);
    }

    completion_cleanup(c);
    map_cleanup(c);
    register_cleanup(c);
    setting_cleanup(c);
#ifdef FEATURE_AUTOCMD
    autocmd_cleanup(c);
#endif
    handler_free(c->handler);
    shortcut_free(c->config.shortcuts);

    g_slice_free(Client, c);

    /* if there are no clients - quit the main loop */
    if (!vb.clients && main_loop) {
        /* GTK4: Quit the actual main loop that's running */
        g_main_loop_quit(main_loop);
    }
}

/**
 * Creates a new client instance as a new tab.
 *
 * @webview:    Related webview or NULL if a client with an independent
 *              webview should be created.
 */
static Client *client_new(WebKitWebView *webview)
{
    /* Use the new tab-based client creation */
    return vb_tab_new(NULL, NULL, TRUE);
}

/**
 * Show a client - for tabs this is handled by vb_tab_new.
 * This function is kept for compatibility but doesn't do much now.
 */
static void client_show(WebKitWebView *webview, Client *c)
{
    /* For tabbed interface, the client is already shown when created via vb_tab_new */
    /* This function is called after client_new for the initial tab */
    (void)webview;
    (void)c;
}

/* NOTE: create_window is no longer used - tabs use the main_window.
 * Kept for potential future use or if someone wants to disable tabs. */
__attribute__((unused))
static GtkWidget *create_window(Client *c)
{
    GtkWidget *window;

    /* GTK4: gtk_window_new() no longer takes a type parameter */
    window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(window), PROJECT_UCFIRST);
    gtk_window_set_default_size(GTK_WINDOW(window), WIN_WIDTH, WIN_HEIGHT);
    if (!vb.no_maximize) {
        gtk_window_maximize(GTK_WINDOW(window));
    }

#ifdef GUI_WINDOW_BACKGROUND_COLOR
    {
        // force setting background color to prevent white flashes in dark mode
        GdkRGBA color;
        gdk_rgba_parse (&color, GUI_WINDOW_BACKGROUND_COLOR);

        GtkCssProvider *provider = gtk_css_provider_new();
        gchar *css = g_strdup_printf("window { background-color: %s; }", GUI_WINDOW_BACKGROUND_COLOR);
        /* GTK4: Use gtk_css_provider_load_from_string instead of deprecated load_from_data */
        gtk_css_provider_load_from_string(provider, css);
        /* GTK4: Add CSS provider to display */
        GdkDisplay *display = gtk_widget_get_display(window);
        gtk_style_context_add_provider_for_display(display,
            GTK_STYLE_PROVIDER(provider),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_free(css);
        g_object_unref(provider);
    }
#endif

    g_object_connect(
            G_OBJECT(window),
            "signal::destroy", G_CALLBACK(on_window_destroy), c,
            "signal::close-request", G_CALLBACK(on_window_delete_event), c,
            NULL);

    /* GTK4: Use event controller for keyboard input instead of key-press-event signal */
    GtkEventController *key_controller = gtk_event_controller_key_new();
    gtk_widget_add_controller(window, key_controller);
    g_signal_connect(key_controller, "key-pressed", G_CALLBACK(on_map_key_pressed), c);

    return window;
}

/**
 * Callback that clear the input box after a timeout if this was set on
 * input_print.
 */
static gboolean input_clear(Client *c)
{
    /* Clear the id before touching the input state: the source dispatching
     * right now is one-shot and will be destroyed by the main loop, so a
     * later g_source_remove() of it would emit "Source ID ... was not found
     * when attempting to remove it". */
    c->state.input_timer = 0;
    if (!gtk_widget_is_focus(GTK_WIDGET(c->input))) {
        return FALSE;
    }
    input_print(c, MSG_NORMAL, FALSE, "");

    return FALSE;
}

/**
 * Print a message to the input box.
 *
 * @type: Type of message normal or error
 * @hide: If TRUE the inputbox is cleared after a short timeout.
 * @message: The message to print.
 */
static void input_print(Client *c, MessageType type, gboolean hide,
        const char *message)
{
    /* apply input style only if the message type was changed */
    if (type != c->state.input_type) {
        c->state.input_type = type;
        vb_input_update_style(c);
    }

    vb_input_set_text(c, message);

    if (hide) {
        /* add timeout function */
        /* Replace a pending timeout, else its source id would be lost and the
         * source would outlive the client. */
        if (c->state.input_timer > 0) {
            g_source_remove(c->state.input_timer);
        }
        c->state.input_timer = g_timeout_add_seconds(MESSAGE_TIMEOUT, (GSourceFunc)input_clear, c);
    } else if (c->state.input_timer > 0) {
        /* If there is already a timeout function but the input box content is
         * changed - remove the timeout. Seems the user started another
         * command or typed into inputbox. */
        g_source_remove(c->state.input_timer);
        c->state.input_timer = 0;
    }
}

/**
 * Tests if a path is likely intended to be an URI (given that it's not a file
 * path or containing "://").
 */
static gboolean is_plausible_uri(const char *path)
{
    const char *i, *j;
    if (strchr(path, ' ')) {
        return FALSE;
    }
    if (strchr(path, '.')) {
        return TRUE;
    }
    if ((i = strstr(path, "localhost")) &&
        (i == path || i[-1] == '/' || i[-1] == '@') &&
        (i[9] == 0 || i[9]  == '/' || i[9] == ':')
    ) {
        return TRUE;
    }
    return (i = strchr(path, '[')) && (j = strchr(i, ':')) && strchr(j, ']');
}

/**
 * Handle key presses in the input box (GtkTextView).
 * This prevents default TAB behavior (focus navigation) so TAB can be used for completion.
 * Also handles hint mode key filtering to prevent characters from being inserted.
 */
static gboolean on_input_key_pressed(GtkEventControllerKey *controller, guint keyval,
        guint keycode, GdkModifierType state, gpointer user_data)
{
    /* Always get the current client - tabs may have switched */
    Client *c = vb_get_current_client();
    if (!c) {
        return FALSE;
    }

    /* Handle special keys when in ex mode and input has focus */
    if (c->mode->id == 'c' && gtk_widget_is_focus(c->input)) {
        /* Handle TAB and Shift+TAB for completion */
        if (keyval == GDK_KEY_Tab || keyval == GDK_KEY_KP_Tab || keyval == GDK_KEY_ISO_Left_Tab) {
            int key = (state & GDK_SHIFT_MASK) ? KEY_SHIFT_TAB : KEY_TAB;
            /* Process through ex_keypress handler */
            if (ex_keypress(c, key) == RESULT_COMPLETE) {
                /* Key was handled, prevent default behavior */
                return TRUE;
            }
        }
        /* Handle Enter/Return to execute command */
        else if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
            /* Process through ex_keypress handler */
            if (ex_keypress(c, KEY_CR) == RESULT_COMPLETE) {
                /* Key was handled, prevent default behavior (inserting newline) */
                return TRUE;
            }
        }
        /* Handle Up/Down arrows for history navigation */
        else if (keyval == GDK_KEY_Up || keyval == GDK_KEY_KP_Up) {
            /* Process through ex_keypress handler */
            if (ex_keypress(c, KEY_UP) == RESULT_COMPLETE) {
                /* Key was handled, prevent default behavior */
                return TRUE;
            }
        }
        else if (keyval == GDK_KEY_Down || keyval == GDK_KEY_KP_Down) {
            /* Process through ex_keypress handler */
            if (ex_keypress(c, KEY_DOWN) == RESULT_COMPLETE) {
                /* Key was handled, prevent default behavior */
                return TRUE;
            }
        }
        /* After <C-R> the next key names the register to insert. The text
         * view would insert that key as text before the window level key
         * controller sees it, so feed it to the ex mode here. FLAG_NOMAP is
         * set in command mode while waiting for a register name or after
         * <C-V>. */
        else if (c->mode->flags & FLAG_NOMAP) {
            guint32 uc = gdk_keyval_to_unicode(keyval);
            if (uc >= 0x20 && uc < 0x80 && !(state & GDK_CONTROL_MASK)) {
                guchar ch = (guchar)uc;
                gboolean handled;

                /* <C-V> also sets FLAG_NOMAP, but there the key must reach
                 * the text view to be inserted literally. The key handler
                 * signals this by clearing processed_key. */
                c->state.typed         = TRUE;
                c->state.processed_key = TRUE;
                map_handle_keys(c, &ch, 1, TRUE);
                handled = c->state.processed_key;
                c->state.typed = FALSE;

                return handled;
            }
        }
        /* In hint mode, intercept hint-key characters to prevent them from
         * being inserted into the buffer. This allows hint filtering by
         * number to work correctly. */
        else if (c->mode->flags & FLAG_HINTING) {
            guint32 uc = gdk_keyval_to_unicode(keyval);
            if (uc >= 0x20 && uc < 0x80) {
                /* Process printable ASCII through ex_keypress */
                if (ex_keypress(c, (int)uc) == RESULT_COMPLETE) {
                    return TRUE;
                }
            }
        }
    }

    /* Let other keys be handled normally */
    return FALSE;
}

/**
 * Reinitializes or clears the set page marks.
 */
static void marks_clear(Client *c)
{
    int i;

    /* init empty marks array */
    for (i = 0; i < MARK_SIZE; i++) {
        c->state.marks[i] = -1;
    }
}

/**
 * Free the memory of given mode. This is used as destroy function of the
 * modes hashmap.
 */
static void mode_free(Mode *mode)
{
    g_slice_free(Mode, mode);
}

/**
 * The ::changed signal is emitted when the content of a GtkTextBuffer has
 * changed. This call back function is connected to the input box' text buffer.
 */
static void on_textbuffer_changed(GtkTextBuffer *textbuffer, gpointer user_data)
{
    gchar *text;
    GtkTextIter start, end;
    Client *c = (Client *)user_data;

    g_assert(c);

    /* don't observe changes in completion mode */
    if (c->mode->flags & FLAG_COMPLETION) {
        return;
    }

    /* don't process changes not typed by the user */
    if (gtk_widget_is_focus(c->input) && c->mode && c->mode->input_changed) {

        gtk_text_buffer_get_bounds(textbuffer, &start, &end);
        text = gtk_text_buffer_get_text(textbuffer, &start, &end, FALSE);

        c->mode->input_changed(c, text);

        g_free(text);
    }
}

/**
 * Set the style of the statusbar.
 */
static void set_statusbar_style(Client *c, StatusType type)
{
    /* GTK4: Check if widget still exists before accessing it */
    if (!c || !c->statusbar.box || !GTK_IS_WIDGET(c->statusbar.box)) {
        return;
    }

    /* Do nothing if the new to set style is the same as the current. */
    if (type == c->state.status_type) {
        return;
    }

    /* GTK4: Use gtk_widget_add_css_class/remove_css_class instead of style context */
    if (type == STATUS_SSL_VALID) {
        gtk_widget_remove_css_class(GTK_WIDGET(c->statusbar.box), "unsecure");
        gtk_widget_add_css_class(GTK_WIDGET(c->statusbar.box), "secure");
    } else if (type == STATUS_SSL_INVALID) {
        gtk_widget_remove_css_class(GTK_WIDGET(c->statusbar.box), "secure");
        gtk_widget_add_css_class(GTK_WIDGET(c->statusbar.box), "unsecure");
    } else {
        gtk_widget_remove_css_class(GTK_WIDGET(c->statusbar.box), "secure");
        gtk_widget_remove_css_class(GTK_WIDGET(c->statusbar.box), "unsecure");
    }
    c->state.status_type = type;
}

/**
 * Update the window title of the main window.
 */
static void set_title(Client *c, const char *title)
{
    OVERWRITE_STRING(c->state.title, title);
    update_title(c);
    update_tab_label(c);
    g_setenv("VIMB_TITLE", title ? title : "", TRUE);
}

#ifdef FEATURE_NO_TABS
/**
 * Spawns a new browser instance for given uri.
 *
 * @uri:    URI used for the new instance.
 */
static void spawn_new_instance(const char *uri)
{
    guint i = 0;
    /* memory allocation */
    char **cmd = g_malloc_n(
        3                       /* basename + uri + ending NULL */
        + (vb.configfile ? 2 : 0)
        + (vb.incognito ? 1 : 0)
        + (vb.profile ? 2 : 0)
        + (vb.no_maximize ? 1 : 0)
        + g_slist_length(vb.cmdargs) * 2,
        sizeof(char *)
    );

    cmd[i++] = vb.argv0;

    if (vb.configfile) {
        cmd[i++] = "-c";
        cmd[i++] = vb.configfile;
    }
    if (vb.incognito) {
        cmd[i++] = "-i";
    }
    if (vb.profile) {
        cmd[i++] = "-p";
        cmd[i++] = vb.profile;
    }
    if (vb.no_maximize) {
        cmd[i++] = "--no-maximize";
    }
    for (GSList *l = vb.cmdargs; l; l = l->next) {
        cmd[i++] = "-C";
        cmd[i++] = l->data;
    }
    cmd[i++] = (char*)uri;
    cmd[i++] = NULL;

    /* spawn a new browser instance */
    g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);

    /* free commandline */
    g_free(cmd);
}
#endif

/**
 * Callback for the network session download-started signal (WebKitGTK 6.0).
 * Signal moved from WebKitWebContext to WebKitNetworkSession.
 * Note: Client parameter is NULL since signal is connected at session level.
 * We need to find the appropriate client for this download.
 */
static void on_webctx_download_started(WebKitNetworkSession *session,
        WebKitDownload *download, gpointer user_data)
{
    Client *c;
    const char *uri;
    WebKitWebView *webview;

    /* WebKitGTK 6.0: Get the webview that initiated this download */
    webview = webkit_download_get_web_view(download);

    /* Find the client that owns this webview */
    c = vb.clients;
    if (webview) {
        /* Search for the client with this webview */
        for (c = vb.clients; c; c = c->next) {
            if (c->webview == webview) {
                break;
            }
        }
    }

    /* Fallback to first client if webview not found or download has no webview */
    if (!c) {
        c = vb.clients;
    }

    if (!c) {
        return;  /* No clients available */
    }

    uri = webkit_uri_request_get_uri(webkit_download_get_request(download));

#ifdef FEATURE_AUTOCMD
    autocmd_run(c, AU_DOWNLOAD_STARTED, uri, NULL);
#endif

    if (GET_BOOL(c, "download-use-external")) {
        g_signal_connect(download, "notify::response", G_CALLBACK(on_webdownload_response_received), c);
    } else {
        g_signal_connect(download, "decide-destination", G_CALLBACK(on_webdownload_decide_destination), c);
        g_signal_connect(download, "failed", G_CALLBACK(on_webdownload_failed), c);
        g_signal_connect(download, "finished", G_CALLBACK(on_webdownload_finished), c);
        g_signal_connect(download, "received-data", G_CALLBACK(on_webdownload_received_data), c);

        c->state.downloads = g_list_append(c->state.downloads, download);

        /* to reflect the correct download count */
        vb_statusbar_update(c);
    }
}

/**
 * WebKitGTK 6.0: initialize-web-extensions signal was removed.
 * Web process extensions are now initialized automatically when the directory
 * and initialization data are set via webkit_web_context_set_web_process_extensions_*.
 * This callback is no longer used - initialization is done directly in vimb_setup().
 */
#if 0
static void on_webctx_init_web_extension(WebKitWebContext *webctx, gpointer data)
{
    const char *name;
    GVariant *vdata;

#if (CHECK_WEBEXTENSION_ON_STARTUP)
    char *extension = g_build_filename(EXTENSIONDIR,  "webext_main.so", NULL);
    if (!g_file_test(extension, G_FILE_TEST_IS_REGULAR)) {
        g_error("Cannot access web extension %s", extension);
    }
    g_free(extension);
#endif

    name  = ext_proxy_init();
    vdata = g_variant_new("(ms)", name);
    webkit_web_context_set_web_process_extensions_initialization_user_data(webctx, vdata);
    webkit_web_context_set_web_process_extensions_directory(webctx, EXTENSIONDIR);
}
#endif

/**
 * Callback for the webkit download decide destination signal.
 * This signal is emitted after response is received to decide a destination
 * URI for the download.
 */
static gboolean on_webdownload_decide_destination(WebKitDownload *download,
        gchar *suggested_filename, Client *c)
{
    const gchar *destination = webkit_download_get_destination(download);

    if (destination) {
        webkit_download_set_allow_overwrite(download, FALSE);
        /* By some reason save command doesn't work without next line */
        webkit_download_set_destination(download, destination);
        return TRUE;
    }

    return vb_download_set_destination(c, download, suggested_filename, NULL);
}

static void on_webdownload_response_received(WebKitDownload *download,
        GParamSpec *ps, Client *c)
{
    spawn_download_command(c, webkit_download_get_response(download));
    webkit_download_cancel(download);
}

/**
 * Build the argv for the download command from the already split command. The
 * URI is remote controlled, so it must never become part of a string that gets
 * parsed as command line. For a "sh -c <script>" call each "%s" in the script
 * is replaced by "$1" and the URI is passed as positional parameter $1, so the
 * shell never parses it. Else "%s" is replaced in each argument directly.
 * The placeholder must not be quoted in a script.
 */
static char **download_command_build_argv(char **argv, int argc, const char *uri)
{
    static const char *shells[] = {"sh", "bash", "dash", "zsh", "ksh", NULL};
    gboolean is_script = FALSE;
    GPtrArray *out = g_ptr_array_new();
    const char *repl = uri;
    int i;

    if (argc >= 3 && strcmp(argv[1], "-c") == 0) {
        char *name = g_path_get_basename(argv[0]);

        for (i = 0; shells[i]; i++) {
            if (strcmp(name, shells[i]) == 0) {
                is_script = TRUE;
                break;
            }
        }
        g_free(name);
    }
    if (is_script) {
        repl = "\"$1\"";
    }

    for (i = 0; i < argc; i++) {
        /* in a script only the script (argv[2]) holds the placeholder */
        if ((!is_script || i == 2) && strstr(argv[i], "%s")) {
            char **parts = g_strsplit(argv[i], "%s", -1);

            g_ptr_array_add(out, g_strjoinv(repl, parts));
            g_strfreev(parts);
        } else {
            g_ptr_array_add(out, g_strdup(argv[i]));
        }
    }
    if (is_script) {
        /* sh -c script [$0 ...]: add $0 if missing, insert the URI as $1 */
        if (argc == 3) {
            g_ptr_array_add(out, g_strdup(argv[0]));
            g_ptr_array_add(out, g_strdup(uri));
        } else {
            g_ptr_array_insert(out, 4, g_strdup(uri));
        }
    }
    g_ptr_array_add(out, NULL);

    return (char**)g_ptr_array_free(out, FALSE);
}

static void spawn_download_command(Client *c, WebKitURIResponse *response)
{
    const char *uri;
    char **parsed, **argv, **envp;
    int argc;
    GError *error = NULL;

    if (!g_shell_parse_argv(GET_CHAR(c, "download-command"), &argc, &parsed, &error)) {
        g_warning("Could not parse download-command '%s': %s",
                GET_CHAR(c, "download-command"),
                error->message);
        g_error_free(error);
        return;
    }

    uri = webkit_uri_response_get_uri(response);
    argv = download_command_build_argv(parsed, argc, uri ? uri : "");
    g_strfreev(parsed);

    envp = g_get_environ();
    envp = g_environ_setenv(envp, "VIMB_DOWNLOAD_PATH",
            GET_CHAR(c, "download-path"), TRUE);

    if (g_spawn_async(NULL, argv, envp, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &error)) {
        vb_echo(c, MSG_NORMAL, FALSE, "Download started");
    } else {
        vb_echo(c, MSG_ERROR, TRUE, "Could not start download");
        g_warning("%s", error->message);
        g_clear_error(&error);
    }
    g_strfreev(envp);
    g_strfreev(argv);
}

/**
 * Callback for the webkit download failed signal.
 * This signal is emitted when an error occurs during the download operation.
 */
static void on_webdownload_failed(WebKitDownload *download,
               GError *error, Client *c)
{
    gchar *destination = NULL, *filename = NULL, *basename = NULL;

    g_assert(download);
    g_assert(error);
    g_assert(c);

#ifdef FEATURE_AUTOCMD
    const char *uri = webkit_uri_request_get_uri(webkit_download_get_request(download));
    autocmd_run(c, AU_DOWNLOAD_FAILED, uri, NULL);
#endif

    /* get the failed download's destination uri */
    g_object_get(download, "destination", &destination, NULL);
    /* destination is NULL if the download failed before one was assigned */

    /* filename from uri */
    if (destination) {
        filename = g_filename_from_uri(destination, NULL, NULL);
        g_free(destination);
    }

    /* basename from filename */
    if (filename) {
        basename = g_path_get_basename(filename);
        g_free(filename);
    }

    /* report the error to the user */
    if (basename) {
        vb_echo(c, MSG_ERROR, FALSE, "Download of %s failed (%s)", basename, error->message);
        g_free(basename);
    }
}

/**
 * Callback for the webkit download finished signal.
 * This signal is emitted when download finishes successfully or due to an
 * error. In case of errors “failed” signal is emitted before this one.
 */
static void on_webdownload_finished(WebKitDownload *download, Client *c)
{
    gchar *destination = NULL, *filename = NULL, *basename = NULL;

    g_assert(download);
    g_assert(c);

#ifdef FEATURE_AUTOCMD
    const char *uri = webkit_uri_request_get_uri(webkit_download_get_request(download));
    autocmd_run(c, AU_DOWNLOAD_FINISHED, uri, NULL);
#endif

    c->state.downloads = g_list_remove(c->state.downloads, download);

    /* to reflect the correct download count */
    vb_statusbar_update(c);

    /* get the finished downloads destination uri */
    g_object_get(download, "destination", &destination, NULL);
    /* destination is NULL if the download ended before one was assigned */

    /* filename from uri */
    if (destination) {
        filename = g_filename_from_uri(destination, NULL, NULL);
        g_free(destination);
    }

    if (filename) {
        /* basename from filename */
        basename = g_path_get_basename(filename);

        if (basename) {
            /* Only report to the user if the downloaded file exists, so the
             * download was successful. Otherwise, this is a failed download
             * finished signal and it was reported to the user in
             * on_webdownload_failed() already. */
            if (g_file_test(filename, G_FILE_TEST_EXISTS)) {
                vb_echo(c, MSG_NORMAL, FALSE, "Download of %s finished", basename);
            }

            g_free(basename);
        }

        g_free(filename);
    }
}

/**
 * Callback for the webkit download received-data signal.
 * This signal is emitted after response is received, every time new data has
 * been written to the destination. It's useful to know the progress of the
 * download operation.
 */
static void on_webdownload_received_data(WebKitDownload *download,
        guint64 data_length, Client *c)
{
    /* rate limit statusbar updates */
    static gint64 statusbar_update_next = 0;

    if (g_get_monotonic_time() > statusbar_update_next) {
        statusbar_update_next = g_get_monotonic_time() + 1000000; /* 1 second */

        vb_statusbar_update(c);
    }
}

/**
 * Callback for the webview close signal.
 */
static void on_webview_close(WebKitWebView *webview, Client *c)
{
    /* Close the tab instead of destroying window */
    vb_tab_close(c);
}

/**
 * Callback for the webview create signal.
 * This creates a new client - with it's own window with a related webview.
 */
static WebKitWebView *on_webview_create(WebKitWebView *webview,
        WebKitNavigationAction *navact, Client *c)
{
    WebKitURIRequest *req;
    if (c->config.prevent_newwindow) {
        req = webkit_navigation_action_get_request(navact);
        vb_load_uri(c, &(Arg){TARGET_CURRENT, (char*)webkit_uri_request_get_uri(req)});

        return NULL;
    }

#ifdef FEATURE_NO_TABS
    req = webkit_navigation_action_get_request(navact);
    spawn_new_instance(webkit_uri_request_get_uri(req));

    return NULL;
#else
    Client *new = vb_tab_new(c, NULL, TRUE);

    return new ? new->webview : NULL;
#endif
}

/**
 * Callback for the webview decide-policy signal.
 * Checks the reasons for some navigation actions and decides if the action is
 * allowed, or should go into a new instance of vimb.
 */
static gboolean on_webview_decide_policy(WebKitWebView *webview,
        WebKitPolicyDecision *dec, WebKitPolicyDecisionType type, Client *c)
{
    switch (type) {
        case WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION:
            decide_navigation_action(c, dec);
            break;

        case WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION:
            decide_new_window_action(c, dec);
            break;

        case WEBKIT_POLICY_DECISION_TYPE_RESPONSE:
            decide_response(c, dec);
            break;

        default:
            webkit_policy_decision_ignore(dec);
            break;
    }

    return TRUE;
}

static void decide_navigation_action(Client *c, WebKitPolicyDecision *dec)
{
    guint button, mod;
    WebKitNavigationAction *a;
    WebKitURIRequest *req;
    const char *uri;

    a   = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(dec));
    req = webkit_navigation_action_get_request(a);
    uri = webkit_uri_request_get_uri(req);

    /* Try to handle with specific protocol handler. */
    if (handler_handle_uri(c->handler, uri)) {
        webkit_policy_decision_ignore(dec);
        return;
    }

    button = webkit_navigation_action_get_mouse_button(a);
    mod    = webkit_navigation_action_get_modifiers(a);

    /* Open in new tab if the open_in_new_tab state is set (from ;t hinting) */
    if (c->state.open_in_new_tab) {
        gboolean bg = c->state.open_in_background;
        /* Only clear the flags after the first use when NOT in g-mode
         * (extended) hinting. In g-mode the hinting session continues after a
         * fire, and every further hinted element must also open in a
         * (background) tab. Clearing the flags here would make later fires
         * navigate the current page instead. */
        if (!hints_is_gmode()) {
            /* Clear the flags after the first use. */
            c->state.open_in_new_tab = FALSE;
            c->state.open_in_background = FALSE;
        }

        webkit_policy_decision_ignore(dec);
        /* Open in a new tab (background if open_in_background is set, e.g. g; hinting) */
        if (bg) {
            vb_load_uri(c, &(Arg){TARGET_TAB_BG, (char *)uri});
        } else {
            vb_load_uri(c, &(Arg){TARGET_TAB, (char *)uri});
        }
    }
    /* Open in a new tab, or the current tab with prevent-newwindow set, when
     * the navigation was triggered by CTRL-LeftMouse or MiddleMouse. */
    else if (webkit_navigation_action_get_navigation_type(a) == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED
            && (button == 2 || (button == 1 && mod & GDK_CONTROL_MASK))) {
        webkit_policy_decision_ignore(dec);
        if (c->config.prevent_newwindow) {
            vb_load_uri(c, &(Arg){TARGET_CURRENT, (char *)uri});
        } else {
            vb_load_uri(c, &(Arg){TARGET_TAB, (char *)uri});
        }
    } else {
#ifdef FEATURE_QUEUE
        /* Push link target to queue on Shift-LeftMouse. */
        if (webkit_navigation_action_get_navigation_type(a) == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED
                && button == 1
                && mod & GDK_SHIFT_MASK
                && strcmp(uri, "about:blank")) {
            command_queue(c, &((Arg){.i = COMMAND_QUEUE_PUSH, .s = (char *)uri}));
            webkit_policy_decision_ignore(dec);
            return;
        }
#endif
#ifdef FEATURE_AUTOCMD
        if (strcmp(uri, "about:blank")) {
            autocmd_run(c, AU_LOAD_STARTING, uri, NULL);
        }
#endif
        webkit_policy_decision_use(dec);
    }
}

static void decide_new_window_action(Client *c, WebKitPolicyDecision *dec)
{
    WebKitNavigationAction *a;
    WebKitURIRequest *req;

    a = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(dec));

    switch (webkit_navigation_action_get_navigation_type(a)) {
        case WEBKIT_NAVIGATION_TYPE_LINK_CLICKED:   /* fallthrough */
        case WEBKIT_NAVIGATION_TYPE_FORM_SUBMITTED: /* fallthrough */
        case WEBKIT_NAVIGATION_TYPE_BACK_FORWARD:   /* fallthrough */
        case WEBKIT_NAVIGATION_TYPE_RELOAD:         /* fallthrough */
        case WEBKIT_NAVIGATION_TYPE_FORM_RESUBMITTED:
            /* This is triggered on link click for links with target="_blank".
             * Open the page in a new tab, or the current tab when
             * prevent-newwindow is set. Ignore the new window action if this
             * was started without user gesture. */
            if (webkit_navigation_action_is_user_gesture(a)) {
                req = webkit_navigation_action_get_request(a);
                if (c->config.prevent_newwindow) {
                    /* Load the uri into the browser instance. */
                    vb_load_uri(c, &(Arg){TARGET_CURRENT, (char*)webkit_uri_request_get_uri(req)});
                } else {
                    vb_load_uri(c, &(Arg){TARGET_TAB, (char*)webkit_uri_request_get_uri(req)});
                }
            }
            break;

        case WEBKIT_NAVIGATION_TYPE_OTHER: /* fallthrough */
        default:
            break;
    }
    webkit_policy_decision_ignore(dec);
}

static void decide_response(Client *c, WebKitPolicyDecision *dec)
{
    guint status;
    WebKitURIResponse *res;

    res    = webkit_response_policy_decision_get_response(WEBKIT_RESPONSE_POLICY_DECISION(dec));
    status = webkit_uri_response_get_status_code(res);

    if (webkit_response_policy_decision_is_mime_type_supported(WEBKIT_RESPONSE_POLICY_DECISION(dec))) {
        webkit_policy_decision_use(dec);
    } else if (SOUP_STATUS_IS_SUCCESSFUL(status) || status == SOUP_STATUS_NONE) {
        webkit_policy_decision_download(dec);
    } else {
        webkit_policy_decision_ignore(dec);
    }
}

static void on_webview_load_changed(WebKitWebView *webview,
        WebKitLoadEvent event, Client *c)
{
    GTlsCertificateFlags tlsflags;
    const char *raw_uri;
    char *uri = NULL;

    raw_uri = webkit_web_view_get_uri(webview);
    if (raw_uri) {
        uri = util_sanitize_uri(raw_uri);
    }

    switch (event) {
        case WEBKIT_LOAD_STARTED:
#ifdef FEATURE_AUTOCMD
            autocmd_run(c, AU_LOAD_STARTED, raw_uri, NULL);
#endif
            /* update load progress in statusbar */
            c->state.progress = 0;
            vb_statusbar_update(c);
            if (uri) {
                set_title(c, uri);
            }
            /* Clear hinting before the new page is loaded, unless this is a
             * g-mode (extended) hint fire redirected to a background tab.
             * Without this, vimb would still be in hinting mode after hinting
             * was started and a link was clicked by mouse. Also leave input
             * mode — hitting Enter in a search-engine input box would leave
             * input mode set on the results page. In g-mode hinting, the hint
             * fires and redirects to a background tab, but we must keep the
             * hinting session so further elements can be selected. */
            if ((c->mode->flags & FLAG_HINTING && !hints_is_gmode())
                    || c->mode->id == 'i') {
                vb_enter(c, 'n');
            }
            break;

        case WEBKIT_LOAD_REDIRECTED:
            break;

        case WEBKIT_LOAD_COMMITTED:
            /* In case of HTTP authentication request we ignore the focus
             * changes so that the input mode can be set for the
             * authentication request. If the authentication dialog is filled
             * or aborted the load will be committed. So this seems to be the
             * right place to remove the flag. */
            c->mode->flags &= ~FLAG_IGNORE_FOCUS;
#ifdef FEATURE_AUTOCMD
            autocmd_run(c, AU_LOAD_COMMITTED, raw_uri, NULL);
#endif
            /* save the current URI in register % */
            vb_register_add(c, '%', uri);
            /* check if tls is on and the page is trusted */
            if (uri && g_str_has_prefix(uri, "https://")) {
                if (webkit_web_view_get_tls_info(webview, NULL, &tlsflags) && tlsflags) {
                    set_statusbar_style(c, STATUS_SSL_INVALID);
                } else {
                    set_statusbar_style(c, STATUS_SSL_VALID);
                }
            } else {
                set_statusbar_style(c, STATUS_NORMAL);
            }

            /* clear possible set marks */
            marks_clear(c);

            /* Unset possible last search. Use commit==TRUE to clear inputbox
             * in case a link was fired from highlighted link. */
            command_search(c, &(Arg){0, NULL}, TRUE);

            break;

        case WEBKIT_LOAD_FINISHED:
#ifdef FEATURE_AUTOCMD
            autocmd_run(c, AU_LOAD_FINISHED, raw_uri, NULL);
#endif
            c->state.progress = 100;
            if (uri
                && regexec(&c->config.histignore_preg, uri, 0, NULL, 0)
#ifdef FEATURE_HISTORY_WITHOUT_HOME_PAGE
                && strcmp(uri, GET_CHAR(c, "home-page"))
#endif
            ) {
                history_add(c, HISTORY_URL, uri, webkit_web_view_get_title(webview));
            }
            break;
    }

    if (uri) {
        g_free(uri);
    }
}

/**
 * Callback for the webview mouse-target-changed signal.
 * This is used to print the uri too statusbar if the user hovers over links
 * or images.
 */
static void on_webview_mouse_target_changed(WebKitWebView *webview,
        WebKitHitTestResult *result, guint modifiers, Client *c)
{
    /* Save the hitTestResult to have this later available for events that
     * don't support this. */
    if (c->state.hit_test_result) {
        g_object_unref(c->state.hit_test_result);
    }
    c->state.hit_test_result = g_object_ref(result);

    if (webkit_hit_test_result_context_is_link(result)) {
        vb_statusbar_show_hover_url(c, LINK_TYPE_LINK,
                webkit_hit_test_result_get_link_uri(result));
    } else if (webkit_hit_test_result_context_is_image(result)) {
        vb_statusbar_show_hover_url(c, LINK_TYPE_LINK,
                webkit_hit_test_result_get_image_uri(result));
    } else {
        /* No link under cursor - show the current URI. */
        vb_statusbar_show_hover_url(c, LINK_TYPE_NONE, NULL);
    }
}

/**
 * Called on webviews notify::estimated-load-progress event. This writes the
 * esitamted load progress in percent in a variable and updates the statusbar
 * to make the changes visible.
 */
static void on_webview_notify_estimated_load_progress(WebKitWebView *webview,
        GParamSpec *spec, Client *c)
{
    c->state.progress = webkit_web_view_get_estimated_load_progress(webview) * 100;
    vb_statusbar_update(c);
    update_title(c);
}

/**
 * Callback for the webview notify::title signal.
 * Changes the window title according to the title of the current page.
 */
static void on_webview_notify_title(WebKitWebView *webview, GParamSpec *pspec, Client *c)
{
    const char *title = webkit_web_view_get_title(webview);

    if (title && *title) {
        set_title(c, title);
    }
}

/**
 * Callback for the webview notify::uri signal.
 * Changes the current uri shown on left of statusbar.
 */
static void on_webview_notify_uri(WebKitWebView *webview, GParamSpec *pspec, Client *c)
{
    if (c->state.uri) {
        g_free(c->state.uri);
    }

    c->state.uri = util_sanitize_uri(webkit_web_view_get_uri(c->webview));

    update_urlbar(c);
    g_setenv("VIMB_URI", c->state.uri ? c->state.uri : "", TRUE);
}

/**
 * Callback for the webview ready-to-show signal.
 * Show the webview only if it's ready to be shown.
 */
static void on_webview_ready_to_show(WebKitWebView *webview, Client *c)
{
    client_show(webview, c);
}

/**
 * Callback for the webview web-process-terminated signal (WebKitGTK 6.0).
 * Replaces web-process-crashed signal - now provides termination reason.
 */
static void on_webview_web_process_terminated(WebKitWebView *webview,
        WebKitWebProcessTerminationReason reason, Client *c)
{
    const char *reason_str;
    switch (reason) {
        case WEBKIT_WEB_PROCESS_CRASHED:
            reason_str = "crashed";
            break;
        case WEBKIT_WEB_PROCESS_EXCEEDED_MEMORY_LIMIT:
            reason_str = "exceeded memory limit";
            break;
        case WEBKIT_WEB_PROCESS_TERMINATED_BY_API:
            reason_str = "terminated by API";
            break;
        default:
            reason_str = "terminated";
            break;
    }
    vb_echo(c, MSG_ERROR, FALSE, "Webview %s on %s", reason_str,
            webkit_web_view_get_uri(webview));
}

/**
 * Callback in case HTTP authentication is requested by the server.
 */
static gboolean on_webview_authenticate(WebKitWebView *webview,
        WebKitAuthenticationRequest *request, Client *c)
{
    /* Don't change the mode if we are in pass through mode. */
    if (c->mode->id == 'n') {
        vb_enter(c, 'i');
        /* Make sure we do not switch back to normal mode in case a previous
         * page is open and looses the focus. */
        c->mode->flags |= FLAG_IGNORE_FOCUS;
    }
    return FALSE;
}

/**
 * Callback in case JS calls element.webkitRequestFullScreen.
 */
static gboolean on_webview_enter_fullscreen(WebKitWebView *webview, Client *c)
{
    c->state.is_fullscreen = TRUE;
    /* GTK4: Use gtk_widget_set_visible instead of deprecated gtk_widget_hide */
    gtk_widget_set_visible(GTK_WIDGET(c->statusbar.box), FALSE);
    gtk_widget_set_visible(GTK_WIDGET(c->input), FALSE);
    return FALSE;
}

/**
 * Callback to restore the window state after entering fullscreen.
 */
static gboolean on_webview_leave_fullscreen(WebKitWebView *webview, Client *c)
{
    c->state.is_fullscreen = FALSE;
    /* GTK4: Use gtk_widget_set_visible instead of gtk_widget_show */
    gtk_widget_set_visible(GTK_WIDGET(c->statusbar.box), TRUE);
    gtk_widget_set_visible(GTK_WIDGET(c->input), TRUE);
    return FALSE;
}

/**
 * Callback for window ::close-request signal (GTK4) which is emitted if a user
 * requests that a toplevel window is closed. Returns TRUE to prevent closing,
 * FALSE to allow closing.
 */
static gboolean on_window_delete_event(GtkWidget *window, Client *c)
{
    /* if vb_quit fails, do not propagate event further, keep window open */
    return !vb_quit(c, FALSE);
}

/**
 * Callback for the window destroy signal.
 * Destroys the client that is associated to the window.
 */
static void on_window_destroy(GtkWidget *window, Client *c)
{
    /* GTK4: Window is being destroyed, mark it as NULL to prevent further access */
    if (c && c->window == window) {
        c->window = NULL;  /* Mark as destroyed to prevent further access */
    }
    /* Don't call gtk_window_destroy here - window is already being destroyed */
    /* Just clean up the client data */
    if (c) {
        Client *p;

        /* Remove from client list */
        for (p = vb.clients; p && p->next != c; p = p->next);
        if (p) {
            p->next = c->next;
        } else {
            vb.clients = c->next;
        }

        /* Clean up client resources */
        if (c->state.search.last_query) {
            g_free(c->state.search.last_query);
        }
        if (c->state.hit_test_result) {
            g_object_unref(c->state.hit_test_result);
        }
        if (c->state.uri) {
            g_free(c->state.uri);
        }
        if (c->state.title) {
            g_free(c->state.title);
        }

        completion_cleanup(c);
        map_cleanup(c);
        register_cleanup(c);
        setting_cleanup(c);
#ifdef FEATURE_AUTOCMD
        autocmd_cleanup(c);
#endif
        handler_free(c->handler);
        shortcut_free(c->config.shortcuts);

        g_slice_free(Client, c);

        /* if there are no clients - quit the main loop */
        if (!vb.clients && main_loop) {
            g_main_loop_quit(main_loop);
        }
    }
}

/**
 * Callback for to quit given client as idle event source.
 */
static gboolean quit(Client *c)
{
    /* Check if client is still valid */
    if (!c) {
        return FALSE;
    }

    /* Close the tab */
    tab_close(c, FALSE);

    /* Remove this from the list of event sources. */
    return FALSE;
}

/**
 * Callback to quit given client as idle event source, even if there are
 * running downloads.
 */
static gboolean quit_force(Client *c)
{
    tab_close(c, TRUE);

    return FALSE;
}

/**
 * Read string from stdin and pass it to webkit for html interpretation.
 */
static void read_from_stdin(Client *c)
{
    GIOChannel *ch;
    gchar *buf = NULL;
    GError *err = NULL;
    gsize len = 0;

    g_assert(c);

    ch = g_io_channel_unix_new(fileno(stdin));
    g_io_channel_read_to_end(ch, &buf, &len, &err);
    g_io_channel_unref(ch);

    if (err) {
        g_warning("Error loading from stdin: %s", err->message);
        g_error_free(err);
    } else {
        webkit_web_view_load_html(c->webview, buf, NULL);
    }
    g_free(buf);
}

/**
 * Free the register contents memory.
 */
static void register_cleanup(Client *c)
{
    int i;
    for (i = 0; i < REG_SIZE; i++) {
        if (c->state.reg[i]) {
            g_free(c->state.reg[i]);
        }
    }
}

static void update_title(Client *c)
{
    /* Only update main window title for the current tab */
    if (!c || !vb.main_window || !GTK_IS_WINDOW(vb.main_window)) {
        return;
    }

    /* Only update if this is the current tab */
    Client *current = vb_get_current_client();
    if (c != current) {
        return;
    }

#ifdef FEATURE_TITLE_PROGRESS
    /* Show load status of page or the downloads. */
    if (c->state.progress != 100) {
        char *title = g_strdup_printf(
                "[%i%%] %s",
                c->state.progress,
                c->state.title ? c->state.title : "");
        gtk_window_set_title(GTK_WINDOW(vb.main_window), title);
        g_free(title);

        return;
    }
#endif
    if (c->state.title) {
        gtk_window_set_title(GTK_WINDOW(vb.main_window), c->state.title);
    }
}

/**
 * Update the contents of the url bar on the left of the statu bar according
 * to current opened url and position in back forward history.
 */
static void update_urlbar(Client *c)
{
    GString *str;
    gboolean back, fwd;

    /* GTK4: Check if widgets still exist before accessing them */
    if (!c || !c->webview || !c->statusbar.left) {
        return;
    }

    str = g_string_new("");
    /* show profile name */
    if (vb.profile) {
        g_string_append_printf(str, "[%s] ", vb.profile);
    }

    g_string_append_printf(str, "%s", c->state.uri);

    /* show history indicator only if there is something to show */
    back = webkit_web_view_can_go_back(c->webview);
    fwd  = webkit_web_view_can_go_forward(c->webview);
    if (back || fwd) {
        g_string_append_printf(str, " [%s]", back ? (fwd ? "-+" : "-") : "+");
    }

    gtk_label_set_text(GTK_LABEL(c->statusbar.left), str->str);
    g_string_free(str, TRUE);
}

#ifdef FREE_ON_QUIT
/**
 * Free memory of the whole application.
 */
static void vimb_cleanup(void)
{
    int i;

    while (vb.clients) {
        client_destroy(vb.clients);
    }

    /* free memory of other components */
    util_cleanup();

    for (i = 0; i < STORAGE_LAST; i++) {
        file_storage_free(vb.storage[i]);
    }
    for (i = 0; i < FILES_LAST; i++) {
        if (vb.files[i]) {
            g_free(vb.files[i]);
        }
    }
    g_free(vb.profile);

    /* WebKitGTK 6.0: D-Bus proxy management removed */

    g_slist_free_full(vb.cmdargs, g_free);
    g_clear_object(&vb.webcontext);
}
#endif

/**
 * Setup resources used on application scope.
 */
static void vimb_setup(void)
{
    char *path, *dataPath;

    /* Prepare files in XDG_CONFIG_HOME */
    path = util_get_config_dir();

    if (vb.configfile) {
        char *rp = realpath(vb.configfile, NULL);
        vb.files[FILES_CONFIG] = g_strdup(rp);
        free(rp);
    } else {
        vb.files[FILES_CONFIG] = g_build_filename(path, "config", NULL);
    }
    vb.files[FILES_SCRIPT]     = g_build_filename(path, "scripts.js", NULL);
    vb.files[FILES_USER_STYLE] = g_build_filename(path, "style.css", NULL);
    g_free(path);

    /* Prepare files in XDG_DATA_HOME */
    dataPath = util_get_data_dir();
    if (!vb.incognito) {
        vb.files[FILES_CLOSED] = g_build_filename(dataPath, "closed", NULL);
        vb.files[FILES_COOKIE] = g_build_filename(dataPath, "cookies.db", NULL);
    }
    vb.files[FILES_BOOKMARK]   = g_build_filename(dataPath, "bookmark", NULL);
    vb.files[FILES_QUEUE]      = g_build_filename(dataPath, "queue", NULL);

    vb.storage[STORAGE_HISTORY]  = file_storage_new(dataPath, "history", vb.incognito);
    vb.storage[STORAGE_COMMAND]  = file_storage_new(dataPath, "command", vb.incognito);
    vb.storage[STORAGE_SEARCH]   = file_storage_new(dataPath, "search", vb.incognito);
    g_free(dataPath);

    /* WebKitGTK 6.0: Use WebKitNetworkSession instead of WebKitWebsiteDataManager */
    if (vb.incognito) {
        vb.session = webkit_network_session_new_ephemeral();
    } else {
        char *data_dir = util_get_data_dir();
        char *cache_dir = util_get_cache_dir();
        vb.session = webkit_network_session_new(data_dir, cache_dir);
        g_free(data_dir);
        g_free(cache_dir);
    }

    /* WebKitGTK 6.0: WebContext is now created without parameters */
    vb.webcontext = webkit_web_context_new();
    webkit_web_context_set_cache_model(vb.webcontext, WEBKIT_CACHE_MODEL_WEB_BROWSER);

    /* WebKitGTK 6.0: initialize-web-extensions signal was removed.
     * Web process extensions are now initialized automatically when the directory is set.
     * We set the directory and initialization data directly instead of using a signal. */
    /* The signal callback is no longer needed - extensions are auto-loaded */
    /* g_signal_connect(vb.webcontext, "initialize-web-extensions", G_CALLBACK(on_webctx_init_web_extension), NULL); */

    /* WebKitGTK 6.0: D-Bus removed - ext_proxy_init() is now a stub */
    /* Set up web process extensions directory */
    ext_proxy_init();  /* No-op, kept for compatibility */

    /* Verify webextension file exists */
    char *extension_path = g_build_filename(EXTENSIONDIR, "webext_main.so", NULL);
    if (!g_file_test(extension_path, G_FILE_TEST_IS_REGULAR)) {
        g_warning("Main process: Webextension file not found: %s", extension_path);
    }
    g_free(extension_path);

    /* WebKitGTK 6.0: Pass NULL as initialization data (D-Bus address no longer needed) */
    GVariant *vdata = g_variant_new("(ms)", NULL);
    webkit_web_context_set_web_process_extensions_initialization_user_data(vb.webcontext, vdata);
    webkit_web_context_set_web_process_extensions_directory(vb.webcontext, EXTENSIONDIR);

    /* WebKitGTK 6.0: Cookie manager is accessed through network session */
    /* Add cookie support only if the cookie file exists and not incognito */
    if (vb.files[FILES_COOKIE] && !vb.incognito) {
        WebKitCookieManager *cm;

        cm = webkit_network_session_get_cookie_manager(vb.session);
        webkit_cookie_manager_set_persistent_storage(
                cm,
                vb.files[FILES_COOKIE],
                WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    }

    /* WebKitGTK 6.0: download-started signal moved from WebKitWebContext to WebKitNetworkSession */
    /* Connect once to the network session (shared across all webviews) */
    g_signal_connect(vb.session, "download-started", G_CALLBACK(on_webctx_download_started), NULL);

    /* WebKitGTK 6.0: D-Bus proxy tracking removed - using WebKitUserMessage */

    /* initialize the modes */
    vb_mode_add('n', normal_enter, normal_leave, normal_keypress, NULL);
    vb_mode_add('c', ex_enter, ex_leave, ex_keypress, ex_input_changed);
    vb_mode_add('i', input_enter, input_leave, input_keypress, NULL);
    vb_mode_add('p', pass_enter, pass_leave, pass_keypress, NULL);

    /* Prepare the style provider to be used for the clients and completion. */
    vb.style_provider = gtk_css_provider_new();

    /* GTK4: Add CSS provider to display - widgets are targeted by name/class in CSS */
    GdkDisplay *display = gdk_display_get_default();
    if (display) {
        gtk_style_context_add_provider_for_display(display,
                GTK_STYLE_PROVIDER(vb.style_provider),
                GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }

    /* Create the main window with notebook for tabs */
    create_main_window();
}

/**
 * Create the main window with GtkNotebook for tabs and shared inputbox.
 */
static void create_main_window(void)
{
    GtkWidget *main_box;

    /* Create the main window */
    vb.main_window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(vb.main_window), PROJECT_UCFIRST);
    gtk_window_set_default_size(GTK_WINDOW(vb.main_window), WIN_WIDTH, WIN_HEIGHT);
    if (!vb.no_maximize) {
        gtk_window_maximize(GTK_WINDOW(vb.main_window));
    }

#ifdef GUI_WINDOW_BACKGROUND_COLOR
    {
        GtkCssProvider *provider = gtk_css_provider_new();
        gchar *css = g_strdup_printf("window { background-color: %s; }", GUI_WINDOW_BACKGROUND_COLOR);
        gtk_css_provider_load_from_string(provider, css);
        GdkDisplay *display = gtk_widget_get_display(vb.main_window);
        gtk_style_context_add_provider_for_display(display,
            GTK_STYLE_PROVIDER(provider),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_free(css);
        g_object_unref(provider);
    }
#endif

    /* Connect window signals */
    g_signal_connect(vb.main_window, "close-request", G_CALLBACK(on_main_window_delete_event), NULL);
    g_signal_connect(vb.main_window, "destroy", G_CALLBACK(on_main_window_destroy), NULL);

    /* Create main vertical box */
    main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_window_set_child(GTK_WINDOW(vb.main_window), main_box);

    /* Create notebook for tabs */
    vb.notebook = gtk_notebook_new();
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(vb.notebook), TRUE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(vb.notebook), FALSE);
#ifdef FEATURE_NO_TABS
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(vb.notebook), FALSE);
#endif
    gtk_widget_set_vexpand(vb.notebook, TRUE);
    gtk_box_append(GTK_BOX(main_box), vb.notebook);

    /* Connect notebook signals */
    g_signal_connect(vb.notebook, "switch-page", G_CALLBACK(on_notebook_switch_page), NULL);

    /* Create shared inputbox */
    vb.inputbox = gtk_text_view_new();
    gtk_widget_set_name(vb.inputbox, "input");
    vb.input_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(vb.inputbox));
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(vb.inputbox), GTK_WRAP_WORD_CHAR);
    gtk_box_append(GTK_BOX(main_box), vb.inputbox);

    /* Add key controller to main window for keyboard input */
    GtkEventController *key_controller = gtk_event_controller_key_new();
    gtk_widget_add_controller(vb.main_window, key_controller);
    g_signal_connect(key_controller, "key-pressed", G_CALLBACK(on_map_key_pressed), NULL);

    /* Add key controller to inputbox for special key handling */
    GtkEventControllerKey *input_key_controller = GTK_EVENT_CONTROLLER_KEY(gtk_event_controller_key_new());
    gtk_widget_add_controller(vb.inputbox, GTK_EVENT_CONTROLLER(input_key_controller));
    g_signal_connect(input_key_controller, "key-pressed", G_CALLBACK(on_input_key_pressed), NULL);

    /* Show the main window */
    gtk_widget_set_visible(vb.main_window, TRUE);
}

/**
 * Callback for notebook page switch.
 */
static void on_notebook_switch_page(GtkNotebook *notebook, GtkWidget *page,
        guint page_num, gpointer user_data)
{
    Client *c;
    Client *old_client;

    /* Find the client for this page */
    for (c = vb.clients; c; c = c->next) {
        if (c->tab_box == page) {
            /* Update window title for this tab */
            if (c->state.title) {
                gtk_window_set_title(GTK_WINDOW(vb.main_window), c->state.title);
            }

            /* Disconnect input buffer signal from all clients first */
            for (old_client = vb.clients; old_client; old_client = old_client->next) {
                g_signal_handlers_disconnect_by_func(vb.input_buffer,
                        G_CALLBACK(on_textbuffer_changed), old_client);
            }

            /* Connect input buffer signal for current client */
            g_signal_connect(vb.input_buffer, "changed",
                    G_CALLBACK(on_textbuffer_changed), c);

            /* Give focus to the webview of the new tab */
            gtk_widget_grab_focus(GTK_WIDGET(c->webview));

            /* Update statusbar for the new tab */
            vb_statusbar_update(c);

            break;
        }
    }
}

/**
 * Callback for main window close request.
 */
static gboolean on_main_window_delete_event(GtkWidget *window, gpointer data)
{
    /* Check if any client has running downloads */
    for (Client *c = vb.clients; c; c = c->next) {
        if (c->state.downloads) {
            Client *current = vb_get_current_client();
            if (current) {
                vb_echo_force(current, MSG_ERROR, TRUE,
                    "Can't quit: there are running downloads. Use :q! to force quit");
            }
            return TRUE; /* Prevent closing */
        }
    }
    return FALSE; /* Allow closing */
}

/**
 * Callback for main window destroy.
 */
static void on_main_window_destroy(GtkWidget *window, gpointer data)
{
    /* Clean up all clients */
    while (vb.clients) {
        Client *c = vb.clients;
        vb.clients = c->next;

        if (c->state.search.last_query) {
            g_free(c->state.search.last_query);
        }
        if (c->state.hit_test_result) {
            g_object_unref(c->state.hit_test_result);
        }
        if (c->state.uri) {
            g_free(c->state.uri);
        }
        if (c->state.title) {
            g_free(c->state.title);
        }
        completion_cleanup(c);
        map_cleanup(c);
        register_cleanup(c);
        setting_cleanup(c);
#ifdef FEATURE_AUTOCMD
        autocmd_cleanup(c);
#endif
        handler_free(c->handler);
        shortcut_free(c->config.shortcuts);
        g_slice_free(Client, c);
    }

    /* Quit the main loop */
    if (main_loop && g_main_loop_is_running(main_loop)) {
        g_main_loop_quit(main_loop);
    }
}

/**
 * Update the tab label for a client.
 */
static void update_tab_label(Client *c)
{
    GtkWidget *label;
    int page_num;

    if (!c || !c->tab_box || !vb.notebook) {
        return;
    }

    page_num = gtk_notebook_page_num(GTK_NOTEBOOK(vb.notebook), c->tab_box);
    if (page_num < 0) {
        return;
    }

    label = gtk_notebook_get_tab_label(GTK_NOTEBOOK(vb.notebook), c->tab_box);
    if (label && GTK_IS_LABEL(label)) {
        const char *title = c->state.title ? c->state.title : "New Tab";
        /* Truncate long titles */
        char *short_title = g_strndup(title, 30);
        if (strlen(title) > 30) {
            char *tmp = g_strdup_printf("%s...", short_title);
            g_free(short_title);
            short_title = tmp;
        }
        gtk_label_set_text(GTK_LABEL(label), short_title);
        g_free(short_title);
    }
}

/**
 * Create a new tab with its own client.
 *
 * @related: Related client (for creating related webviews) or NULL.
 * @uri:     URI to load in the new tab (can be NULL).
 * @return:  The new client or NULL on error.
 */
Client *vb_tab_new(Client *related, const char *uri, gboolean active)
{
    Client *c;
    GtkWidget *tab_label;
    int page_num;

    /* Create the client */
    c = g_slice_new0(Client);
    c->next = vb.clients;
    vb.clients = c;

    c->state.progress = 100;
    c->config.shortcuts = shortcut_new();

    completion_init(c);
    map_init(c);
    c->handler = handler_new();
#ifdef FEATURE_AUTOCMD
    autocmd_init(c);
#endif

    /* Create webview (related to existing if provided) */
    c->webview = webview_new(c, related ? related->webview : NULL);
    c->finder = webkit_web_view_get_find_controller(c->webview);
    g_signal_connect(c->finder, "found-text", G_CALLBACK(on_found_text), c);
    g_signal_connect(c->finder, "failed-to-find-text", G_CALLBACK(on_failed_to_find_text), c);
    g_signal_connect(c->webview, "user-message-received", G_CALLBACK(on_user_message_received), c);

    c->page_id = webkit_web_view_get_page_id(c->webview);
    c->webview_id = (guint64)c->webview;
    c->inspector = webkit_web_view_get_inspector(c->webview);

    /* Create tab content box (webview + statusbar) */
    c->tab_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    /* Statusbar */
    c->statusbar.box = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));
    c->statusbar.mode = gtk_label_new(NULL);
    c->statusbar.left = gtk_label_new(NULL);
    c->statusbar.right = gtk_label_new(NULL);
    c->statusbar.cmd = gtk_label_new(NULL);
    gtk_widget_set_name(GTK_WIDGET(c->statusbar.box), "statusbar");
    gtk_label_set_ellipsize(GTK_LABEL(c->statusbar.left), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_halign(c->statusbar.left, GTK_ALIGN_START);
    gtk_widget_set_halign(c->statusbar.mode, GTK_ALIGN_START);

    gtk_box_append(c->statusbar.box, c->statusbar.mode);
    gtk_box_append(c->statusbar.box, c->statusbar.left);
    gtk_widget_set_hexpand(c->statusbar.left, TRUE);
    gtk_box_append(c->statusbar.box, c->statusbar.cmd);
    gtk_box_append(c->statusbar.box, c->statusbar.right);

    /* Pack webview and statusbar into tab box */
    gtk_box_append(GTK_BOX(c->tab_box), GTK_WIDGET(c->webview));
    gtk_widget_set_vexpand(GTK_WIDGET(c->webview), TRUE);
    gtk_box_append(GTK_BOX(c->tab_box), GTK_WIDGET(c->statusbar.box));

    /* Use shared inputbox and buffer */
    c->input = vb.inputbox;
    c->buffer = vb.input_buffer;
    c->window = vb.main_window;

    /* Add key controller to the tab_box for keyboard input */
    GtkEventController *key_controller = gtk_event_controller_key_new();
    gtk_widget_add_controller(c->tab_box, key_controller);
    g_signal_connect(key_controller, "key-pressed", G_CALLBACK(on_map_key_pressed), c);

    /* Create tab label */
    tab_label = gtk_label_new("New Tab");
    gtk_label_set_ellipsize(GTK_LABEL(tab_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_width_chars(GTK_LABEL(tab_label), 15);

    /* Add tab to notebook */
    page_num = gtk_notebook_append_page(GTK_NOTEBOOK(vb.notebook), c->tab_box, tab_label);
    gtk_widget_set_visible(c->tab_box, TRUE);

    /* Initialize settings */
    setting_init(c);

    /* Start in normal mode */
    vb_enter(c, 'n');
    c->state.enable_register = TRUE;

    /* Read config file */
    ex_run_file(c, vb.files[FILES_CONFIG]);

    /* Process the --cmd given on the command line for every tab */
    for (GSList *l = vb.cmdargs; l; l = l->next) {
        ex_run_string(c, l->data, false);
    }

    /* Values set so far are the ones ':set name&' restores */
    setting_snapshot_init(c);

    /* Switch to the new tab and focus its webview */
    if (active) {
        gtk_notebook_set_current_page(GTK_NOTEBOOK(vb.notebook), page_num);
        gtk_widget_grab_focus(GTK_WIDGET(c->webview));
    } else if (related) {
        /* Background tab created for extended hint mode (g;...). The new
         * webview and its load must not steal keyboard focus, otherwise the
         * hinting client stops receiving the keys needed to filter hints.
         * Re-grab focus on the related (hinting) client's input box. */
        gtk_widget_grab_focus(GTK_WIDGET(related->input));
    }

    vb_tabbar_update();

    return c;
}

/**
 * Detach the running downloads from the client, so none of their signal
 * handlers runs on a client that is closed. Forced close cancels them.
 */
static void tab_drop_downloads(Client *c)
{
    GList *list, *downloads = c->state.downloads;

    c->state.downloads = NULL;
    for (list = downloads; list; list = list->next) {
        g_signal_handlers_disconnect_by_data(list->data, c);
        webkit_download_cancel(list->data);
    }
    g_list_free(downloads);
}

/**
 * Free a client that was detached from the notebook by vb_tab_close(). This
 * runs as idle source, so no stack frame that was still working with the
 * client (key mapping, ex command execution) can touch freed memory.
 */
static gboolean tab_free(Client *c)
{
    /* A nested main loop wait is still running for the client. */
    if (c->state.sync_waits) {
        return G_SOURCE_CONTINUE;
    }

    if (c->state.search.last_query) {
        g_free(c->state.search.last_query);
    }
    if (c->state.hit_test_result) {
        g_object_unref(c->state.hit_test_result);
    }
    if (c->state.uri) {
        g_free(c->state.uri);
    }
    if (c->state.title) {
        g_free(c->state.title);
    }
    if (c->state.input_timer) {
        g_source_remove(c->state.input_timer);
        c->state.input_timer = 0;
    }
    completion_cleanup(c);
    map_cleanup(c);
    register_cleanup(c);
    setting_cleanup(c);
#ifdef FEATURE_AUTOCMD
    autocmd_cleanup(c);
#endif
    handler_free(c->handler);
    shortcut_free(c->config.shortcuts);

    /* Drop the reference taken in vb_tab_close(), this destroys the widgets
     * (webview, statusbar) of the tab. */
    g_object_unref(c->tab_box);
    g_slice_free(Client, c);

    return G_SOURCE_REMOVE;
}

/**
 * Close the given tab.
 *
 * The client is only detached here and freed later from the main loop,
 * because the close is usually triggered from code running on the client
 * itself, like <C-w> mapped to ':tabclose<CR>'. That code keeps using the
 * client (and its statusbar widgets) after this function returned.
 *
 * Running downloads prevent the close unless force is set.
 */
static void tab_close(Client *c, gboolean force)
{
    int page_num;
    Client **link;

    if (!c) {
        return;
    }

    /* Ignore clients that are already closed or freed. The list is searched
     * before c is dereferenced, as c may already be freed. */
    for (link = &vb.clients; *link && *link != c; link = &(*link)->next);
    if (!*link || !c->tab_box) {
        return;
    }

    /* Check for running downloads */
    if (!force && c->state.downloads) {
        vb_echo_force(c, MSG_ERROR, TRUE,
            "Can't close tab: there are running downloads. Use :q! to force");
        return;
    }

    /* Write last URL to closed file */
    if (c->state.uri && vb.config.closed_max && vb.files[FILES_CLOSED]) {
        util_file_prepend_line(vb.files[FILES_CLOSED], c->state.uri, vb.config.closed_max);
    }

    /* Keep the widgets of the tab alive until the client is freed. */
    g_object_ref(c->tab_box);
    hints_cleanup(c);

    tab_drop_downloads(c);

    /* The signal handlers must not run on the client after it is closed. */
    g_signal_handlers_disconnect_by_data(c->webview, c);
    g_signal_handlers_disconnect_by_data(c->finder, c);
    g_signal_handlers_disconnect_by_func(vb.input_buffer,
            G_CALLBACK(on_textbuffer_changed), c);

    /* Remove from notebook */
    page_num = gtk_notebook_page_num(GTK_NOTEBOOK(vb.notebook), c->tab_box);
    if (page_num >= 0) {
        gtk_notebook_remove_page(GTK_NOTEBOOK(vb.notebook), page_num);
    }

    /* Remove from client list, link still points to the slot holding c. */
    *link = c->next;

    /* Drop pending sources and requests that still refer to the client. */
    g_idle_remove_by_data(c);
    if (c->state.view_source) {
        g_object_set_data(c->state.view_source, "client", NULL);
        c->state.view_source = NULL;
    }

    g_idle_add((GSourceFunc)tab_free, c);

    /* If no more tabs, quit */
    if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(vb.notebook)) == 0) {
        gtk_window_destroy(GTK_WINDOW(vb.main_window));
    } else {
        vb_tabbar_update();
    }
}

/**
 * Close the given tab, refuse if there are running downloads.
 */
void vb_tab_close(Client *c)
{
    tab_close(c, FALSE);
}

/**
 * Switch to the next tab.
 */
void vb_tab_next(void)
{
    int current, n_pages;

    if (!vb.notebook) return;

    current = gtk_notebook_get_current_page(GTK_NOTEBOOK(vb.notebook));
    n_pages = gtk_notebook_get_n_pages(GTK_NOTEBOOK(vb.notebook));

    if (current < n_pages - 1) {
        gtk_notebook_set_current_page(GTK_NOTEBOOK(vb.notebook), current + 1);
    } else {
        /* Wrap to first tab */
        gtk_notebook_set_current_page(GTK_NOTEBOOK(vb.notebook), 0);
    }
}

/**
 * Switch to the previous tab.
 */
void vb_tab_prev(void)
{
    int current, n_pages;

    if (!vb.notebook) return;

    current = gtk_notebook_get_current_page(GTK_NOTEBOOK(vb.notebook));
    n_pages = gtk_notebook_get_n_pages(GTK_NOTEBOOK(vb.notebook));

    if (current > 0) {
        gtk_notebook_set_current_page(GTK_NOTEBOOK(vb.notebook), current - 1);
    } else {
        /* Wrap to last tab */
        gtk_notebook_set_current_page(GTK_NOTEBOOK(vb.notebook), n_pages - 1);
    }
}

/**
 * Go to tab n (0-indexed).
 */
void vb_tab_goto(int n)
{
    int n_pages;

    if (!vb.notebook) return;

    n_pages = gtk_notebook_get_n_pages(GTK_NOTEBOOK(vb.notebook));
    if (n >= 0 && n < n_pages) {
        gtk_notebook_set_current_page(GTK_NOTEBOOK(vb.notebook), n);
    }
}

/**
 * Get the currently active client (current tab).
 */
Client *vb_get_current_client(void)
{
    GtkWidget *page;
    int page_num;

    if (!vb.notebook) return vb.clients;

    page_num = gtk_notebook_get_current_page(GTK_NOTEBOOK(vb.notebook));
    if (page_num < 0) return vb.clients;

    page = gtk_notebook_get_nth_page(GTK_NOTEBOOK(vb.notebook), page_num);
    if (!page) return vb.clients;

    /* Find the client with this tab_box */
    for (Client *c = vb.clients; c; c = c->next) {
        if (c->tab_box == page) {
            return c;
        }
    }

    return vb.clients;
}

/**
 * Get the number of open tabs.
 */
int vb_get_tab_count(void)
{
    if (!vb.notebook) return 0;
    return gtk_notebook_get_n_pages(GTK_NOTEBOOK(vb.notebook));
}

/**
 * Show or hide the tab bar according to the global show-tabs mode (always,
 * auto, never) and place it according to tabbar-position (top, bottom, left,
 * right). In auto mode the tab bar is only visible with more than one tab. To
 * be called after a setting changed or tabs were added or removed.
 */
void vb_tabbar_update(void)
{
#ifndef FEATURE_NO_TABS
    const char *mode = vb.config.show_tabs;
    const char *position = vb.config.tabbar_position;
    gboolean show;

    if (!vb.notebook) return;

    if (position) {
        GtkPositionType pos = GTK_POS_TOP;

        if (g_str_equal(position, "bottom")) pos = GTK_POS_BOTTOM;
        else if (g_str_equal(position, "left")) pos = GTK_POS_LEFT;
        else if (g_str_equal(position, "right")) pos = GTK_POS_RIGHT;
        gtk_notebook_set_tab_pos(GTK_NOTEBOOK(vb.notebook), pos);
    }
    if (!mode) return;

    show = g_str_equal(mode, "always")
        || (g_str_equal(mode, "auto") && vb_get_tab_count() > 1);
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(vb.notebook), show);
#endif
}

/**
 * Update the gui style settings for client c, given a style setting name and a
 * style setting value to be updated. The complete style sheet document will be
 * regenerated and re-fed into gtk css provider.
 */
void vb_gui_style_update(Client *c, const char *setting_name_new, const char *setting_value_new)
{
    g_assert(c);
    g_assert(setting_name_new);
    g_assert(setting_value_new);

    /* The css style sheet document being composed in this function */
    GString *style_sheet = g_string_new(GUI_STYLE_CSS_BASE);
    size_t i;

    /* Mapping from vimb config setting name to css style sheet string */
    static const char *setting_style_map[][2] = {
        {"completion-css",              " #completion > row{%s}"},
        {"completion-hover-css",        " #completion > row:hover{%s}"},
        {"completion-selected-css",     " #completion > row:selected{%s}"},
        {"input-css",                   " #input{%s}"},
        {"input-error-css",             " #input.error{%s}"},
        {"status-css",                  " #statusbar{%s}"},
        {"status-ssl-css",              " #statusbar.secure{%s}"},
        {"status-ssl-invalid-css",      " #statusbar.unsecure{%s}"},
        {0, 0},
    };

    /* For each supported style setting name */
    for (i = 0; setting_style_map[i][0]; i++) {
        const char *setting_name = setting_style_map[i][0];
        const char *style_string = setting_style_map[i][1];

        /* If the current style setting name is the one to be updated,
         * append the given value with appropriate css wrapping to the
         * style sheet document. */
        if (strcmp(setting_name, setting_name_new) == 0) {
            if (strlen(setting_value_new)) {
                g_string_append_printf(style_sheet, style_string, setting_value_new);
            }
        }
        /* If the current style setting name is NOT the one being updated,
         * append the css string based on the current config setting. */
        else {
            Setting* setting_value = (Setting*)g_hash_table_lookup(c->config.settings, setting_name);

            /* If the current style setting name is not available via settings
             * yet - this happens during setting_init() - cleanup and return.
             * We are going to be called again. With the last setting_add(),
             * all style setting names are available. */
            if(!setting_value) {
                goto cleanup;
            }

            if (strlen(setting_value->value.s)) {
                g_string_append_printf(style_sheet, style_string, setting_value->value.s);
            }
        }
    }

    /* Feed style sheet document to gtk */
    /* GTK4: Use gtk_css_provider_load_from_string instead of deprecated load_from_data */
    gtk_css_provider_load_from_string(vb.style_provider, style_sheet->str);

    /* WORKAROUND to always ensure correct size of input field
     *
     * The following line is required to apply the style defined font size on
     * the GtkTextView c->input. Without the call, the font size is updated on
     * first user input, leading to a sudden unpleasant widget size and layout
     * change. According to the GTK+ docs, this call should not be required as
     * style context invalidation is automatic.
     *
     * "gtk_style_context_invalidate has been deprecated since version 3.12
     * and should not be used in newly-written code. Style contexts are
     * invalidated automatically."
     * https://developer.gnome.org/gtk3/stable/GtkStyleContext.html#gtk-style-context-invalidate
     *
     * Required settings in vimb config file:
     * set input-autohide=true
     * set input-font-normal=20pt monospace
     *
     * A bug has been filed at GTK+
     * https://bugzilla.gnome.org/show_bug.cgi?id=781158
     *
     * Tested on ARCH linux with gtk3 3.22.10-1
     */
    /* GTK4: gtk_style_context_invalidate() was removed
     * The style system in GTK4 automatically handles invalidation */

cleanup:
    g_string_free(style_sheet, TRUE);
}

/**
 * Factory to create a new webview.
 *
 * @webview:    Relates webview or NULL. If given a related webview is
 *              generated.
 */
static WebKitWebView *webview_new(Client *c, WebKitWebView *webview)
{
    WebKitWebView *new;
    WebKitUserContentManager *ucm;

    /* create a new webview */
    ucm = webkit_user_content_manager_new();
    if (webview) {
        new = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW,
                    "user-content-manager", ucm,
                    "related-view", webview,
                    NULL));
    } else {
        new = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW,
                    "network-session", vb.session,
                    "user-content-manager", ucm,
                    "web-context", vb.webcontext,
                    NULL));
    }

    g_object_connect(
        G_OBJECT(new),
        "signal::close", G_CALLBACK(on_webview_close), c,
        "signal::create", G_CALLBACK(on_webview_create), c,
        "signal::decide-policy", G_CALLBACK(on_webview_decide_policy), c,
        "signal::load-changed", G_CALLBACK(on_webview_load_changed), c,
        "signal::mouse-target-changed", G_CALLBACK(on_webview_mouse_target_changed), c,
        "signal::notify::estimated-load-progress", G_CALLBACK(on_webview_notify_estimated_load_progress), c,
        "signal::notify::title", G_CALLBACK(on_webview_notify_title), c,
        "signal::notify::uri", G_CALLBACK(on_webview_notify_uri), c,
        "signal::permission-request", G_CALLBACK(on_permission_request), c,
        /* GTK4: scroll-event signal removed, using event controller instead */
        "signal::ready-to-show", G_CALLBACK(on_webview_ready_to_show), c,
        /* WebKitGTK 6.0: web-process-crashed signal replaced with web-process-terminated */
        "signal::web-process-terminated", G_CALLBACK(on_webview_web_process_terminated), c,
        "signal::authenticate", G_CALLBACK(on_webview_authenticate), c,
        "signal::enter-fullscreen", G_CALLBACK(on_webview_enter_fullscreen), c,
        "signal::leave-fullscreen", G_CALLBACK(on_webview_leave_fullscreen), c,
        "signal::context-menu", G_CALLBACK(on_webview_context_menu), c,
        NULL
    );

    /* GTK4: Add scroll event controller for scroll multiplier support */
    GtkEventController *scroll_controller = gtk_event_controller_scroll_new(
        GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    gtk_widget_add_controller(GTK_WIDGET(new), scroll_controller);
    g_signal_connect(scroll_controller, "scroll", G_CALLBACK(on_scroll), c);

    /* GTK4: Add key event controller to webview to capture keys when webview has focus */
    /* This ensures keys like 'G' for scrolling work even when webview is focused */
    GtkEventControllerKey *webview_key_controller = GTK_EVENT_CONTROLLER_KEY(gtk_event_controller_key_new());
    gtk_widget_add_controller(GTK_WIDGET(new), GTK_EVENT_CONTROLLER(webview_key_controller));
    g_signal_connect(webview_key_controller, "key-pressed", G_CALLBACK(on_map_key_pressed), c);

    /* Setup script message handlers. */
    /* WebKitGTK 6.0: Third parameter specifies world name (NULL for default world) */
    webkit_user_content_manager_register_script_message_handler(ucm, "focus", NULL);
    webkit_user_content_manager_register_script_message_handler(ucm, "scroll", NULL);
    webkit_user_content_manager_register_script_message_handler(ucm, "hints", HINTS_SCRIPT_WORLD);
    g_signal_connect(ucm, "script-message-received::focus", G_CALLBACK(on_script_message_focus), NULL);
    g_signal_connect(ucm, "script-message-received::scroll", G_CALLBACK(on_script_message_scroll), NULL);
    g_signal_connect(ucm, "script-message-received::hints", G_CALLBACK(on_script_message_hints), NULL);
    /* The webview holds its own reference to the content manager. */
    g_object_unref(ucm);

    return new;
}

static void on_found_text(WebKitFindController *finder, guint count, Client *c)
{
    if (c->state.search.awaited_matches_updates <= 0) {
        return;
    }

    c->state.search.matches = count;
    c->state.search.awaited_matches_updates--;
    vb_statusbar_update(c);
}

static void on_failed_to_find_text(WebKitFindController *finder, Client *c)
{
    if (c->state.search.awaited_matches_updates <= 0) {
        return;
    }

    c->state.search.matches = 0;
    c->state.search.awaited_matches_updates--;
    vb_statusbar_update(c);
}

static gboolean on_user_message_received(WebKitWebView *webview, WebKitUserMessage *message, Client *c)
{
    const char *name;
    guint64 pageid_from_ext;
    guint64 pageid_from_view;
    GVariant *params;

    name = webkit_user_message_get_name(message);

    PRINT_DEBUG("Received user message: %s", name);

    /* Log all user messages for debugging */
    if (g_strcmp0(name, "page-document-loaded") != 0) {
        PRINT_DEBUG("Ignoring user message: %s", name);
        return FALSE;
    }


    /* Get the page ID sent by the webextension */
    params = webkit_user_message_get_parameters(message);
    if (params) {
        g_variant_get(params, "(t)", &pageid_from_ext);
    } else {
        g_warning("page-document-loaded message missing parameters");
        return FALSE;
    }

    /* Get the current page ID from the webview (should be stable now) */
    pageid_from_view = webkit_web_view_get_page_id(c->webview);
    c->page_id = pageid_from_view;
    c->webview_id = (guint64)c->webview;

    PRINT_DEBUG("Page IDs: from_ext=%" G_GUINT64_FORMAT ", from_view=%" G_GUINT64_FORMAT,
                pageid_from_ext, pageid_from_view);

    /* Focus tracking is now auto-initialized by the injected JS_DOM_OPERATIONS script */

    return TRUE;
}

/* Helper callback to store dialog response */
static void on_dialog_response(GtkDialog *dialog, gint response_id, gpointer user_data)
{
    g_object_set_data(G_OBJECT(dialog), "response", GINT_TO_POINTER(response_id));
}

static gboolean on_permission_request(WebKitWebView *webview,
        WebKitPermissionRequest *request, Client *c)
{
    GtkWidget *dialog;
    int result;
    char *msg = NULL;

    if (WEBKIT_IS_GEOLOCATION_PERMISSION_REQUEST(request)) {
        char* geolocation_setting = GET_CHAR(c, "geolocation");
        if (strcmp(geolocation_setting, "ask") == 0) {
            msg = "access your location";
        } else if (strcmp(geolocation_setting, "always") == 0) {
            webkit_permission_request_allow(request);
            return TRUE;
        } else if (strcmp(geolocation_setting, "never") == 0) {
            webkit_permission_request_deny(request);
            return TRUE;
        }
    } else if (WEBKIT_IS_USER_MEDIA_PERMISSION_REQUEST(request)) {
        if (webkit_user_media_permission_is_for_audio_device(WEBKIT_USER_MEDIA_PERMISSION_REQUEST(request))) {
            msg = "access the microphone";
        } else if (webkit_user_media_permission_is_for_video_device(WEBKIT_USER_MEDIA_PERMISSION_REQUEST(request))) {
            msg = "access you webcam";
        }
    } else if (WEBKIT_IS_NOTIFICATION_PERMISSION_REQUEST(request)) {
        char* notification_setting = GET_CHAR(c, "notification");
        if (strcmp(notification_setting, "ask") == 0) {
            msg = "show notifications";
        } else if (strcmp(notification_setting, "always") == 0) {
            webkit_permission_request_allow(request);
            return TRUE;
        } else if (strcmp(notification_setting, "never") == 0) {
            webkit_permission_request_deny(request);
            return TRUE;
        }
    } else {
        return FALSE;
    }

    /* GTK4: gtk_message_dialog_new is deprecated but still functional.
     * The recommended replacement is gtk_alert_dialog_new(), but that requires
     * more significant refactoring. For now, we use the deprecated API which works. */
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    dialog = gtk_message_dialog_new(GTK_WINDOW(c->window),
            GTK_DIALOG_DESTROY_WITH_PARENT,
            GTK_MESSAGE_QUESTION, GTK_BUTTONS_YES_NO, "Page wants to %s",
            msg);
    G_GNUC_END_IGNORE_DEPRECATIONS

    /* GTK4: Use gtk_widget_set_visible instead of gtk_widget_show */
    gtk_widget_set_visible(dialog, TRUE);

    /* Create a simple event loop to wait for response */
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    g_signal_connect(dialog, "response", G_CALLBACK(on_dialog_response), NULL);
    g_signal_connect_swapped(dialog, "response", G_CALLBACK(g_main_loop_quit), loop);
    g_main_loop_run(loop);
    g_main_loop_unref(loop);

    /* Get the response (stored as data on the dialog) */
    result = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dialog), "response"));

    if (GTK_RESPONSE_YES == result) {
        webkit_permission_request_allow(request);
    } else {
        webkit_permission_request_deny(request);
    }
    gtk_window_destroy(GTK_WINDOW(dialog));

    return TRUE;
}

/* GTK4: GdkEvent is now opaque, use event controller for scroll handling */
static gboolean on_scroll(GtkEventControllerScroll *controller, gdouble dx, gdouble dy, Client *c)
{
    gdouble multiplier;
    char *js;
    char dx_str[G_ASCII_DTOSTR_BUF_SIZE], dy_str[G_ASCII_DTOSTR_BUF_SIZE];

    /* Check if client and webview are valid */
    if (!c || !c->webview) {
        return FALSE;
    }

    /* Get scroll multiplier from config (default is 1) */
    multiplier = (gdouble)c->config.scrollmultiplier;

    /* If multiplier is 1, allow normal scrolling */
    if (multiplier == 1.0) {
        return FALSE;  /* Allow default scrolling */
    }

    /* Apply multiplier to deltas */
    dx *= multiplier;
    dy *= multiplier;

    /* Use JavaScript via proxy to scroll with the multiplied deltas */
    /* WebKit's scrollBy() method accepts pixel values */
    g_ascii_dtostr(dx_str, sizeof(dx_str), dx);
    g_ascii_dtostr(dy_str, sizeof(dy_str), dy);
    js = g_strdup_printf("window.scrollBy(%s, %s);", dx_str, dy_str);
    ext_proxy_eval_script(c, js, NULL);
    g_free(js);

    /* Return TRUE to prevent default scrolling (we've handled it via JS) */
    return TRUE;
}

static void on_script_message_focus(WebKitUserContentManager *manager,
        JSCValue *value, gpointer data)
{
    gboolean is_editable;
    Client *c;
    JSCValue *editable_val;

    if (!jsc_value_is_object(value)) {
        return;
    }

    /* Extract isEditable value from JavaScript object */
    editable_val = jsc_value_object_get_property(value, "isEditable");

    if (!editable_val) {
        return;
    }

    is_editable = jsc_value_to_boolean(editable_val);
    g_object_unref(editable_val);

    /* Find the client by matching the UserContentManager.
     * Since user scripts don't have easy access to the page ID,
     * we find the client by matching the UCM that sent the message. */
    for (c = vb.clients; c; c = c->next) {
        WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(c->webview);
        if (ucm == manager) {
            break;
        }
    }

    if (!c || c->mode->flags & FLAG_IGNORE_FOCUS) {
        return;
    }

    /* Switch to input mode if an editable element is focused in normal mode.
     * Switch back to normal mode when focus leaves editable elements. */
    if (c->mode->id == 'n' && is_editable) {
        vb_enter(c, 'i');
    } else if (c->mode->id == 'i' && !is_editable) {
        vb_enter(c, 'n');
    }
}

/**
 * Callback for scroll position messages from injected JavaScript.
 * Updates the scroll percentage display in the statusbar.
 */
static void on_script_message_scroll(WebKitUserContentManager *manager,
        JSCValue *value, gpointer data)
{
    JSCValue *max_val, *percent_val, *top_val;
    Client *c;

    if (!jsc_value_is_object(value)) {
        return;
    }

    /* Extract the scroll data from the JavaScript object */
    max_val = jsc_value_object_get_property(value, "max");
    percent_val = jsc_value_object_get_property(value, "percent");
    top_val = jsc_value_object_get_property(value, "top");

    /* Find the client for this webview
     * Since we don't have page_id in the message, we need to find it differently */
    for (c = vb.clients; max_val && percent_val && top_val && c; c = c->next) {
        WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(
            WEBKIT_WEB_VIEW(c->webview));
        if (ucm == manager) {
            /* Update scroll state */
            c->state.scroll_max = jsc_value_to_double(max_val);
            c->state.scroll_percent = jsc_value_to_int32(percent_val);
            c->state.scroll_top = jsc_value_to_double(top_val);

            /* Update the statusbar */
            vb_statusbar_update(c);
            break;
        }
    }

    /* jsc_value_object_get_property() returns a new reference. */
    g_clear_object(&max_val);
    g_clear_object(&percent_val);
    g_clear_object(&top_val);
}

/**
 * The hints script reports the result of a hint function, that was not known
 * when the function returned, because it had to wait for other frames. It also
 * reports the text of the field to edit in the external editor.
 */
static void on_script_message_hints(WebKitUserContentManager *manager,
        JSCValue *value, gpointer data)
{
    Client *c;
    char *result;

    if (!jsc_value_is_string(value)) {
        return;
    }

    for (c = vb.clients; c; c = c->next) {
        if (webkit_web_view_get_user_content_manager(c->webview) == manager) {
            break;
        }
    }

    result = jsc_value_to_string(value);
    if (c && g_str_has_prefix(result, "EDIT:")) {
        input_editor_start(c, result + 5);
    } else if (c && (c->mode->flags & FLAG_HINTING)) {
        /* The hinting might be left in the meantime. */
        hints_handle_result(c, result);
    }
    g_free(result);
}

static gboolean profileOptionArgFunc(const gchar *option_name,
        const gchar *value, gpointer data, GError **error)
{
    vb.profile = util_sanitize_filename(g_strdup(value));

    return TRUE;
}

static gboolean autocmdOptionArgFunc(const gchar *option_name,
        const gchar *value, gpointer data, GError **error)
{
    vb.cmdargs = g_slist_append(vb.cmdargs, g_strdup(value));
    return TRUE;
}

int main(int argc, char* argv[])
{
    Client *c;
    GError *err = NULL;
    char *pidstr;
    gboolean ver = FALSE, buginfo = FALSE;

    GOptionEntry opts[] = {
        {"cmd", 'C', 0, G_OPTION_ARG_CALLBACK, (GOptionArgFunc*)autocmdOptionArgFunc, "Ex command run before first page is loaded", NULL},
        {"config", 'c', 0, G_OPTION_ARG_FILENAME, &vb.configfile, "Custom configuration file", NULL},
        {"incognito", 'i', 0, G_OPTION_ARG_NONE, &vb.incognito, "Run with user data read-only", NULL},
        {"profile", 'p', 0, G_OPTION_ARG_CALLBACK, (GOptionArgFunc*)profileOptionArgFunc, "Profile name", NULL},
        {"version", 'v', 0, G_OPTION_ARG_NONE, &ver, "Print version", NULL},
        {"no-maximize", 0, 0, G_OPTION_ARG_NONE, &vb.no_maximize, "Do no attempt to maximize window", NULL},
        {"bug-info", 0, 0, G_OPTION_ARG_NONE, &buginfo, "Print used library versions", NULL},
        {NULL}
    };

    bindtextdomain("WebKitGTK-6.0", "/usr/share/locale/");

    /* GTK4: gtk_init_with_args removed - use separate GOptionContext */
    GOptionContext *opt_context = g_option_context_new("[URI]");
    g_option_context_add_main_entries(opt_context, opts, NULL);

    if (!g_option_context_parse(opt_context, &argc, &argv, &err)) {
        fprintf(stderr, "can't parse options: %s\n", err->message);
        g_error_free(err);
        g_option_context_free(opt_context);
        return EXIT_FAILURE;
    }
    g_option_context_free(opt_context);

    /* initialize GTK+ */
    gtk_init();

    /* GTK4: Setup signal handlers for graceful shutdown using GLib */
    /* Use g_unix_signal_add to handle signals in main loop context */
    g_unix_signal_add(SIGINT, signal_handler_cb, NULL);
    g_unix_signal_add(SIGTERM, signal_handler_cb, NULL);

    if (ver) {
        printf("%s, version %s\n", PROJECT, VERSION);
        return EXIT_SUCCESS;
    }

    if (buginfo) {
        printf("Version:         %s\n", VERSION);
        printf("WebKit compile:  %d.%d.%d\n",
                WEBKIT_MAJOR_VERSION,
                WEBKIT_MINOR_VERSION,
                WEBKIT_MICRO_VERSION);
        printf("WebKit run:      %d.%d.%d\n",
                webkit_get_major_version(),
                webkit_get_minor_version(),
                webkit_get_micro_version());
        printf("GTK compile:     %d.%d.%d\n",
                GTK_MAJOR_VERSION,
                GTK_MINOR_VERSION,
                GTK_MICRO_VERSION);
        /* GTK4: Use functions instead of variables */
        printf("GTK run:         %d.%d.%d\n",
                gtk_get_major_version(),
                gtk_get_minor_version(),
                gtk_get_micro_version());
        printf("libsoup compile: %d.%d.%d\n",
                SOUP_MAJOR_VERSION,
                SOUP_MINOR_VERSION,
                SOUP_MICRO_VERSION);
        printf("libsoup run:     %u.%u.%u\n",
                soup_get_major_version(),
                soup_get_minor_version(),
                soup_get_micro_version());
        printf("Extension dir:   %s\n",
                EXTENSIONDIR);

        return EXIT_SUCCESS;
    }

    /* Save the base name for spawning new instances. */
    vb.argv0 = argv[0];

    /* set the current pid in env */
    pidstr = g_strdup_printf("%d", (int)getpid());
    g_setenv("VIMB_PID", pidstr, TRUE);
    g_free(pidstr);

    vimb_setup();

    c = client_new(NULL);
    client_show(NULL, c);

    if (argc <= 1) {
        vb_load_uri(c, &(Arg){TARGET_CURRENT, NULL});
    } else if (!strcmp(argv[argc - 1], "-")) {
        /* read from stdin if uri is - */
        read_from_stdin(c);
    } else {
        vb_load_uri(c, &(Arg){TARGET_CURRENT, argv[argc - 1]});
    }

    /* GTK4: Use GMainLoop instead of gtk_main */
    main_loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(main_loop);
    g_main_loop_unref(main_loop);
#ifdef FREE_ON_QUIT
    vimb_cleanup();
#endif

    return EXIT_SUCCESS;
}
