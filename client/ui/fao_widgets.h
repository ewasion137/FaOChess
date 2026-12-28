/*
 * FaOChess — Shared UI background, buttons & toast widgets
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_WIDGETS_H
#define FAO_WIDGETS_H

#include "fao_app.h"

void fao_show_toast(fao_app_t *app, const char *msg);
void fao_render_background(fao_app_t *app, sol_cmd_list_t *cmds);
void fao_render_small_btn(sol_cmd_list_t *cmds, sol_font_t *font, sol_rect_t r, const char *label,
                          int32_t sp_fp16, bool primary, bool locked);
void fao_render_toast(fao_app_t *app, sol_cmd_list_t *cmds);
void fao_archive_load(fao_app_t *app);
void fao_archive_append(fao_app_t *app, const char *opponent, char side,
                        const char *result, int32_t moves,
                        const char *moves_uci);

#endif /* FAO_WIDGETS_H */
