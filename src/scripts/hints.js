/* Every frame of a page runs this script in an isolated script world. The top
   frame coordinates the hinting. It creates the hints of its own document and
   asks the visible frames within to do the same, each frame reports the data
   of its hints back and is told by the parent what to do with them. Frames of
   different origins can not talk to each other, so the messages pass the bridge
   of the web process extension (vimbBridge), that exists in this script world
   only. It does not show them to the page, so a page can neither read nor forge
   them, and it only passes messages between a frame and its parent. The script
   also finds the field of the page the external editor works on, wherever the
   focus is. */
var hints = Object.freeze((function(){
    'use strict';

    var hints      = [],   /* holds all hint data (hinted element, label, number) of this frame and its subframes */
        docs       = [],   /* hold the affected document with its label container */
        children   = [],   /* holds the subframes that were asked to create hints */
        staleDocs  = [],   /* label containers awaiting removal by a refresh */
        staleHints = [],   /* hinted elements awaiting unmarking by a refresh */
        validHints = [],   /* holds the valid hinted elements matching the filter condition */
        activeHint,        /* holds the active hint object */
        filterText = "",   /* holds the typed text filter */
        filterKeys = "",   /* holds the typed hint-keys filter */
        attr = "vimbhint",
        bridge = typeof vimbBridge === "object" ? vimbBridge : null,
        pending = {},      /* holds the callbacks waiting for a frame to bind to a token */
        seq = 0,           /* makes the tokens differ */
        isTop = window.parent === window,
        active = false,    /* true while hints of this frame are in use */
        listening = false, /* true while the scroll and resize listeners are set */
        creating = false,  /* true while waiting for the subframes to create their hints */
        wait,              /* holds the pending creation of the subframe hints */
        timer = 0,         /* waits for the subframes to create their hints */
        refreshTimer = 0,  /* debounces the rebuilds after scroll or resize */
        epoch = 0,         /* is increased to ignore the answers of an outdated creation */
        deferFollow = false,
        deferFire = false,
        config,
        fields = Object.create(null); /* holds the fields, that are edited in an external editor, by token */

    /* the hint class used to maintain hinted element and labels */
    function Hint() {
        var state = "";
        /* hide hint label and remove coloring from hinted element */
        this.hide = function() {
            var l = this.label,
                e = this.e;
            /* remove hint labels from no more visible hints */
            l.style.display = "none";
            l.setAttribute(attr, "");
            e.setAttribute(attr, "");
            state = "hidden";
        };

        /* marks the element and label of a hint as focused */
        this.focus = function() {
            this.label.setAttribute(attr, "label focus");
            this.e.setAttribute(attr, "hint focus");
            state = "focus";
        };

        /* remove focus mark from hint and label */
        this.unfocus = function() {
            /* do not unfocus hidden hints */
            if (state != "hidden") {
                this.label.setAttribute(attr, "label");
                this.e.setAttribute(attr, "hint");
                state = "visible";
            }
        };

        /* show the hint element colored with the hint label */
        this.show = function() {
            var e = this.e,
                l = this.label,
                text = [];
            if (state != "focus") {
                l.style.display = "";
                l.setAttribute(attr, "label");
                e.setAttribute(attr, "hint");
                state = "visible";
            }

            /* create the label with the hint number/letters */
            if (e instanceof HTMLInputElement) {
                var type = e.type;
                if (type === "checkbox") {
                    text.push(e.checked ? "☑" : "☐");
                } else if (type === "radio") {
                    text.push(e.checked ? "⊙" : "○");
                }
            }
            if (this.showText && this.text) {
                text.push(this.text.substr(0, 20));
            }
            /* use \x20 instead of ' ' to keep this space during js2h.sh processing */
            l.innerText = this.num + (text.length ? ":\x20" + text.join("\x20") : "");
        };

        /* dispatches a mouse event on the hinted element */
        this.mouse = function(name) {
            mouseEvent(this.e, name);
        };

        /* does what the hint mode requires with the hinted element and returns the result */
        this.fire = function() {
            return execute(this.e, false);
        };
    }

    /* Stands for a hint that lives in a subframe. The actions are collected and
     * posted to the frame, that owns the hinted element. */
    function Remote(child, id, data) {
        this.child    = child;
        this.id       = id;
        this.num      = "";
        this.text     = String(data.t);
        this.showText = !!data.st;
        this.src      = String(data.s);
        this.img      = !!data.i;
        this.res      = String(data.r);
    }

    Remote.prototype = {
        hide:    function() {send(this, "h");},
        show:    function() {send(this, "s", this.num);},
        focus:   function() {send(this, "f");},
        unfocus: function() {send(this, "u");},
        mouse:   function(name) {send(this, name === "mouseover" ? "o" : "x");},
        fire:    function() {send(this, "F"); return this.res;}
    };

    /* the actions, that a parent frame can ask to be done with a hint */
    var opmap = {
        h: function(h) {h.hide();},
        s: function(h, num) {h.num = String(num); h.show();},
        f: function(h) {h.focus();},
        u: function(h) {h.unfocus();},
        o: function(h) {h.mouse("mouseover");},
        x: function(h) {h.mouse("mouseout");},
        F: function(h) {h.fire();}
    };

    /* Passes a message to the parent or a child frame, with the bridge of the
     * web process extension. Page scripts can not get at it. */
    function tell(id, msg) {
        try {
            bridge.send(String(id), JSON.stringify(msg));
        } catch (ex) {
        }
    }

    /* the id of the parent frame or an empty string if this frame is not bound */
    function parentId() {
        return bridge ? bridge.parent() : "";
    }

    /* Finds out the ids of the frames of the given windows. The frames are asked
     * to bind to a token, which is the only thing a page can see. The ones
     * without this script never answer, they get null after a short while. */
    function bindFrames(wins, cb, timeout) {
        var ids = [], tokens = [], left = wins.length, timer, done = false;

        function finish() {
            var i;

            if (done) {
                return;
            }
            done = true;
            clearTimeout(timer);
            for (i = 0; i < tokens.length; i++) {
                delete pending[tokens[i]];
                if (ids[i] === null) {
                    bridge.release(tokens[i]);
                }
            }
            cb(ids);
        }

        if (!bridge || !wins.length) {
            cb(wins.map(function() {
                return null;
            }));
            return;
        }

        wins.forEach(function(win, i) {
            var token = "b" + (++seq) + Math.random().toString(36).slice(2, 10);

            ids[i]         = null;
            tokens[i]      = token;
            pending[token] = function(id) {
                ids[i] = id;
                if (--left === 0) {
                    finish();
                }
            };
            bridge.expect(token);
            try {
                win.postMessage({vimbHintsBind: token}, "*");
            } catch (ex) {
            }
        });
        timer = setTimeout(finish, timeout === undefined ? 250 : timeout);
    }

    /* a frame has bound to the token */
    function onbound(token, id) {
        var f = pending[token];

        if (f) {
            delete pending[token];
            f(id);
        }
    }

    /* collects an action for the frame of a remote hint */
    function send(remote, op, arg) {
        remote.child.ops.push([op, remote.id, arg]);
    }

    /* posts the collected actions to the subframes */
    function flush() {
        var i, c;
        for (i = 0; i < children.length; i++) {
            c = children[i];
            if (c.ops.length) {
                tell(c.id, {op: "ops", ops: c.ops});
                c.ops = [];
            }
        }
    }

    /* reports the result of an action, that was not done in the call of the
     * UI process, to this process */
    function notify(res) {
        try {
            window.webkit.messageHandlers.hints.postMessage(res);
        } catch (ex) {
        }
    }

    function onresize() {
        if (isTop) {
            clearTimeout(refreshTimer);
            refreshTimer = setTimeout(refresh, 100);
        } else {
            tell(parentId(), {op: "inval"});
        }
    }

    /* the bridge announced that a child frame got a new document */
    function ongone(id) {
        var i;

        if (!active) {
            return;
        }
        for (i = 0; i < children.length; i++) {
            if (String(children[i].id) === id) {
                onresize();
                return;
            }
        }
    }

    function listen() {
        if (!listening) {
            window.addEventListener("resize", onresize, true);
            window.addEventListener("scroll", onresize, false);
            listening = true;
        }
    }

    /* recreate the hints, that are out of date after a scroll or resize */
    function refresh() {
        var ep = epoch,
            res, sync = true, i;

        flush();
        for (i = 0; i < docs.length; i++) {
            staleDocs.push(docs[i]);
        }
        for (i = 0; i < hints.length; i++) {
            staleHints.push(hints[i]);
        }
        hints      = [];
        docs       = [];
        validHints = [];
        activeHint = undefined;
        filterText = "";
        filterKeys = "";
        wait       = undefined;
        clearTimeout(timer);
        creating   = true;
        create({left: 0, right: 0, top: 0, bottom: 0}, config.maxHints, function() {
            var i, h;

            /* create() bumps epoch once, a clear or restart bumps it again */
            if (ep + 1 !== epoch) {
                return;
            }
            creating = false;
            for (i = 0; i < staleDocs.length; i++) {
                if (staleDocs[i].div.parentNode) {
                    staleDocs[i].div.parentNode.removeChild(staleDocs[i].div);
                }
            }
            for (i = 0; i < staleHints.length; i++) {
                h = staleHints[i];
                if (h.e) {
                    h.e.removeAttribute(attr);
                }
            }
            staleDocs = [];
            staleHints = [];
            res = show(deferFollow);
            deferFollow = false;
            if (deferFire && activeHint) {
                deferFire = false;
                res = fire();
            }
            deferFire = false;
            flush();
            if (!sync && res) {
                notify(res);
            }
        }, Date.now() + 5000);
        sync = false;
    }

    /* creates the hints and shows them, the result is only returned if it is
     * already known, else it is reported later */
    function build(fireLast) {
        var res, sync = true;

        creating = true;
        create({left: 0, right: 0, top: 0, bottom: 0}, config.maxHints, function() {
            creating = false;
            res = show(fireLast || deferFollow);
            deferFollow = false;
            if (deferFire && activeHint) {
                deferFire = false;
                res = fire();
            }
            deferFire = false;
            flush();
            if (!sync && res) {
                notify(res);
            }
        }, Date.now() + 5000);
        sync = false;

        return res;
    }

    function clear(removeListener) {
        var i, j, doc, e, w = window;
        flush();
        for (i = 0; i < children.length; i++) {
            tell(children[i].id, {op: "clear", rm: removeListener ? 1 : 0});
        }
        if (removeListener) {
            if (listening) {
                w.removeEventListener("resize", onresize, true);
                w.removeEventListener("scroll", onresize, false);
                listening = false;
            }
            active      = false;
            deferFollow = false;
            deferFire   = false;
        }
        for (i = 0; i < staleDocs.length; i++) {
            docs.push(staleDocs[i]);
        }
        staleDocs  = [];
        staleHints = [];
        for (i = 0; i < docs.length; i++) {
            doc = docs[i];
            /* find all hinted elements vimbhint 'hint' */
            var res = xpath(doc.doc, "//*[@vimbhint]");
            for (j = 0; j < res.snapshotLength; j++) {
                e = res.snapshotItem(j);
                e.removeAttribute(attr);
            }
            doc.div.parentNode.removeChild(doc.div);
        }
        /* answers of a creation in progress are not wanted anymore */
        epoch++;
        wait = undefined;
        clearTimeout(timer);
        clearTimeout(refreshTimer);
        refreshTimer = 0;
        creating   = false;
        docs       = [];
        hints      = [];
        children   = [];
        validHints = [];
        activeHint = undefined;
        filterText = "";
        filterKeys = "";
    }

    /* Collects the hints of the document of the given window. The offsets are
     * the parts of the window, that are hidden by the parent frames. Returns the
     * visible frames of the document with the offsets to hand over to them. */
    function collect(win, offsets, budget) {
        var frames = [], list, i, rect, f;

        offsets        = {left: offsets.left, right: win.innerWidth - offsets.right, top: offsets.top, bottom: win.innerHeight - offsets.bottom};

        /* checks if given elemente is in viewport and visible */
        function isVisible(e) {
            if (typeof e == "undefined") {
                return false;
            }
            var rect = e.getBoundingClientRect();
            if (!rect ||
                rect.top >= offsets.bottom || rect.bottom <= offsets.top ||
                rect.left >= offsets.right || rect.right <= offsets.left
            ) {
                return false;
            }

            if ((!rect.width || !rect.height) && (e.textContent || !e.name)) {
                var arr   = Array.prototype.slice.call(e.childNodes);
                var check = function(e) {
                    return e instanceof Element
                        && e.style.float != "none"
                        && isVisible(e);
                };
                if (!arr.some(check)) {
                    return false;
                }
            }

            var s = win.getComputedStyle(e, null);
            return s.display !== "none" && s.visibility == "visible";
        }

        var doc       = win.document,
            res       = xpath(doc, config.xpath),
            /* generate basic hint element which will be cloned and updated later */
            labelTmpl = doc.createElement("span"),
            e;

        labelTmpl.setAttribute(attr, "label");

        var containerOffsets = getOffsets(doc),
            offsetX = containerOffsets[0],
            offsetY = containerOffsets[1],
            fragment = doc.createDocumentFragment(),
            label, text, showText, start = hints.length;

        /* collect all visible elements in hints array */
        for (i = 0; i < res.snapshotLength; i++) {
            e = res.snapshotItem(i);
            if (!isVisible(e)) {
                continue;
            }

            rect  = e.getClientRects()[0];
            if (!rect) {
                continue;
            }

            label = labelTmpl.cloneNode(false);

            label.style.display = "none";
            label.style.left    = Math.max(rect.left - 4, 0) + "px";
            label.style.top     = Math.max(rect.top - 4, 0) + "px";

            /* create the hint label with number/letters */
            /* if hinted element is an image - show title or alt of the image in hint label */
            /* this allows to see how to filter for the image */
            text = "";
            showText = false;
            if (e instanceof HTMLImageElement) {
                text     = e.title || e.alt;
                showText = true;
            } else if (e.firstElementChild instanceof HTMLImageElement && /^\s*$/.test(e.textContent)) {
                text     = e.firstElementChild.title || e.firstElementChild.alt;
                showText = true;
            } else if (e instanceof HTMLInputElement) {
                var type = e.type;
                if (type === "image") {
                    text = e.alt || "";
                } else if (e.value && type !== "password") {
                    text     = e.value;
                    showText = (type === "radio" || type === "checkbox");
                }
            } else if (e instanceof HTMLSelectElement) {
                if (e.selectedIndex >= 0) {
                    text = e.item(e.selectedIndex).text;
                }
            } else {
                text = e.textContent;
            }
            /* add the hint class to the hinted element */
            fragment.appendChild(label);
            e.setAttribute(attr, "hint");

            hints.push({
                e:         e,
                label:     label,
                text:      text,
                showText:  showText,
                src:       getSrc(e),
                img:       e instanceof HTMLImageElement,
                __proto__: new Hint
            });

            if (hints.length - start >= budget) {
                break;
            }
        }

        /* append the fragment to the document */
        var hDiv = doc.createElement("div");
        hDiv.setAttribute(attr, "container");
        hDiv.style.position = "fixed";
        hDiv.style.top      = "0";
        hDiv.style.left     = "0";
        hDiv.style.zIndex   = "2147483647";
        hDiv.appendChild(fragment);
        if (doc.body) {
            doc.body.appendChild(hDiv);
        }
        docs.push({
            doc:   doc,
            start: start,
            end:   hints.length - 1,
            div:   hDiv
        });

        /* find the iframe and frame elements to create hints within */
        list = doc.querySelectorAll("iframe,frame");
        for (i = 0; i < list.length; i++) {
            f = list[i];
            if (!f.contentWindow || !isVisible(f)) {
                continue;
            }
            rect = f.getBoundingClientRect();
            frames.push({
                win: f.contentWindow,
                offsets: {
                    left:   Math.max(offsets.left - rect.left, 0),
                    right:  Math.max(rect.right   - offsets.right, 0),
                    top:    Math.max(offsets.top  - rect.top, 0),
                    bottom: Math.max(rect.bottom  - offsets.bottom, 0)
                }
            });
        }

        return frames;
    }

    /* Creates the hints of this frame and asks the visible subframes to do the
     * same. The callback is called, if the hints of all of them are known. */
    function create(offsets, budget, done, deadline) {
        var frames = collect(window, offsets, budget), ep,
            remaining = deadline - Date.now(),
            bindTimeout = 250,
            keep = remaining > 0 && hints.length < budget,
            i, j, c;

        /* clear children, that are no longer candidates of this creation */
        for (i = 0; i < children.length; i++) {
            c = children[i];
            for (j = 0; keep && j < frames.length; j++) {
                if (frames[j].win === c.win) {
                    break;
                }
            }
            if (!keep || j === frames.length) {
                tell(c.id, {op: "clear", rm: 0});
            }
        }

        epoch++;
        if (remaining <= 0 || !frames.length || hints.length >= budget) {
            children = [];
            done();
            return;
        }

        if (!isTop) {
            bindTimeout = Math.max(0, Math.min(250, remaining - 600));
        }

        ep = epoch;
        bindFrames(frames.map(function(f) {
            return f.win;
        }), function(ids) {
            var i, childDeadline;

            /* the hinting was left or restarted in the meantime */
            if (ep !== epoch) {
                return;
            }
            children = [];
            for (i = 0; i < frames.length; i++) {
                /* frames without the script are not hinted */
                if (ids[i] !== null) {
                    children.push({id: ids[i], win: frames[i].win, offsets: frames[i].offsets, ops: [], data: null});
                }
            }
            if (!children.length) {
                done();
                return;
            }
            wait = {epoch: ep, left: children.length, max: budget - hints.length, done: done};
            childDeadline = Date.now() + Math.max(0, deadline - Date.now() - 300);
            children.forEach(function(c) {
                tell(c.id, {op: "create", gen: ep, offsets: c.offsets, mode: config.mode, max: wait.max, deadline: childDeadline});
            });
            /* A frame that does not answer is given up after a while. */
            timer = setTimeout(finishCreate, Math.max(0, deadline - Date.now() - 300));
        }, bindTimeout);
    }

    /* A subframe has told about its hints. */
    function oncreated(child, msg) {
        if (!wait || msg.gen !== wait.epoch || child.data || !Array.isArray(msg.hints)) {
            return;
        }
        child.data = msg.hints.slice(0, wait.max);
        if (--wait.left === 0) {
            finishCreate();
        }
    }

    function finishCreate() {
        var w = wait, i, j, c;

        if (!w) {
            return;
        }
        wait = undefined;
        clearTimeout(timer);

        for (i = 0; i < children.length; i++) {
            c = children[i];
            for (j = 0; c.data && j < c.data.length; j++) {
                hints.push(new Remote(c, j, c.data[j] || {}));
            }
        }
        /* the hint count of all frames is limited */
        if (isTop && hints.length > config.maxHints) {
            for (i = config.maxHints; i < hints.length; i++) {
                hints[i].hide();
            }
            hints.length = config.maxHints;
        }
        w.done();
    }

    /* the hint data a frame reports to its parent */
    function describe() {
        var list = [], i, h;
        for (i = 0; i < hints.length; i++) {
            h = hints[i];
            list.push({
                t:  h.text,
                st: h.showText,
                s:  h.src,
                i:  h.img,
                r:  h.e ? execute(h.e, true) : h.res
            });
        }
        return list;
    }

    /* the parent frame asks to create the hints */
    function oncreate(msg, parent) {
        var offsets = msg.offsets || {},
            deadline = +msg.deadline || 0;

        if (typeof msg.mode !== "string" || msg.mode.length !== 1) {
            return;
        }
        if (deadline > Date.now() + 5000) {
            deadline = Date.now() + 5000;
        }
        /* start from scratch in case the parent did not clear us before */
        clear(false);
        config = modeConfig(msg.mode);
        config.maxHints = ~~msg.max;
        active = true;
        listen();
        create({
            left:   +offsets.left   || 0,
            right:  +offsets.right  || 0,
            top:    +offsets.top    || 0,
            bottom: +offsets.bottom || 0
        }, config.maxHints, function() {
            tell(parent, {op: "created", gen: msg.gen, hints: describe()});
        }, deadline);
    }

    /* the parent frame asks to do something with the hints */
    function onops(list) {
        var i, o;
        if (!Array.isArray(list)) {
            return;
        }
        for (i = 0; i < list.length; i++) {
            o = list[i];
            if (Array.isArray(o) && o[0] === "F" && (!active || !hints[o[1]])) {
                tell(parentId(), {op: "inval"});
                break;
            }
        }
        if (!active) {
            return;
        }
        for (i = 0; i < list.length; i++) {
            o = list[i];
            if (Array.isArray(o) && Object.prototype.hasOwnProperty.call(opmap, o[0]) && hints[o[1]]) {
                opmap[o[0]](hints[o[1]], o[2]);
            }
        }
        flush();
    }

    /* the text field of this frame the user types into, if there is one */
    function focusedField() {
        var a = document.activeElement;

        /* the active element of a frame, that is not focused, is out of date */
        if (a && (isTop || document.hasFocus()) && (a.nodeName === "INPUT" || a.nodeName === "TEXTAREA")) {
            return a;
        }
    }

    /* Does a step of editing a text field in an external editor: "open" tells
     * the UI process the text of the focused field, "lock" disables the field
     * while the editor runs and "close" puts the given text (or none if null)
     * into the field and enables it again. The frame owning the field does it,
     * the others pass the command on to all their subframes. */
    function edit(cmd, token, text) {
        var field, list, wins, i;

        token = String(token);
        if (cmd === "open") {
            if ((field = focusedField())) {
                fields[token] = field;
                notify("EDIT:" + token + ":" + field.value);
                return;
            }
        } else if ((field = fields[token])) {
            if (cmd === "lock") {
                field.disabled = true;
            } else if (cmd === "close") {
                if (typeof text === "string") {
                    field.value = text;
                }
                field.disabled = false;
                field.focus();
                delete fields[token];
            }
            return;
        }

        list = document.querySelectorAll("iframe,frame");
        wins = [];
        for (i = 0; i < list.length; i++) {
            if (list[i].contentWindow) {
                wins.push(list[i].contentWindow);
            }
        }
        bindFrames(wins, function(ids) {
            var j;
            for (j = 0; j < ids.length; j++) {
                if (ids[j] !== null) {
                    tell(ids[j], {op: "edit", cmd: cmd, token: token, text: text === undefined ? null : text});
                }
            }
        });
    }

    /* a window posted a message, that is about to bind this frame to its parent */
    function onmessage(e) {
        var msg = e.data;

        if (bridge && !isTop && e.source === window.parent && msg && typeof msg === "object"
                && typeof msg.vimbHintsBind === "string") {
            bridge.bind(msg.vimbHintsBind);
        }
    }

    /* Handles a message from the bridge. The sender is the id of the frame that
     * sent it, which is only the parent or a child, or empty for the bridge. */
    function recv(from, text) {
        var msg, i;

        try {
            msg = JSON.parse(text);
        } catch (ex) {
            return;
        }
        if (!msg || typeof msg !== "object") {
            return;
        }

        if (from === "") {
            if (msg.op === "bound" && typeof msg.token === "string" && typeof msg.id === "string") {
                onbound(msg.token, msg.id);
            } else if (msg.op === "gone" && typeof msg.id === "string") {
                ongone(msg.id);
            }
        } else if (!isTop && from === parentId()) {
            if (msg.op === "create") {
                oncreate(msg, from);
            } else if (msg.op === "ops") {
                onops(msg.ops);
            } else if (msg.op === "clear") {
                clear(!!msg.rm);
            } else if (msg.op === "edit" && typeof msg.cmd === "string" && typeof msg.token === "string"
                    && (msg.text === null || typeof msg.text === "string")) {
                edit(msg.cmd, msg.token, msg.text);
            }
        } else {
            for (i = 0; i < children.length; i++) {
                if (children[i].id === from) {
                    if (msg.op === "created") {
                        oncreated(children[i], msg);
                    } else if (msg.op === "inval" && active) {
                        onresize();
                    }
                    return;
                }
            }
        }
    }

    function show(fireLast) {
        var res;

        res = showHints(fireLast);
        flush();

        return res;
    }

    function showHints(fireLast) {
        var i, hint, newIdx,
            matcher = getMatcher(filterText);

        /* the hints are not known yet, they are shown if they are created */
        if (creating) {
            deferFollow = deferFollow || fireLast;
            return;
        }

        var hintCount  = 0,
            candidates = [];

        /* Check which hints match to the filter. */
        for (i = 0; i < hints.length; i++) {
            hint = hints[i];
            /* hide hints not matching the text filter */
            if (!matcher(hint.text)) {
                hint.hide();
            } else {
                hintCount++;
                candidates.push(hint);
            }
        }

        /* clear the array of valid hints */
        validHints = [];
        /* Now we can assigne the hint labels and check if hose match. */
        var labeler = config.getHintLabeler(hintCount);
        for (i = 0; i < candidates.length; i++) {
            hint = candidates[i];
            /* assign the new hint number/letters as label to the hint */
            hint.num = labeler();
            /* check for hint-keys filter */
            if (!filterKeys.length || hint.num.indexOf(filterKeys) == 0) {
                hint.show();
                validHints.push(hint);
            } else {
                hint.hide();
            }
        }

        if (fireLast && config.followLast && validHints.length <= 1) {
            focusHint(0);
            return fire();
        }

        /* if the previous active hint isn't valid set focus to first */
        if (!activeHint || validHints.indexOf(activeHint) < 0) {
            return focusHint(0);
        }
    }

    /* Returns a validator method to check if the hint elements text matches */
    /* the given text filter. */
    function getMatcher(text) {
        var tokens = text.toLowerCase().split(/\s+/);
        return function (itemText) {
            itemText = itemText.toLowerCase();
            return tokens.every(function (token) {
                return 0 <= itemText.indexOf(token);
            });
        };
    }

    function getOffsets(doc) {
        var body  = doc.body || doc.documentElement,
            style = body.style,
            rect;

        if (style && /^(absolute|fixed|relative)$/.test(style.position)) {
            rect = body.getClientRects()[0];
            return [-rect.left, -rect.top];
        }
        return [doc.defaultView.scrollX, doc.defaultView.scrollY];
    }

    function focus(back) {
        var idx = validHints.indexOf(activeHint), res;

        /* the hints are not known yet */
        if (creating) {
            return "";
        }

        /* previous active hint not found */
        if (idx < 0) {
            idx = 0;
        }

        if (back) {
            if (--idx < 0) {
                idx = validHints.length - 1;
            }
        } else {
            if (++idx >= validHints.length) {
                idx = 0;
            }
        }
        res = focusHint(idx);
        flush();

        return res;
    }

    function fire() {
        var res;

        if (creating) {
            /* fire as soon as the hints are shown */
            deferFire = true;
            return "";
        }

        if (!activeHint) {
            return "ERROR:";
        }

        /* process form actions like focus toggling inputs */
        res = activeHint.fire();

        if (config.keepOpen) {
            /* reset the hint-keys filter */
            filterKeys = "";

            /* Unfocus the just-fired hint and clear the active marker so the
             * element is not left stuck in the highlighted (focus) state. This
             * lets the user keep selecting further elements in extended (g-)
             * hint mode without a stale green highlight. show(false) then
             * focuses the first hint as a fresh starting point. */
            if (activeHint) {
                activeHint.unfocus();
                activeHint.mouse("mouseout");
            }
            activeHint = undefined;

            show(false);
        } else {
            clear(true);
        }

        return res;
    }

    /* Focus or toggle form fields. With dry only the result is returned, the
     * element is left untouched. */
    function handleForm(e, dry) {
        var tag  = e.nodeName.toLowerCase(),
            type = e.type || "";

        if (tag === "input" || tag === "textarea" || tag === "select") {
            if (type === "radio" || type === "checkbox") {
                if (!dry) {
                    e.focus();
                    e.click();
                }
                return "DONE:";
            }
            if (type === "submit" || type === "reset" || type  === "button" || type === "image") {
                if (!dry) {
                    e.click();
                }
                return "DONE:";
            }
            if (!dry) {
                e.focus();
            }
            return "INSERT:";
        }
        if (tag === "iframe" || tag === "frame") {
            if (!dry) {
                e.focus();
            }
            return "DONE:";
        }
    }

    /* Does what the hint mode requires with the element and returns the result
     * for the UI process. With dry the element is left untouched. */
    function execute(e, dry) {
        var res;

        if (config.handleForm) {
            res = handleForm(e, dry);
        }
        return res || config.action(e, dry);
    }

    /* internal used methods */
    function open(e) {
        /* We call click() in async mode to return as fast as possible. If
         * we don't return immediately, the EvalJS dbus call will probably
         * timeout and cause errors. */
        window.setTimeout(function() {
            var href;
            if ((href = e.getAttribute('href')) && href != '#') {
                window.location.href = href;
            } else {
                e.click();
            }
        }, 0);
    }

    /* set focus on hint with given index valid hints array */
    function focusHint(newIdx) {
        /* reset previous focused hint */
        if (activeHint) {
            activeHint.unfocus();
            activeHint.mouse("mouseout");
        }
        /* get the new active hint */
        if ((activeHint = validHints[newIdx])) {
            activeHint.focus();
            activeHint.mouse("mouseover");

            return "OVER:" + (activeHint.img ? "I:" : "A:") + activeHint.src;
        }
    }

    function mouseEvent(e, name) {
        var evObj = e.ownerDocument.createEvent("MouseEvents");
        evObj.initMouseEvent(
            name, true, true, e.ownerDocument.defaultView,
            0, 0, 0, 0, 0,
            false, false, false, false, 0, null
        );
        e.dispatchEvent(evObj);
    }

    /* retrieves the url of given element */
    function getSrc(e) {
        return e.href || e.src || "";
    }

    function xpath(doc, expr) {
        return doc.evaluate(
            expr, doc, function (p) {return "http://www.w3.org/1999/xhtml";},
            XPathResult.ORDERED_NODE_SNAPSHOT_TYPE, null
        );
    }

    /* the xpath and the action of a hint mode */
    function modeConfig(mode) {
        var prop,
            cfg = {mode: mode},
            /* holds the xpaths for the different modes */
            xpathmap = {
                otY:     "//*[@href] | //*[@onclick or @tabindex or @class='lk' or @role='link' or @role='button'] | //input[not(@type='hidden' or @disabled or @readonly)] | //textarea[not(@disabled or @readonly)] | //button | //select | //summary",
                k:       "//div",
                e:       "//input[not(@type) or @type='text'] | //textarea",
                iI:      "//img[@src]",
                OpPsTxy: "//*[@href] | //img[@src and not(ancestor::a)] | //iframe[@src]"
            },
            /* holds the actions to perform on hint fire */
            actionmap = {
                k:          function(e, dry) {if (!dry) {e.remove();} return "DONE:";},
                ot:         function(e, dry) {if (!dry) {open(e);} return "DONE:";},
                eiIOpPsTxy: function(e) {return "DATA:" + getSrc(e);},
                Y:          function(e) {return "DATA:" + (e.textContent || "");}
            };

        /* handle forms only useful when there are form fields in xpath */
        /* don't handle form for Y to allow to yank form filed content */
        /* instead of switching to input mode */
        cfg.handleForm = ("eot".indexOf(mode) >= 0);

        for (prop in xpathmap) {
            if (prop.indexOf(mode) >= 0) {
                cfg.xpath = xpathmap[prop];
                break;
            }
        }
        for (prop in actionmap) {
            if (prop.indexOf(mode) >= 0) {
                cfg.action = actionmap[prop];
                break;
            }
        }

        return cfg;
    }

    function _labeler(keys, sameLength) {
        var kl  = keys.length,
            /* Avoid don't consider the hint keys to be numeric in case the */
            /* hintKeys='0' to avoid endless loop by attempt to use next */
            /* hintKey char later. */
            num = (keys[0] == '0' && kl > 1) ? 1 : 0,
            sl  = sameLength;

        return function (count) {
            /* if hint keys starts with '0' count from 1 instead of 0 */
            var hcount = num,
                offset = 0;

            function getMaxHintOfLen(len) {
                return (len > 0) ? ((kl - num) ** len) : 0;
            }

            /* We can generate same length label if there is only one hint key */
            /* except in case there is only one hint. But we don't need to */
            /* handle this. */
            if (sl && kl > 1) {
                if (num) {
                    offset = 1;
                    /* increase starting point of hint numbers until there are */
                    /* enough available numbers */
                    while (offset * (kl - 1) < count) {
                        offset *= kl;
                    }
                    offset--;
                } else {
                    var val, labellen = 0, res = 0;
                    /* Find hint string length to describe all hints with same length. */
                    while ((val = getMaxHintOfLen(labellen)) < count) {
                        labellen++;
                        res += val;
                    }
                    /* the offset-th hint string is the first one to use */
                    offset = res;
                }
            }
            return function () {
                /* Start on second hint key in incase of numeric hints. */
                var res = [],
                    n   = hcount + offset;
                do {
                    res.push(keys[n % kl]);
                    n  = ~~(n / kl);
                    if (!num) {
                        n--;
                    }
                } while (n - num >= 0);
                hcount++;

                return res.reverse().join("");
            };
        };
    }

    window.addEventListener("message", onmessage, false);

    /* the api */
    return {
        recv: recv,
        init: function(mode, keepOpen, maxHints, hintKeys, followLast, keysSameLength) {
            config = modeConfig(mode);
            config.maxHints       = maxHints;
            config.keepOpen       = keepOpen;
            config.hintKeys       = hintKeys;
            config.followLast     = followLast;
            config.keysSameLength = keysSameLength;
            config.getHintLabeler = _labeler(hintKeys, keysSameLength);

            active = true;
            listen();

            return build(true);
        },
        filter: function(text) {
            /* remove previously set hint-keys filters to make the filter */
            /* easier to understand for the users */
            filterKeys = "";
            filterText = text || "";
            return show(true);
        },
        update: function(n) {
            var pos;
            /* delete last hint-keys filter digit */
            if (null === n && filterKeys.length) {
                filterKeys = filterKeys.slice(0, -1);
                return show(false);
            }
            if ((pos = config.hintKeys.indexOf(n)) >= 0) {
                filterKeys = filterKeys + n;
                return show(true);
            }
            return "ERROR:";
        },
        clear: clear,
        fire:  fire,
        focus: focus,
        edit:  edit,
    };
})());
