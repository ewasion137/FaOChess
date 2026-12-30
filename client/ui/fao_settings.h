/*
 * FaOChess - Persistent user settings screen
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_SETTINGS_H
#define FAO_SETTINGS_H

#include "fao_app.h"
#include "ui/fao_pieces.h"

typedef struct fao_settings_ui {
    bool initialized;
    char sets[FAO_MAX_PIECE_SETS][64];
    int set_count;
    int set_idx;

    sol_rect_t panel_rect;
    sol_rect_t piece_prev_rect;
    sol_rect_t piece_next_rect;
    sol_rect_t theme_rects[5];
    sol_rect_t font_rects[5];
    sol_rect_t toggle_rects[5];
    sol_rect_t thread_rects[4];
    sol_rect_t depth_rects[4];
    sol_rect_t btn_reset_rect;
    sol_rect_t btn_back_rect;

    sol_spring_t toggle_sp[5];
    sol_spring_t btn_reset_sp;
    sol_spring_t btn_back_sp;
} fao_settings_ui_t;

void fao_settings_defaults(fao_settings_cfg_t *cfg);
void fao_settings_load(fao_settings_cfg_t *cfg);
void fao_settings_save(const fao_settings_cfg_t *cfg);

void fao_settings_init(fao_settings_ui_t *ui, fao_app_t *app);
bool fao_settings_update(fao_settings_ui_t *ui, fao_app_t *app);
void fao_settings_render(const fao_settings_ui_t *ui, fao_app_t *app,
                         const fao_piece_atlas_t *pa, sol_cmd_list_t *cmds);

#endif /* FAO_SETTINGS_H */
