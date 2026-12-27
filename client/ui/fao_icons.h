/*
 * FaOChess — Procedural vector UI icons (zero emoji font deps)
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_ICONS_H
#define FAO_ICONS_H

#include "solsticesfg.h"

void fao_draw_lock_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy, int32_t size,
                        sol_color_t col);
void fao_draw_bot_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy, int32_t size, sol_color_t col);
void fao_draw_friend_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy, int32_t size,
                          sol_color_t col);
void fao_draw_globe_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy, int32_t size,
                         sol_color_t col);
void fao_draw_chart_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy, int32_t size,
                         sol_color_t col);

#endif /* FAO_ICONS_H */
