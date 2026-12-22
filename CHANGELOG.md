# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
* Add `:set var&` to reset a setting to the value it had after the config file
  and `--cmd` were processed, so an `:autocmd` can restore values changed for
  specific pages (#124)
* Hinting now also works within frames out of other origins than the page. The
  hints script runs in all frames and the frames talk to each other through
  the web process extension, not by messages the page can see, so the same
  origin policy stays in place (#125)
* The external editor (`;e` hints and `CTRL-T` in input mode) also works for
  text fields within frames out of other origins than the page (#125)

### Changed
* The `--cmd` option commands are now run for every tab, not only the first one
  (#124)
* Ex commands that take no bang, like `:nmap!`, now fail with the error `No !
  allowed after nmap` instead of taking the `!` as the first argument
* The `:register` list no longer shows the upper case registers `A-Z`, which
  never held anything. Writing to `"A` still appends to register `a`, and
  reading `"A` (like `"Ap`) now returns the content of `a` instead of nothing

### Removed
* Removed the `-e, --embed` commandline option and the `FEATURE_NO_XEMBED`
  define: GTK4 has no XEmbed support (GtkPlug/GtkSocket), the option only
  parsed a window id that was never used

### Fixed
* Reading a register with an empty name no longer reads past the register list
* The hint labels and the hinted elements are styled. The hint style sheet was
  injected with author level, which WebKitGTK does not apply (#125)
* Appending or prepending a value that is already in a list setting without
  duplicates (like `spell-checking-languages`) no longer replaces the whole
  list by that value
* The `''` and `m'` mark commands work again: `''` jumps back to the position
  before the last jump and `m'` stores the current position there

## [4.1.0]

### Added
* Normal mode `{count}gt` switches to the tab with the given number, counted
  from 1
* Add setting `show-tabs` to control the tab bar visibility: `always` (default),
  `auto` (only if more than one tab is open) or `never`
* Add setting `tabbar-position` to place the tab bar at the `top` (default),
  `bottom`, `left` or `right`, so tabs can be shown as a vertical column (#836)

### Changed
* Document in the manpage that a blank window on systems without working
  OpenGL/Vulkan is not fixed by `hardware-acceleration-policy=never` and can be
  worked around with `GDK_DISABLE=gl,egl,glx,vulkan`, `GSK_RENDERER=cairo` or
  `WEBKIT_DISABLE_DMABUF_RENDERER=1` (#839). `ondemand` is documented as an
  alias of `always`
* Removed documentation of the environment variables `VIMB_WIN_ID` and
  `VIMB_XID` for shell commands: they have not been set since the switch to
  GTK4, which dropped XEmbed support
* Removed ex command `:tabprevious`, use `:tabprev`
* Use webkit's built-in user-agent as default for setting `user-agent`

### Fixed
* Fixed `:augroup end` and deleting the current autocmd group switching to the
  most recently created group instead of the default one, which could leave a
  dangling current group after deleting it
* Fixed shell command injection through the download URL when the external
  `download-command` was used: `%s` is now substituted after the command is
  split; for `sh -c` scripts the URL is passed as positional parameter `$1`
  and `%s` is replaced by `"$1"`, so `%s` must not be quoted in the script
* Fixed leaks of the user content manager per tab and of script message values
  on every scroll and focus message
* Fixed hint filter text with quotes breaking out of the JavaScript string
* Fixed a stale message timer that could fire on a closed tab
* Fixed wrong hex digits for non-ASCII keys in the showcmd area
* Do not drop characters of the escaped string when exceptions are given to
  `util_strescape`, pass the excepted characters through unescaped
* Do not freeze the browser when the web process or the clipboard owner does not
  answer: synchronous script evaluation and clipboard reads give up after a
  timeout, and a tab is not freed while such a wait is running
* Fix crash when a tab is closed while view-source (`gf`) or a deferred input
  cleanup is still pending
* Do not lose history entries written by another instance while the history
  file is rewritten
* Fix the last bookmark being dropped by `:bookmark-remove` and wrong or empty
  entries from the queue when the file has no trailing newline
* Fix memory leaks and out-of-bounds reads in setting handling, key mapping,
  shortcut parsing, normal mode and the webextension JavaScript evaluation
* Fix crashes when a tab with running downloads is closed forcibly
* Do not interpret protocol handler and `editor-command` templates as printf
  format strings and pass the URI to handlers as a single argument
* Show the sanitized URI without credentials when hovering links
* Do not abort the browser when writing a file fails
* Fixed crash (use-after-free) when closing a tab with a mapping like
  `nmap <C-w> :tabclose<CR>`: the client was freed while the key mapping was
  still processing it. Closed clients are now freed from the main loop (#841)
* Fixed crash when a pending `hint-timeout` fired on a tab that was closed
  in the meantime
* Fixed `:q!` and `:quita!` not closing tabs with running downloads
* Fixed `<C-R>{reg}` in command mode inserting the register name as text instead
  of the register content (#838)
* Fixed crash (use-after-free) after closing a tab: the key map timeout timer
  was never stopped and kept firing on the freed client
* Fixed use-after-free / crash when closing the focused tab with `:tabclose`.
  The command history and `:` register were saved after the command executed,
  so closing the current tab first freed the client before the write.
  Also fixed a secondary use-after-free in the command-line activation handler
* Fix `g;{mode}` extended hinting opens links in background tabs
* Fixed segfault when opening a new tab via `window.open()` / `target="_blank"`
* Fixed spurious `webkit_find_controller_search_finish` CRITICAL assertion when
  dragging elements or navigating while no search was active. The call is now
  skipped unless a search is actually in progress.
* Fixed `make sandbox` and `make runsandbox` to respect the configured PREFIX
  from config.mk instead of hardcoding /usr. The sandbox tree now mirrors the
  user's configured prefix layout (e.g. sandbox/usr/local/bin/vimb with the
  default PREFIX=/usr/local), fixing the "Cannot access web extension" crash on
  sandbox builds with a non-/usr PREFIX. Closes #746.
* Fixed `Source ID was not found when attempting to remove it` CRITICAL and
  possible abort when dragging elements across the tab bar. The map and input
  box timeouts were removing their own already-destroyed source ids when the
  timeout fired mid-drag. The source id is now cleared before the timeout
  callback re-enters the handler. #823.
* Fixed build failure with gtk >= 4.24 which rejects the direct include of
  `<gdk/gdkkeysyms.h>` when `GTK_DISABLE_SINGLE_INCLUDES` is defined (set in
  config.mk). `src/map.c` now includes `<gdk/gdk.h>`; the unused keysym includes
  in `src/normal.c` and `src/hints.c` were dropped. Thanks to username-generic, #840.
* Fixed CTRL-Click and Middle-Click on links opening a new window instead
  of a new tab. Links with `target="_blank"` now open in a new tab as
  well, and all of these load into the current tab when
  `prevent-newwindow` is set. #833.

## [4.0.0]
### Added
* `FEATURE_NO_TABS` in src/config.h to allow the user to compile vimb without
  tab support - which is useful in when the tabs are handles by the
  windowmanager
* Native tab support within a single window. New normal mode commands:
  * `gt` - go to next tab
  * `gT` - go to previous tab
  * `g0` - go to first tab
  * `g$` - go to last tab
* New ex commands for tab management:
  * `:tabclose` - close current tab
  * `:tabnext` - switch to next tab
  * `:tabprev` / `:tabprevious` - switch to previous tab
  * `:tabfirst` - switch to first tab
  * `:tablast` - switch to last tab
* New `:quitall` (`:quita`) command to close all tabs and quit the browser.
  Supports `!` bang to force quit even with running downloads.
* Setting `media` to enable/disable all media support. Useful on systems where
  GStreamer is not fully configured or to prevent crashes from missing plugins.

### Changed
* Migrated from GTK3 to GTK4
* Migrated from WebKitGTK 4.1 to WebKitGTK 6.0
* Replaced D-Bus IPC by WebKit provided IPC (WebKitUserMessage)
* Replaced deprecated GtkListStore/GtkTreeView completion with
  GListStore/GtkListView for GTK4 compatibility
* `:tabopen` now opens in a new tab instead of a new window
* `gH`, `U`, `P` commands now open in a new tab instead of a new window
* `;t` and `;I` hint modes now open in a new tab instead of a new window
* Ctrl-Click and Middle-Click now open links in a new tab instead of a new window
* Applied smooth scrolling to all scroll commands too - thanks to Doxnit

### Fixed
* Fixed memory leaks in various functions:
  * `util_build_path()` - leaked result from `g_get_current_dir()`
  * `vb_register_add()` - leaked result from `g_strjoin()`
  * `shortcut_free()` - leaked `sc->fallback` string
  * `map_delete()` - leaked `lhs` string from `convert_keys()`
  * `vimb_setup()` - leaked results from `util_get_data_dir()` and `util_get_cache_dir()`
  * `hint_function_check_result()` - leaked `value` string from `g_variant_get()`
  * `input_open_editor()` - leaked `text` and `id` strings from `g_variant_get()`
  * Client cleanup functions - leaked `hit_test_result`, `uri`, and `title`
* Fixed JavaScript error "Can't find variable: vimb_input_mode_element" when
  pressing `i` in normal mode before entering input mode
* Fixed deprecated `webkit_web_page_get_main_frame()` usage in webextension by
  using `WebKitScriptWorld` "window-object-cleared" signal to cache frame references

### Removed
* Removed X-Embed support as this is not supported by GTK4

Following settings were removed from the man page documentation as they are
deprecated and removed in WebKitGTK 6.0.

1. accelerated-2d-canvas (bool) `enable-accelerated-2d-canvas` deprecated in WebKitGTK 6.0
2. dns-prefetching (bool) `enable-dns-prefetching` deprecated and does nothing
3. frame-flattening (bool) `enable-frame-flattening` deprecated in WebKitGTK 6.0
4. hyperlink-auditing (bool) `enable-hyperlink-auditing` deprecated and does nothing
5. offline-cache (bool) `enable-offline-web-application-cache` deprecated and does nothing
6. plugins (bool) `enable-plugins` deprecated and removed in WebKitGTK 6.0
7. xss-auditor (bool) `enable-xss-auditor` deprecated and removed in WebKitGTK 6.0

## [3.7.1]
### Added
* Allow special keys to be escaped in mappings using `\`. For example, `\<C-R>`
  represents the key sequence `<`, `C`, `-`, `R`, `>`.
* Add `<Bslash>` as an alias for `\` in mappings. For example, `<Bslash><C-R>`
  represents the key sequence `\` followed by CTRL-R.
* Fixes crash of webextension on pages with cross-origin iframes
### Changed
* Reworked communication between main process and webextension
* Replaced deprecated DOM API by JavaScript snippets

## [3.7.0] - 2023-06-19
### Added
* The new env variable `$VIMB_SELECTION` is set to the current selected text
  whenever a `shellcmd` is run #592.
* Allow to push link url to queue by `<S-LeftMouse>` #610.
* Allow to decide if html5 notfication are allowed #651. New setting
  `notification=[ask,always,never]` added.
* Add new env `VIMB_WIN_ID` var for `:shellcmd` which holds the own window id.
* Focus last focused input elemnt on page via `i` - or first found element if
  none was focused before.
* Completion with bookmarked urls for `:qpush` and `qunshift`.
* Setting `scroll-multiplier` to allow for faster scrolling by mouse wheel.
* Setting `intelligent-tracking-prevention` to enable WebKit's Intelligent
  Tracking Prevention (ITP).
* Setting `javascript-enable-markup` to disable js markup instead of disabling
* Setting `status-bar-show-settings` to enable showing indicators to currently
  applied setting. Can be configured via config.h file.
  ```
  #define COOKIE GET_CHAR(c, "cookie-accept")
  #define STATUS_VARAIBLE_SHOW "%c%c%c%c%c%c%c%c", \
    CHAR_MAP(COOKIE, "always", 'A', CHAR_MAP(COOKIE, "origin", '@', 'a')), \
    GET_BOOL(c, "dark-mode") ? 'D' : 'd', \
    vb.incognito ? 'E' : 'e', \
    GET_BOOL(c, "images") ? 'I' : 'i', \
    GET_BOOL(c, "html5-local-storage") ? 'L' : 'l', \
    GET_BOOL(c, "stylesheet") ? 'M' : 'm', \
    GET_BOOL(c, "scripts") ? 'S' : 's', \
    GET_BOOL(c, "strict-ssl") ? 'T' : 't'
  ```
  JavaScript in general.
* Allow to push link url to queue by `Shift-LeftMouse`.
* New hint mode `;k` do remove hinted elements like advertisement from DOM.
* Allow to map `<PageUp>` and `<Pagedown>` keys.
### Changed
* Modes some files from `$XDG_CONFIG_HOME/vimb` into `$XDG_DATA_HOME/vimb` #582.
  Following files are affected `bookmark`, `closed`, `command`, `config`,
  `cookies.db`, `history`, `queue` and `search`.
  Existing files could be moved to the new location by
  ```
  mv $XDG_CONFIG_HOME/vimb/{bookmark,closed,command,cookies.db,history,queue,search} \
      $XDG_DATA_HOME/vimb

  # and same for existing profiles
  mkdir $XDG_DATA_HOME/vimb/<ProfileName>
  mv $XDG_CONFIG_HOME/vimb/<ProfileName>/{bookmark,closed,command,cookies.db,history,queue,search} \
      $XDG_DATA_HOME/vimb/<ProfileName>
  ```
* Dependency moved to webkit-gtk 4.1 and libsoup 3.0
### Fixed
* Fixed ignored last line in config file if this line did not end in newline.
* Fixed crash in normal_focus_last_active (Thanks to Maxime Coste)
* Fixed hint keys going to webview if the hinted element had no src-attribut
  (thanks to Maxime Coste)
* Fixed erro in hinting on gitlab which caused the hints to have ho labels #659.
* Prevent possible use after free in autocmd processing.
### Removed
* Expansion of `%` to the current opened URI for `:shellcmd` was removed
  because it breaks the `x-hint-command` with URIs containing '%'. But it is
  still possible to use `$VIMB_URI` for the `:shellcmd` which has the same
  effect.

## [3.6.0] - 2020-01-02
### Added
* `:cleardata [listOfDataTypes] [timeSpan]` command to clear various types of
  stored website data modified in the last _timeSpan_.
* Setting `hint-match-element` to allow to disable the hinting to filter hints
  by the elements text content. This is useful if 'hint-keys' are set the
  chars instead of numbers.
* New autocmd event `LoadStarting` to run auto commands before the first page
  content is loaded (Thanks to Patrick Steinhardt).
* Setting `geolocation` with values ('ask', 'always' and 'never') to allow the
  user to permit or disable geolcation requests by default (Thanks to Alva).
* Setting `dark-mode` to switch the webview into dark mode, which might be
  picked up by pages media query to setup dark styling (Thanks to Alva).
* Option `--cmd, -C` to run ex commands on startup.
### Changed
### Fixed
### Removed
* `:clearcache` was removed in favor of more advanced `:cleardata` command.
  The previous behaviour of `:clearcache` could be replaces by
  `:cleardata memory-cache,disk-cache`.

## [3.5.0] - 2019-07-29
### Added
* Add external download command #543 #348.
* Added ephemeral mode by new option `--incognito` #562.
### Changed
* Hinting shows the current focused elements URI in the statusbar.
* Show error if printing with `:hardcopy` fails #564.
### Fixed
* Fixed compilation if source is not in a git repo (Thanks to Patrick Steinhardt).
* Fixed partial hidden hint labels on top of screen.
* Fix segfault on open in new tabe from context menu #556.
* Fix "... (null)" shown in title during url sanitization.
### Removed
* Setting `private-browsing` was removed in favor of `--incognito` option.

## [3.4.0] - 2019-03-26
### Added
* Allow to show video in fullscreen, without statusbar and inputbox, if requested.
* Added option `--no-maximize` to no start with maximized window #483.
* New setting `prevent-newwindow` to enforce opening links into same window
  even if they are crafted by `target="_blank"` or using `window.open(...)` #544.
### Changed
* Increased min required webkit version to 2.20.x.
* Use man page date instead of build date ot make reproducible builds.
* URLs shown on statusbar and title are now shown as punicode if they contain
  homographs.
### Fixed
* Fix out-of-bounds buffer access in parse_command (Thanks to Sören Tempel) #529.
* Fixed none shown hint labels by Content-Security-Policy headers #531.
* Fixed segfault on JavaScript `window.close()` call #537.
* Fixed no char inserted in input mode after timeout and imap/inoremap
  candidate #546.

## [3.3.0] - 2018-11-06

### Added
* Allow to change following webkit settings during runtime
  * allow-file-access-from-file-urls
  * allow-universal-access-from-file-urls
* Added `#define CHECK_WEBEXTENSION_ON_STARTUP 1` to config.def.h to enable
  checks during runtime if the webextension file could be found. Hope that
  this helps user to fix compile/installation issues easier.
* Re-Added support for page marks to jump around within long single pages by
  using names marks.
  Set a marks by `m{a-z}` in normal mode. Jump to marks by `'{a-z}`.
* Re-Added `gf` to show page source (Thanks to Leonardo Taccari) #361.
  Webkit2 does not allow to show the page in the source view mode so the `gf`
  writes the HTML to a temporary files and opens it in the editor configured
  by `:set editor-command=...`
### Changed
* New created files in `$XDG_CONFIG_HOME/vimb` are generated with `0600`
  permission to prevent cookies be observed on multi users systems. Existing
  files are not affected by this change. It's a good advice to change the
  permission of all the files in `$XDG_CONFIG_HOME/vimb` to `0600` by
  hand.
### Fixed
* Fixed missing dependency in Makefile which possibly caused broken builds
  (Thanks to Patrick Steinhardt).
* Fixed weird scroll position values shown in scroll indicator on some pages #501.
* Fixed wrong hint label position on xkcd.com #506.
* Fixed wrong hint label position in case of hints within iframes.

## [3.2.0] - 2018-06-16

### Added
* Allow basic motion commands for hinting too.
* Show the numbers of search matches in status bar.
* Show dialog if the page makes a permission request e.g. geolocation to allow
  the user to make a decision.
* new Setting `show-titlebar` to toggle window decorations.

### Changed
* Use sqlite as cookie storage #470 to prevent cookies lost on running many
  vimb instances.
* Start vimb with maximized window #483.
* Hints are now styled based on the vimbhint attributes. The old additional set
  classes are not set anymore to the hints. So customized css for the hints have
  to be adapted to this.
* Element ID is stored in case the editor was spawned. So it's now possible to
  start the editor, load another page, come back and paste the editor contents
  (thanks to Sven Speckmaier).

### Fixed
* Fixed none cleaned webextension object files on `make clean`.
* Remove none used gui styling for completion.

### Removed
* Removed webkit1 combat code.

## [3.1.0] - 2017-12-18

### Added

* Added completion of bookmarked URIs for `:bmr` to allow to easily remove
  bookmarks without loading the page first.
* Refresh hints after scrolling the page or resizing the window which makes
  extended hint mode more comfortable.
* Reintroduce the automatic commands from vimb2. An automatic command is
  executed automatically in response to some event, such as a URI being opened.

### Changed

* Number of webprocesses in no longer limited to one.
* Treat hint label generation depending on the first hint-key char.
  If first char is '0' generate numeric style labels else the labels start with
  the first char (thanks to Yoann Blein).
  * `hint-keys=0123` -> `1 2 3 10 11 12 13`
  * `hint-keys=asdf` -> `a s d f aa as ad af`
* Show versions of used libs on `vimb --bug-info` and the extension directory
  for easier issue investigation.
* During hinting JavaScript is enabled and reset to it's previous setting after
  hinting is done might be security relevant.
* Allow extended hints mode also for open `g;o` to allow the user to toggle
  checkboxes and radiobuttons of forms.
* Rename `hint-number-same-length` into `hint-keys-same-length` for consistency.
* Search is restarted on pressing `n` or `N` with previous search query if no
  one was given (thanks to Yoann Blein).

### Fixed

* Deduced min required webkit version 2.16.x -> 2.8.x to compile vimb also on
  older systems.
* Fixed undeleted desktop file on `make uninstall`.
* Fixed window not redrawn properly in case vimb was run within tabbed.
* Fixed cursor appearing in empty inputbox on searching in case a normal mode
  command was used that switches vimb into command mode like 'T' or ':'.
* Fixed hint labels never started by the first char of the 'hint-keys'.
* Fixed items where added to history even when `history-max-items` is set to 0
  (thanks to Patrick Steinhardt).
* Fixed hinting caused dbus timeout on attempt to open URI with location hash.
* Fixed wrong scroll position shown in the right of the statusbar on some pages.
* Fixed vimb keeping in normal mode when HTTP Authentication dialog is shown.
* Fixed password show in title bar and beeing written to hisotry in case the
  pssword was given by URI like https://user:password@host.tdl.

## [3.0-alpha] - 2017-05-27

### Changed

* completely rebuild of vimb on webkit2 api.
* Syntax for the font related gui settings has be changed.
  Fonts have to be given as `[ font-style | font-variant | font-weight | font-stretch ]? font-size font-family`
  Example `set input-font-normal=bold 10pt "DejaVu Sans Mono"` instead of
  previous `set input-fg-normal=DejaVu Sans Mono Bold 10`
* Renames some settings to consequently use dashed setting names. Following
  settings where changed.
  ```
  previous setting - new setting name
  --------------------------------------
  cursivfont       - cursiv-font
  defaultfont      - default-font
  fontsize         - font-size
  hintkeys         - hint-keys
  minimumfontsize  - minimum-font-size
  monofont         - monospace-font
  monofontsize     - monospace-font-size
  offlinecache     - offline-cache
  useragent        - user-agent
  sansfont         - sans-serif-font
  scrollstep       - scroll-step
  seriffont        - serif-font
  statusbar        - status-bar
  userscripts      - user-scripts
  xssauditor       - xss-auditor
  ```

### Removed

* There where many features removed during the webkit2 migration. That will
  hopefully be added again soon.
  * auto-response-headers
  * autocommands and augroups
  * external downloader
  * HSTS
  * kiosk mode
  * multiple ex commands on startup via `--cmd, -C`
  * page marks
  * prevnext
  * showing page source via `gF` this viewtype is not supported by webkit
    anymore.
  * socket support

---

## [2.12] - 2017-04-11

### Added

* Queueing of key events - fixes swallowed chars in case of some imap bindings
  #258 (thanks to Michael Mackus)
* Allow to disable xembed by `FEATURE_NO_XEMBED` to compile on wayland only
  platforms (thanks to Patrick Steinhardt)
* Custom default_zoom setting disables HIGH_DPI logic (thanks to Robert Timm)
* Allow link activation from search result via `<CR>` #131

### Changed

* Allow shortcuts without parameters #329
* Write soup cache to disk after each page load to allow other instances to
  pick this up.
* Use the beginning position of links for hinting (thanks to Yutao Yuan)

### Fixed

* Fix path expansion to accept only valid POSIX.1-2008 usernames (thanks to
  Manzur Mukhitdinov)
* Fix default previouspattern (thanks to Nicolas Porcel)

## [2.11] - 2015-12-17

### Added

* Added hint-number-same-length option
* VERBOSE flag to Makefile to toggle verbose make on
* `<Esc>` removes selections in normal mode
* Support for multiple configuration profiles. New parameter `-p` or
  `--profile`
* Adds support for contenteditable attribute as input mode trigger
  [#237](https://github.com/fanglingsu/vimb/issues/237)
* Added `^` as normal mode alias of `0`
  [#236](https://github.com/fanglingsu/vimb/issues/236)
* Added :source command to source a config file
* Added path completion for :save command too
* Added closed-max-items option to allow to store more than one closed page

### Changed

* Set only required CFLAGS
* Replaced `-Wpedantic` with `-pedantic` CFLAGS for older gcc versions
* Check for focused editable element as soon as possible
* Do not blur the focused element after alt-tabbing
* Show typed text as last completion entry to easily change it
  [#253](https://github.com/fanglingsu/vimb/issues/253)

### Fixed

* Fixed [#224](https://github.com/fanglingsu/vimb/issues/224): Wrong URL and
  titles shown in case one or more pages could not be loaded.
* Fixed Makefile install target using -D
* Fixed [#232](https://github.com/fanglingsu/vimb/issues/232): Fixed misplaced
  hint labels on some sites
* Fixed [#235](https://github.com/fanglingsu/vimb/issues/235): Randomly reset
  cookie file
* Fixed none POSIX `echo -n` call

[Unreleased]: https://github.com/fanglingsu/vimb/compare/4.1.0...master
[4.1.0]: https://github.com/fanglingsu/vimb/compare/4.0.0...4.1.0
[4.0.0]: https://github.com/fanglingsu/vimb/compare/3.7.0...4.0.0
[3.7.1]: https://github.com/fanglingsu/vimb/compare/3.7.0...3.7.1
[3.7.0]: https://github.com/fanglingsu/vimb/compare/3.6.0...3.7.0
[3.6.0]: https://github.com/fanglingsu/vimb/compare/3.5.0...3.6.0
[3.5.0]: https://github.com/fanglingsu/vimb/compare/3.4.0...3.5.0
[3.4.0]: https://github.com/fanglingsu/vimb/compare/3.3.0...3.4.0
[3.3.0]: https://github.com/fanglingsu/vimb/compare/3.2.0...3.3.0
[3.2.0]: https://github.com/fanglingsu/vimb/compare/3.1.0...3.2.0
[3.1.0]: https://github.com/fanglingsu/vimb/compare/3.0-alpha...3.1.0
[3.0-alpha]: https://github.com/fanglingsu/vimb/compare/2.12...3.0-alpha
[2.12]: https://github.com/fanglingsu/vimb/compare/2.11...2.12
[2.11]: https://github.com/fanglingsu/vimb/compare/2.10...2.11
