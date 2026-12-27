/*
 * FaOChess — Main menu & bot setup screens
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_MENU_H
#define FAO_MENU_H

#include "fao_app.h"

void fao_menu_init(fao_app_t *app);
void fao_menu_update(fao_app_t *app);
void fao_menu_render(fao_app_t *app, sol_cmd_list_t *cmds);

#endif /* FAO_MENU_H */
