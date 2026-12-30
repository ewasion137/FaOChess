/*
 * FaOChess - Persistent user settings screen
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui/fao_settings.h"
#include "ui/fao_theme.h"
#include "ui/fao_widgets.h"

#define FAO_CFG_FILE "faochess.cfg"

static const char *const k_font_names[5] = {
    "Inter", "Roboto", "Noto Sans", "JB Mono", "Lora"
};
static const char *const k_toggle_names[5] = {
    "Animations", "Coordinates", "Move hints", "Premoves", "Auto-Queen"
};
static const int32_t k_thread_vals[4] = {1, 2, 4, 8};
static const int32_t k_depth_vals[4] = {10, 12, 14, 16};

void fao_settings_defaults(fao_settings_cfg_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->piece_set, sizeof(cfg->piece_set), "cburnett");
    cfg->board_theme = 0;
    cfg->font_idx = 0;
    cfg->animations = true;
    cfg->show_coords = true;
    cfg->show_hints = true;
    cfg->allow_premove = true;
    cfg->auto_queen = false;
    cfg->sf_threads = 2;
    cfg->review_depth = 12;
}

void fao_settings_load(fao_settings_cfg_t *cfg) {
    FILE *fp;
    char line[256];
    fao_settings_defaults(cfg);
    fp = fopen(FAO_CFG_FILE, "r");
    if (fp == NULL) {
        return;
    }
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *eq = strchr(line, '=');
        char *nl;
        if (eq == NULL) {
            continue;
        }
        *eq = '\0';
        nl = strpbrk(eq + 1, "\r\n");
        if (nl != NULL) {
            *nl = '\0';
        }
        if (strcmp(line, "piece_set") == 0 && eq[1] != '\0') {
            snprintf(cfg->piece_set, sizeof(cfg->piece_set), "%s", eq + 1);
        } else if (strcmp(line, "board_theme") == 0) {
            cfg->board_theme = fao_clamp_i32(atoi(eq + 1), 0, 4);
        } else if (strcmp(line, "font_idx") == 0) {
            cfg->font_idx = fao_clamp_i32(atoi(eq + 1), 0, 4);
        } else if (strcmp(line, "animations") == 0) {
            cfg->animations = (atoi(eq + 1) != 0);
        } else if (strcmp(line, "show_coords") == 0) {
            cfg->show_coords = (atoi(eq + 1) != 0);
        } else if (strcmp(line, "show_hints") == 0) {
            cfg->show_hints = (atoi(eq + 1) != 0);
        } else if (strcmp(line, "allow_premove") == 0) {
            cfg->allow_premove = (atoi(eq + 1) != 0);
        } else if (strcmp(line, "auto_queen") == 0) {
            cfg->auto_queen = (atoi(eq + 1) != 0);
        } else if (strcmp(line, "sf_threads") == 0) {
            cfg->sf_threads = fao_clamp_i32(atoi(eq + 1), 1, 8);
        } else if (strcmp(line, "review_depth") == 0) {
            cfg->review_depth = fao_clamp_i32(atoi(eq + 1), 8, 20);
        }
    }
    fclose(fp);
}

void fao_settings_save(const fao_settings_cfg_t *cfg) {
    FILE *fp = fopen(FAO_CFG_FILE, "w");
    if (fp == NULL) {
        return;
    }
    fprintf(fp, "piece_set=%s\n", cfg->piece_set);
    fprintf(fp, "board_theme=%d\n", (int)cfg->board_theme);
    fprintf(fp, "font_idx=%d\n", (int)cfg->font_idx);
    fprintf(fp, "animations=%d\n", cfg->animations ? 1 : 0);
    fprintf(fp, "show_coords=%d\n", cfg->show_coords ? 1 : 0);
    fprintf(fp, "show_hints=%d\n", cfg->show_hints ? 1 : 0);
    fprintf(fp, "allow_premove=%d\n", cfg->allow_premove ? 1 : 0);
    fprintf(fp, "auto_queen=%d\n", cfg->auto_queen ? 1 : 0);
    fprintf(fp, "sf_threads=%d\n", (int)cfg->sf_threads);
    fprintf(fp, "review_depth=%d\n", (int)cfg->review_depth);
    fclose(fp);
}

static bool fao_get_toggle_val(const fao_settings_cfg_t *c, int idx) {
    switch (idx) {
    case 0: return c->animations;
    case 1: return c->show_coords;
    case 2: return c->show_hints;
    case 3: return c->allow_premove;
    default: return c->auto_queen;
    }
}

static void fao_flip_toggle_val(fao_settings_cfg_t *c, int idx) {
    switch (idx) {
    case 0: c->animations = !c->animations; break;
    case 1: c->show_coords = !c->show_coords; break;
    case 2: c->show_hints = !c->show_hints; break;
    case 3: c->allow_premove = !c->allow_premove; break;
    default: c->auto_queen = !c->auto_queen; break;
    }
}

void fao_settings_init(fao_settings_ui_t *ui, fao_app_t *app) {
    int i;
    memset(ui, 0, sizeof(*ui));
    ui->initialized = true;
    ui->set_count = fao_pieces_list_sets(ui->sets, FAO_MAX_PIECE_SETS);
    ui->set_idx = 0;
    for (i = 0; i < ui->set_count; ++i) {
        if (strcmp(ui->sets[i], app->cfg.piece_set) == 0) {
            ui->set_idx = i;
            break;
        }
    }
    for (i = 0; i < 5; ++i) {
        bool v = fao_get_toggle_val(&app->cfg, i);
        sol_spring_init(&ui->toggle_sp[i], v ? SOL_ANIM_FX16_ONE : 0, 520, 34);
    }
    sol_spring_init(&ui->btn_reset_sp, 0, 280, 25);
    sol_spring_init(&ui->btn_back_sp, 0, 280, 25);
}

static void fao_settings_layout(fao_settings_ui_t *ui, int32_t w, int32_t h) {
    int32_t pw = fao_clamp_i32(w - 64, 640, 820);
    int32_t ph = fao_clamp_i32(h - 48, 560, 650);
    int32_t px = (w - pw) / 2;
    int32_t py = (h - ph) / 2;
    int32_t ix = px + 28;
    int32_t iw = pw - 56;
    int32_t col_gap = 28;
    int32_t left_w = (iw - col_gap) / 2;
    int32_t right_x = ix + left_w + col_gap;
    int32_t right_w = iw - left_w - col_gap;
    int i;

    ui->panel_rect = SOL_RECT(px, py, pw, ph);

    /* Left column: Piece set, Board theme, UI font */
    ui->piece_prev_rect = SOL_RECT(ix, py + 110, 40, 40);
    ui->piece_next_rect = SOL_RECT(ix + left_w - 40, py + 110, 40, 40);

    {
        int32_t tw = (left_w - 24) / 5;
        int32_t fw = (left_w - 24) / 5;
        for (i = 0; i < 5; ++i) {
            ui->theme_rects[i] = SOL_RECT(ix + i * (tw + 6), py + 216, tw, 64);
            ui->font_rects[i] = SOL_RECT(ix + i * (fw + 6), py + 332, fw, 40);
        }
    }

    /* Stockfish options bottom-left */
    {
        int32_t bw = (left_w - 18) / 4;
        for (i = 0; i < 4; ++i) {
            ui->thread_rects[i] = SOL_RECT(ix + i * (bw + 6), py + 432, bw, 36);
            ui->depth_rects[i] = SOL_RECT(ix + i * (bw + 6), py + 510, bw, 36);
        }
    }

    /* Right column: 5 gameplay toggles */
    for (i = 0; i < 5; ++i) {
        ui->toggle_rects[i] = SOL_RECT(right_x, py + 110 + i * 62, right_w, 48);
    }

    ui->btn_reset_rect = SOL_RECT(ix, py + ph - 62, 160, 42);
    ui->btn_back_rect = SOL_RECT(px + pw - 28 - 180, py + ph - 62, 180, 42);
}

bool fao_settings_update(fao_settings_ui_t *ui, fao_app_t *app) {
    int32_t mx = app->mouse_x;
    int32_t my = app->mouse_y;
    bool hov_reset, hov_back;
    int i;

    if (!ui->initialized) {
        fao_settings_init(ui, app);
    }
    fao_settings_layout(ui, app->win_w, app->win_h);

    hov_reset = sol_rect_contains_point(ui->btn_reset_rect, mx, my);
    hov_back = sol_rect_contains_point(ui->btn_back_rect, mx, my);
    sol_spring_retarget(&ui->btn_reset_sp, hov_reset ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&ui->btn_back_sp, hov_back ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_step(&ui->btn_reset_sp, app->dt_ms);
    sol_spring_step(&ui->btn_back_sp, app->dt_ms);

    for (i = 0; i < 5; ++i) {
        bool v = fao_get_toggle_val(&app->cfg, i);
        sol_spring_retarget(&ui->toggle_sp[i], v ? SOL_ANIM_FX16_ONE : 0);
        sol_spring_step(&ui->toggle_sp[i], app->dt_ms);
    }

    if (app->mouse_released) {
        bool changed = false;

        if (hov_back) {
            fao_settings_save(&app->cfg);
            return false;
        }
        if (hov_reset) {
            fao_settings_defaults(&app->cfg);
            app->pieces_dirty = true;
            app->font_dirty = true;
            fao_settings_init(ui, app);
            fao_settings_save(&app->cfg);
            fao_show_toast(app, "Settings reset to defaults");
            return true;
        }

        if (ui->set_count > 1) {
            if (sol_rect_contains_point(ui->piece_prev_rect, mx, my)) {
                ui->set_idx = (ui->set_idx + ui->set_count - 1) % ui->set_count;
                snprintf(app->cfg.piece_set, sizeof(app->cfg.piece_set), "%s",
                         ui->sets[ui->set_idx]);
                app->pieces_dirty = true;
                changed = true;
            } else if (sol_rect_contains_point(ui->piece_next_rect, mx, my)) {
                ui->set_idx = (ui->set_idx + 1) % ui->set_count;
                snprintf(app->cfg.piece_set, sizeof(app->cfg.piece_set), "%s",
                         ui->sets[ui->set_idx]);
                app->pieces_dirty = true;
                changed = true;
            }
        }

        for (i = 0; i < 5; ++i) {
            if (sol_rect_contains_point(ui->theme_rects[i], mx, my)) {
                app->cfg.board_theme = i;
                changed = true;
            }
            if (sol_rect_contains_point(ui->font_rects[i], mx, my)) {
                if (app->cfg.font_idx != i) {
                    app->cfg.font_idx = i;
                    app->font_dirty = true;
                    changed = true;
                }
            }
            if (sol_rect_contains_point(ui->toggle_rects[i], mx, my)) {
                fao_flip_toggle_val(&app->cfg, i);
                changed = true;
            }
        }

        for (i = 0; i < 4; ++i) {
            if (sol_rect_contains_point(ui->thread_rects[i], mx, my)) {
                app->cfg.sf_threads = k_thread_vals[i];
                changed = true;
            }
            if (sol_rect_contains_point(ui->depth_rects[i], mx, my)) {
                app->cfg.review_depth = k_depth_vals[i];
                changed = true;
            }
        }

        if (changed) {
            fao_settings_save(&app->cfg);
        }
    }

    return true;
}

void fao_settings_render(const fao_settings_ui_t *ui, fao_app_t *app,
                         const fao_piece_atlas_t *pa, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    sol_rect_t pr = ui->panel_rect;
    int32_t ix = pr.x + 28;
    int32_t left_w = (pr.w - 56 - 28) / 2;
    int32_t right_x = ix + left_w + 28;
    int i;

    sol_cmd_box_shadow(cmds, pr, 20, 0, 14, 34, 0, SOL_ARGB(185, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(cmds, pr, SOL_CORNERS(20, 20, 20, 20),
                                 FAO_PANEL_BG);
    sol_cmd_draw_rounded_rect(cmds, pr, 20, 1, SOL_ARGB(95, 160, 195, 255));

    fao_draw_text(cmds, f_bold, SOL_RECT(ix, pr.y + 22, pr.w - 56, 36),
                  "Settings", 26, FAO_TEXT, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE,
                  SOL_WRAP_NONE);
    sol_cmd_fill_rect(cmds, SOL_RECT(ix, pr.y + 66, pr.w - 56, 1),
                      SOL_ARGB(42, 255, 255, 255));

    /* Piece set selector */
    fao_draw_text(cmds, f_ui, SOL_RECT(ix, pr.y + 82, left_w, 22),
                  "Piece set", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    {
        sol_rect_t mid = SOL_RECT(ui->piece_prev_rect.x + 48,
                                  ui->piece_prev_rect.y, left_w - 96, 40);
        sol_cmd_fill_rounded_rect_ex(cmds, mid, SOL_CORNERS(10, 10, 10, 10),
                                     SOL_ARGB(185, 24, 29, 44));
        sol_cmd_draw_rounded_rect(cmds, mid, 10, 1, FAO_BORDER);
        fao_pieces_draw(pa, cmds, SOL_RECT(mid.x + 8, mid.y + 4, 32, 32),
                        FAO_WHITE, FAO_KNIGHT);
        fao_draw_text(cmds, f_bold,
                      SOL_RECT(mid.x + 44, mid.y, mid.w - 52, mid.h),
                      (pa != NULL) ? pa->set_name : app->cfg.piece_set, 14,
                      FAO_TEXT, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);
        fao_render_small_btn(cmds, f_bold, ui->piece_prev_rect, "<", 0, false,
                             ui->set_count <= 1);
        fao_render_small_btn(cmds, f_bold, ui->piece_next_rect, ">", 0, false,
                             ui->set_count <= 1);
    }

    /* Board theme swatches */
    fao_draw_text(cmds, f_ui, SOL_RECT(ix, pr.y + 186, left_w, 22),
                  "Board theme", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    for (i = 0; i < 5; ++i) {
        sol_rect_t tr = ui->theme_rects[i];
        fao_board_colors_t bc = fao_get_board_colors(i);
        bool sel = (app->cfg.board_theme == i);
        bool hov = sol_rect_contains_point(tr, app->mouse_x, app->mouse_y);
        int32_t sx = tr.x + tr.w / 2 - 14;
        int32_t sy = tr.y + 8;

        sol_cmd_fill_rounded_rect_ex(
            cmds, tr, SOL_CORNERS(10, 10, 10, 10),
            sel ? SOL_ARGB(220, 44, 72, 134)
                : (hov ? SOL_ARGB(210, 40, 48, 68) : SOL_ARGB(175, 24, 29, 44)));
        sol_cmd_draw_rounded_rect(cmds, tr, 10, sel ? 2 : 1,
                                  sel ? FAO_ACCENT : FAO_BORDER);

        /* 2x2 mini checkerboard preview */
        sol_cmd_fill_rect(cmds, SOL_RECT(sx, sy, 14, 14), bc.light);
        sol_cmd_fill_rect(cmds, SOL_RECT(sx + 14, sy, 14, 14), bc.dark);
        sol_cmd_fill_rect(cmds, SOL_RECT(sx, sy + 14, 14, 14), bc.dark);
        sol_cmd_fill_rect(cmds, SOL_RECT(sx + 14, sy + 14, 14, 14), bc.light);

        fao_draw_text(cmds, f_ui, SOL_RECT(tr.x + 2, tr.y + 40, tr.w - 4, 20),
                      bc.name, 11, sel ? SOL_COLOR_WHITE : FAO_TEXT_MUTED,
                      SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    /* Font family */
    fao_draw_text(cmds, f_ui, SOL_RECT(ix, pr.y + 302, left_w, 22),
                  "Interface font", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    for (i = 0; i < 5; ++i) {
        sol_rect_t fr = ui->font_rects[i];
        bool sel = (app->cfg.font_idx == i);
        bool hov = sol_rect_contains_point(fr, app->mouse_x, app->mouse_y);
        sol_cmd_fill_rounded_rect_ex(
            cmds, fr, SOL_CORNERS(10, 10, 10, 10),
            sel ? FAO_ACCENT
                : (hov ? SOL_ARGB(210, 40, 48, 68) : SOL_ARGB(175, 24, 29, 44)));
        sol_cmd_draw_rounded_rect(cmds, fr, 10, 1,
                                  sel ? SOL_COLOR_WHITE : FAO_BORDER);
        fao_draw_text(cmds, sel ? f_bold : f_ui, fr, k_font_names[i], 11,
                      sel ? SOL_COLOR_WHITE : FAO_TEXT, SOL_ALIGN_CENTER,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    /* Stockfish options */
    fao_draw_text(cmds, f_ui, SOL_RECT(ix, pr.y + 402, left_w, 22),
                  "Stockfish threads", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    fao_draw_text(cmds, f_ui, SOL_RECT(ix, pr.y + 480, left_w, 22),
                  "Review depth", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    for (i = 0; i < 4; ++i) {
        char buf[16];
        sol_rect_t tr = ui->thread_rects[i];
        sol_rect_t dr = ui->depth_rects[i];
        bool sel_t = (app->cfg.sf_threads == k_thread_vals[i]);
        bool sel_d = (app->cfg.review_depth == k_depth_vals[i]);

        snprintf(buf, sizeof(buf), "%d", (int)k_thread_vals[i]);
        sol_cmd_fill_rounded_rect_ex(cmds, tr, SOL_CORNERS(9, 9, 9, 9),
                                     sel_t ? FAO_VIOLET
                                           : SOL_ARGB(175, 24, 29, 44));
        sol_cmd_draw_rounded_rect(cmds, tr, 9, 1,
                                  sel_t ? SOL_COLOR_WHITE : FAO_BORDER);
        fao_draw_text(cmds, f_mono, tr, buf, 13,
                      sel_t ? SOL_COLOR_WHITE : FAO_TEXT, SOL_ALIGN_CENTER,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

        snprintf(buf, sizeof(buf), "d%d", (int)k_depth_vals[i]);
        sol_cmd_fill_rounded_rect_ex(cmds, dr, SOL_CORNERS(9, 9, 9, 9),
                                     sel_d ? FAO_VIOLET
                                           : SOL_ARGB(175, 24, 29, 44));
        sol_cmd_draw_rounded_rect(cmds, dr, 9, 1,
                                  sel_d ? SOL_COLOR_WHITE : FAO_BORDER);
        fao_draw_text(cmds, f_mono, dr, buf, 13,
                      sel_d ? SOL_COLOR_WHITE : FAO_TEXT, SOL_ALIGN_CENTER,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    /* Right column: Gameplay toggles */
    fao_draw_text(cmds, f_ui, SOL_RECT(right_x, pr.y + 82, 240, 22),
                  "Gameplay", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    for (i = 0; i < 5; ++i) {
        sol_rect_t tr = ui->toggle_rects[i];
        bool hov = sol_rect_contains_point(tr, app->mouse_x, app->mouse_y);
        uint8_t u8 = fao_sp_u8(ui->toggle_sp[i].value_fp16);
        sol_rect_t sw = SOL_RECT(tr.x + tr.w - 58, tr.y + 12, 44, 24);
        sol_color_t sw_col = sol_color_lerp(SOL_RGB(48, 56, 76), FAO_ACCENT, u8);
        int32_t knob_x = sw.x + 12 + ((int32_t)u8 * 20) / 255;

        sol_cmd_fill_rounded_rect_ex(cmds, tr, SOL_CORNERS(12, 12, 12, 12),
                                     hov ? SOL_ARGB(215, 34, 41, 60)
                                         : SOL_ARGB(175, 24, 29, 44));
        sol_cmd_draw_rounded_rect(cmds, tr, 12, 1,
                                  hov ? FAO_BORDER_HI : FAO_BORDER);
        fao_draw_text(cmds, f_ui, SOL_RECT(tr.x + 14, tr.y, tr.w - 82, tr.h),
                      k_toggle_names[i], 15, FAO_TEXT, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

        sol_cmd_fill_rounded_rect_ex(cmds, sw, SOL_CORNERS(12, 12, 12, 12),
                                     sw_col);
        sol_cmd_fill_circle(cmds, knob_x, sw.y + 12, 9, SOL_COLOR_WHITE);
    }

    fao_render_small_btn(cmds, f_ui, ui->btn_reset_rect, "Reset defaults",
                         ui->btn_reset_sp.value_fp16, false, false);
    fao_render_small_btn(cmds, f_bold, ui->btn_back_rect, "Save & Back",
                         ui->btn_back_sp.value_fp16, true, false);
}
