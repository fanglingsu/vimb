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

#ifndef _SETTING_H
#define _SETTING_H

#include <gtk/gtk.h>

#include "main.h"

/* Setting flags for Setting.flags. */
enum {
    FLAG_LIST  = (1<<1),    /* setting contains a ',' separated list of values */
    FLAG_NODUP = (1<<2),    /* don't allow duplicate strings within list values */
};

void setting_init(Client *c);
void setting_snapshot_init(Client *c);
void setting_cleanup(Client *c);
VbCmdResult setting_run(Client *c, char *name, const char *param);
gboolean setting_fill_completion(Client *c, GListStore *store, const char *input);

#endif /* end of include guard: _SETTING_H */
