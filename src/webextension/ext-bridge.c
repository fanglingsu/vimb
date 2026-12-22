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

/**
 * Lets the hints scripts of the frames of a page, that are out of different
 * origins, talk to each other. The scripts run in an own script world and get
 * an object `vimbBridge` in that world, that the page itself can not reach.
 * Messages that pass the bridge never show up as DOM events, so the page can
 * neither read nor forge them, and the bridge tells the receiver which frame
 * sent it. A frame may only talk to its parent and to its children.
 *
 * To know the frame of an iframe element, the parent script registers a token
 * (expect) and posts it to the window of the iframe. The script in that frame
 * hands it to the bridge (bind), that now knows the parent of that frame. The
 * token is not a secret, forging it does not give a page any power.
 */

#include <string.h>
#include <glib.h>
#include <jsc/jsc.h>
#include <webkit/webkit-web-process-extension.h>

#include "ext-bridge.h"

/* Number of frames to remember at most. */
#define MAX_FRAMES 256
/* Number of tokens waiting for a frame to bind to them. */
#define MAX_TOKENS 1024
/* Longest message to pass in bytes. */
#define MAX_MESSAGE (8 * 1024 * 1024)

typedef struct {
    guint64      id;
    WebKitFrame *frame;     /* own reference, the frame may be finalized otherwise */
    guint64      parent;    /* id of the frame this one is bound to, or 0 */
} BridgeFrame;

typedef struct {
    guint64 from;           /* 0 if the message is from the bridge itself */
    guint64 to;
    char   *message;
} Delivery;

static struct {
    WebKitScriptWorld *world;
    GHashTable        *frames;  /* guint64 id -> BridgeFrame */
    GQueue             order;   /* BridgeFrame in the order they were seen */
    GHashTable        *tokens;  /* char *token -> guint64 id of the parent frame */
} bridge;

static void on_window_object_cleared(WebKitScriptWorld *world, WebKitWebPage *page,
        WebKitFrame *frame, gpointer user_data);

static BridgeFrame *bridge_frame(guint64 id)
{
    return g_hash_table_lookup(bridge.frames, &id);
}

/**
 * Forgets everything that relates to the frame with the given id as parent.
 */
static void bridge_unbind_children(guint64 id)
{
    GHashTableIter iter;
    gpointer key, value;

    g_hash_table_iter_init(&iter, bridge.frames);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        BridgeFrame *f = value;
        if (f->parent == id) {
            f->parent = 0;
        }
    }
    g_hash_table_iter_init(&iter, bridge.tokens);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        if (*(guint64 *)value == id) {
            g_hash_table_iter_remove(&iter);
        }
    }
}

static void bridge_frame_free(gpointer data)
{
    BridgeFrame *f = data;

    g_object_unref(f->frame);
    g_free(f);
}

static gboolean bridge_frame_live(BridgeFrame *f)
{
    JSCContext *ctx;

    if (!f->frame || webkit_frame_is_main_frame(f->frame)) {
        return FALSE;
    }
    ctx = webkit_frame_get_js_context_for_script_world(f->frame, bridge.world);
    if (!ctx) {
        return FALSE;
    }
    g_object_unref(ctx);

    return TRUE;
}

/* Evicts the least recently used frame that is no longer live and never evicts a main frame. */
static void bridge_evict_frame(void)
{
    GList *link;
    BridgeFrame *candidate, *victim = NULL;
    guint64 victim_id;

    if (g_queue_get_length(&bridge.order) <= MAX_FRAMES) {
        return;
    }
    /* pass 1: evict the first dead non-main frame; main frames are excluded from both passes */
    for (link = bridge.order.head; link; link = link->next) {
        candidate = link->data;
        if (candidate->frame && !webkit_frame_is_main_frame(candidate->frame)
                && !bridge_frame_live(candidate)) {
            victim = candidate;
            break;
        }
    }
    if (!victim) {
        /* pass 2: no dead non-main frame - evict the oldest live non-main frame */
        for (link = bridge.order.head; link; link = link->next) {
            candidate = link->data;
            if (candidate->frame && !webkit_frame_is_main_frame(candidate->frame)) {
                victim = candidate;
                break;
            }
        }
    }
    if (!victim) {
        return;
    }
    victim_id = victim->id;
    bridge_unbind_children(victim_id);
    g_queue_remove(&bridge.order, victim);
    g_hash_table_remove(bridge.frames, &victim_id);
}

static gboolean bridge_related(guint64 a, guint64 b)
{
    BridgeFrame *fa = bridge_frame(a), *fb = bridge_frame(b);

    return a && b && a != b && fa && fb && (fa->parent == b || fb->parent == a);
}

static gboolean token_valid(const char *token)
{
    size_t i, len = token ? strlen(token) : 0;

    if (!len || len > 64) {
        return FALSE;
    }
    for (i = 0; i < len; i++) {
        if (!g_ascii_isalnum(token[i])) {
            return FALSE;
        }
    }
    return TRUE;
}

static gboolean deliver(gpointer data)
{
    Delivery *d = data;
    BridgeFrame *to = bridge_frame(d->to);
    JSCContext *ctx;
    JSCValue *hints, *res;
    char *from;

    /* the frames might be changed while the message was waiting */
    if (to && (!d->from || bridge_related(d->from, d->to))) {
        ctx = webkit_frame_get_js_context_for_script_world(to->frame, bridge.world);
        if (ctx) {
            hints = jsc_context_get_value(ctx, "hints");
            if (hints && jsc_value_is_object(hints)) {
                from = g_strdup_printf("%" G_GUINT64_FORMAT, d->from);
                if (!d->from) {
                    *from = '\0';
                }
                res = jsc_value_object_invoke_method(hints, "recv",
                        G_TYPE_STRING, from, G_TYPE_STRING, d->message, G_TYPE_NONE);
                g_clear_object(&res);
                g_free(from);
            }
            jsc_context_clear_exception(ctx);
            g_clear_object(&hints);
            g_object_unref(ctx);
        }
    }
    g_free(d->message);
    g_free(d);

    return G_SOURCE_REMOVE;
}

/**
 * Passes the message to the script of the frame later on, so that the sender
 * never runs into the receiver.
 */
static void bridge_post(guint64 from, guint64 to, char *message)
{
    Delivery *d = g_new(Delivery, 1);

    d->from    = from;
    d->to      = to;
    d->message = message;
    g_idle_add(deliver, d);
}

static char *arg_string(GPtrArray *args, guint n)
{
    if (n >= args->len || !jsc_value_is_string(g_ptr_array_index(args, n))) {
        return NULL;
    }
    return jsc_value_to_string(g_ptr_array_index(args, n));
}

/* expect(token): the calling frame wants to know the frame that binds to it */
static void bridge_expect(GPtrArray *args, gpointer data)
{
    guint64 caller = *(guint64 *)data, *parent;
    char *token = arg_string(args, 0);

    if (token_valid(token) && g_hash_table_size(bridge.tokens) < MAX_TOKENS
            && !g_hash_table_contains(bridge.tokens, token)) {
        parent  = g_new(guint64, 1);
        *parent = caller;
        g_hash_table_insert(bridge.tokens, token, parent);
        return;
    }
    g_free(token);
}

/* release(token): the calling frame does not wait for a frame to bind */
static void bridge_release(GPtrArray *args, gpointer data)
{
    guint64 caller = *(guint64 *)data, *parent;
    char *token = arg_string(args, 0);

    parent = token ? g_hash_table_lookup(bridge.tokens, token) : NULL;
    if (parent && *parent == caller) {
        g_hash_table_remove(bridge.tokens, token);
    }
    g_free(token);
}

/* bind(token): the calling frame is a child of the frame that expects token */
static void bridge_bind(GPtrArray *args, gpointer data)
{
    guint64 caller = *(guint64 *)data, parent;
    BridgeFrame *frame = bridge_frame(caller);
    guint64 *p;
    char *token = arg_string(args, 0), *message;

    p = token ? g_hash_table_lookup(bridge.tokens, token) : NULL;
    if (p && frame && *p != caller && bridge_frame(*p)) {
        parent        = *p;
        frame->parent = parent;
        message = g_strdup_printf("{\"op\":\"bound\",\"token\":\"%s\",\"id\":\"%" G_GUINT64_FORMAT "\"}",
                token, caller);
        g_hash_table_remove(bridge.tokens, token);
        bridge_post(0, parent, message);
    }
    g_free(token);
}

/* parent(): the id of the frame, this frame is bound to, or an empty string */
static JSCValue *bridge_parent(GPtrArray *args, gpointer data)
{
    BridgeFrame *frame = bridge_frame(*(guint64 *)data);
    char *id = NULL;
    JSCValue *value;

    if (frame && frame->parent) {
        id = g_strdup_printf("%" G_GUINT64_FORMAT, frame->parent);
    }
    value = jsc_value_new_string(jsc_context_get_current(), id ? id : "");
    g_free(id);

    return value;
}

/* send(id, message): passes the message to the parent or a child of the frame */
static void bridge_send(GPtrArray *args, gpointer data)
{
    guint64 caller = *(guint64 *)data, to;
    char *id = arg_string(args, 0), *message = arg_string(args, 1);

    to = id ? g_ascii_strtoull(id, NULL, 10) : 0;
    if (message && strlen(message) <= MAX_MESSAGE && bridge_related(caller, to)) {
        bridge_post(caller, to, message);
        message = NULL;
    }
    g_free(id);
    g_free(message);
}

static void bridge_add_function(JSCContext *ctx, JSCValue *object, const char *name,
        GCallback callback, guint64 id, GType return_type)
{
    guint64 *owner = g_new(guint64, 1);
    JSCValue *function;

    *owner   = id;
    function = jsc_value_new_function_variadic(ctx, name, callback, owner, g_free, return_type);
    jsc_value_object_set_property(object, name, function);
    g_object_unref(function);
}

/**
 * Remembers the frame, that has got a new document, and puts the bridge into
 * the script world of it.
 */
static void on_window_object_cleared(WebKitScriptWorld *world, WebKitWebPage *page,
        WebKitFrame *frame, gpointer user_data)
{
    guint64 id = webkit_frame_get_id(frame);
    BridgeFrame *f = bridge_frame(id);
    JSCContext *ctx;
    JSCValue *object;

    if (world != bridge.world) {
        return;
    }

    if (f) {
        guint64 parent = f->parent;
        char *message;

        /* the old document is gone, so are the relations to it */
        if (f->frame != frame) {
            g_object_unref(f->frame);
            f->frame = g_object_ref(frame);
        }
        f->parent = 0;
        bridge_unbind_children(id);
        g_queue_remove(&bridge.order, f);
        g_queue_push_tail(&bridge.order, f);
        if (parent) {
            message = g_strdup_printf("{\"op\":\"gone\",\"id\":\"%" G_GUINT64_FORMAT "\"}", id);
            bridge_post(0, parent, message);
        }
    } else {
        f        = g_new0(BridgeFrame, 1);
        f->id    = id;
        f->frame = g_object_ref(frame);
        g_hash_table_insert(bridge.frames, &f->id, f);
        g_queue_push_tail(&bridge.order, f);
        bridge_evict_frame();
    }

    ctx = webkit_frame_get_js_context_for_script_world(frame, world);
    if (!ctx) {
        return;
    }
    object = jsc_value_new_object(ctx, NULL, NULL);
    bridge_add_function(ctx, object, "expect", G_CALLBACK(bridge_expect), id, G_TYPE_NONE);
    bridge_add_function(ctx, object, "release", G_CALLBACK(bridge_release), id, G_TYPE_NONE);
    bridge_add_function(ctx, object, "bind", G_CALLBACK(bridge_bind), id, G_TYPE_NONE);
    bridge_add_function(ctx, object, "parent", G_CALLBACK(bridge_parent), id, JSC_TYPE_VALUE);
    bridge_add_function(ctx, object, "send", G_CALLBACK(bridge_send), id, G_TYPE_NONE);
    jsc_context_set_value(ctx, "vimbBridge", object);
    g_object_unref(object);
    g_object_unref(ctx);
}

void ext_bridge_init(void)
{
    bridge.frames = g_hash_table_new_full(g_int64_hash, g_int64_equal, NULL, bridge_frame_free);
    bridge.tokens = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    g_queue_init(&bridge.order);

    bridge.world = webkit_script_world_new_with_name(EXT_BRIDGE_WORLD);
    g_signal_connect(bridge.world, "window-object-cleared",
            G_CALLBACK(on_window_object_cleared), NULL);
}
