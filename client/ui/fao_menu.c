/*
 * FaOChess — Main menu & bot setup screens
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>

#include "ui/fao_icons.h"
#include "ui/fao_menu.h"
#include "ui/fao_theme.h"
#include "ui/fao_widgets.h"

static const char *const k_side_labels[3] = {"White", "Random", "Black"};
static const char *fao_elo_tier(int32_t elo) {
    if (elo >= 4000)
        return "MAX";
    if (elo >= 3200)
        return "Superhuman";
    if (elo >= 2500)
        return "Grandmaster";
    if (elo >= 2000)
        return "Master";
    if (elo >= 1600)
        return "Strong";
    if (elo >= 1200)
        return "Club";
    if (elo >= 800)
        return "Casual";
    if (elo >= 400)
        return "Starter";
    return "Total Beginner";
}

static sol_color_t fao_elo_color(int32_t elo) {
    int32_t t = fao_clamp_i32(((elo - 100) * 255) / 3900, 0, 255);
    if (t < 128) {
        return sol_color_lerp(SOL_RGB(88, 178, 138), FAO_ACCENT,
                              (uint8_t)(t * 2));
    }
    if (t < 200) {
        return sol_color_lerp(FAO_ACCENT, FAO_VIOLET,
                              (uint8_t)(((t - 128) * 255) / 72));
    }
    return sol_color_lerp(FAO_VIOLET, SOL_RGB(235, 78, 92),
                          (uint8_t)(((t - 200) * 255) / 55));
}

static void fao_update_elo_from_mouse(fao_app_t *app, int32_t mx) {
    sol_rect_t sr = app->elo_slider_rect;
    int32_t rel = fao_clamp_i32(mx - sr.x, 0, sr.w);
    int32_t raw = 100 + (int32_t)(((int64_t)rel * 3900 + sr.w / 2) /
                                  (sr.w > 0 ? sr.w : 1));
    int32_t snapped = ((raw + 25) / 50) * 50;
    app->bot_cfg.elo = fao_clamp_i32(snapped, 100, 4000);
}
static const char *const k_time_labels[5] = {"No clock", "1+0", "3+2", "5+0",
                                             "10+0"};

static const sol_gradient_stop_t k_title_grad[] = {
    {0u, SOL_RGB(255, 255, 255)},
    {95u, SOL_RGB(132, 186, 255)},
    {180u, SOL_RGB(178, 128, 255)},
    {255u, SOL_RGB(255, 255, 255)}};

void fao_menu_init(fao_app_t *app) {
    int i;

    app->cards[0].title = "Play with computer";
    app->cards[0].subtitle =
        "Against PC (Stockfish) • Selecting difficulty and time";
    app->cards[0].locked = false;
    app->cards[0].primary = true;

    app->cards[1].title = "Play with friends";
    app->cards[1].subtitle = "Private room • Crossplatform";
    app->cards[1].lock_reason =
        "«Play with friends» - soon (after play with computer mode)";
    app->cards[1].locked = true;

    app->cards[2].title = "Online match";
    app->cards[2].subtitle = "Your own ELO rating • opponent matching";
    app->cards[2].lock_reason = "«Online match» - soon (Needed server)";
    app->cards[2].locked = true;

    app->cards[3].title = "Match analysis";
    app->cards[3].subtitle = "Infinite analysis on CPU • Review saved games";
    app->cards[3].locked = false;

    for (i = 0; i < 4; ++i) {
        sol_spring_init(&app->cards[i].hover_sp, 0, 260, 24);
        sol_spring_init(&app->cards[i].press_sp, 0, 420, 28);
        sol_spring_init(&app->cards[i].shake_sp, 0, 520, 18);
    }

    sol_spring_init(&app->btn_settings_sp, 0, 280, 25);
    sol_spring_init(&app->btn_quit_sp, 0, 280, 25);
    sol_spring_init(&app->modal_sp, 0, 260, 24);
    sol_spring_init(&app->btn_back_sp, 0, 280, 25);
    sol_spring_init(&app->btn_start_sp, 0, 280, 25);
    sol_spring_init(&app->game_back_sp, 0, 280, 25);
    sol_spring_init(&app->toast_sp, 0, 260, 22);

    app->bot_cfg.side = FAO_SIDE_WHITE;
    app->bot_cfg.elo = 1000;
    app->elo_dragging = false;
    app->bot_cfg.time_idx = 3; /* 5+0 */

    fao_archive_load(app);
}

static void fao_menu_layout(fao_app_t *app) {
    int32_t w = app->win_w;
    int32_t h = app->win_h;
    int32_t content_w = fao_clamp_i32(w - 96, 620, 1020);
    int32_t cx = w / 2;
    int32_t start_x = cx - content_w / 2;
    int32_t gap = 18;
    int32_t card_w = (content_w - gap) / 2;
    int32_t card_h = fao_clamp_i32((h - 460) / 2, 100, 128);
    int32_t header_h = 112;
    int32_t archive_h = fao_clamp_i32(h - header_h - card_h * 2 - gap - 150, 140, 224);
    int32_t total_h = header_h + card_h * 2 + gap + 18 + archive_h + 18 + 44;
    int32_t top_y = fao_clamp_i32((h - total_h) / 2 - 6, 18, 90);
    int32_t grid_y = top_y + header_h;
    int32_t arch_y = grid_y + card_h * 2 + gap + 18;
    int32_t bot_y = arch_y + archive_h + 18;

    app->cards[0].rect = SOL_RECT(start_x, grid_y, card_w, card_h);
    app->cards[1].rect =
        SOL_RECT(start_x + card_w + gap, grid_y, card_w, card_h);
    app->cards[2].rect =
        SOL_RECT(start_x, grid_y + card_h + gap, card_w, card_h);
    app->cards[3].rect =
        SOL_RECT(start_x + card_w + gap, grid_y + card_h + gap, card_w, card_h);

    app->archive_rect = SOL_RECT(start_x, arch_y, content_w, archive_h);

    app->btn_settings_rect = SOL_RECT(start_x, bot_y, 160, 44);
    app->btn_quit_rect = SOL_RECT(start_x + content_w - 130, bot_y, 130, 44);

    {
        int32_t mw = fao_clamp_i32(w - 80, 460, 620);
        int32_t mh = 430;
        int32_t mx = cx - mw / 2;
        int32_t my = h / 2 - mh / 2;
        int32_t inner_x = mx + 28;
        int32_t inner_w = mw - 56;
        int32_t side_w = (inner_w - 20) / 3;
        int32_t tm_w = (inner_w - 32) / 5;
        int i;

        for (i = 0; i < 3; ++i) {
            app->side_rects[i] =
                SOL_RECT(inner_x + i * (side_w + 10), my + 104, side_w, 44);
        }
        app->elo_slider_rect =
            SOL_RECT(inner_x + 4, my + 206, inner_w - 8, 28);
        for (i = 0; i < 5; ++i) {
            app->time_rects[i] =
                SOL_RECT(inner_x + i * (tm_w + 8), my + 294, tm_w, 42);
        }

        app->btn_back_rect = SOL_RECT(inner_x, my + mh - 66, 140, 44);
        app->btn_start_rect =
            SOL_RECT(mx + mw - 28 - 220, my + mh - 66, 220, 44);
    }

    app->game_back_rect = SOL_RECT(24, 24, 132, 42);
}

void fao_menu_update(fao_app_t *app) {
    int i;
    int32_t mx = app->mouse_x;
    int32_t my = app->mouse_y;

    fao_menu_layout(app);

    if (app->toast_until_ms > 0ull && app->now_ms >= app->toast_until_ms) {
        sol_spring_retarget(&app->toast_sp, 0);
        app->toast_until_ms = 0ull;
    }

    if (app->screen == FAO_SCREEN_MENU) {
        sol_spring_retarget(&app->modal_sp, 0);

        for (i = 0; i < 4; ++i) {
            fao_anim_card_t *c = &app->cards[i];
            c->hovered = sol_rect_contains_point(c->rect, mx, my);
            c->pressed = c->hovered && app->mouse_down;
            sol_spring_retarget(&c->hover_sp,
                                c->hovered ? SOL_ANIM_FX16_ONE : 0);
            sol_spring_retarget(&c->press_sp,
                                c->pressed ? SOL_ANIM_FX16_ONE : 0);

            if (c->hovered && app->mouse_released) {
                if (c->locked) {
                    c->shake_sp.velocity_fp16 = 220 * SOL_ANIM_FX16_ONE;
                    c->shake_sp.settled = false;
                    sol_spring_retarget(&c->shake_sp, 0);
                    fao_show_toast(app, c->lock_reason);
                } else if (i == 0) {
                    app->screen = FAO_SCREEN_BOT_SETUP;
                    sol_spring_snap(&app->modal_sp, 0);
                    sol_spring_retarget(&app->modal_sp, SOL_ANIM_FX16_ONE);
                } else if (i == 3) {
                    /* Open latest saved game with moves, or free board */
                    int j;
                    app->analysis_uci[0] = '\0';
                    app->analysis_side = 'W';
                    snprintf(app->analysis_title, sizeof(app->analysis_title),
                             "Free analysis");
                    for (j = 0; j < app->archive_count; ++j) {
                        if (app->archive[j].moves_uci[0] != '\0') {
                            snprintf(app->analysis_uci,
                                     sizeof(app->analysis_uci), "%s",
                                     app->archive[j].moves_uci);
                            snprintf(app->analysis_title,
                                     sizeof(app->analysis_title), "vs %s",
                                     app->archive[j].opponent);
                            app->analysis_side = app->archive[j].side;
                            break;
                        }
                    }
                    app->screen = FAO_SCREEN_ANALYSIS;
                }
            }
        }

        /* Click a saved game row in Match archive to analyze */
        if (app->mouse_released && app->archive_count > 0 &&
            sol_rect_contains_point(app->archive_rect, mx, my)) {
            int32_t body_y = app->archive_rect.y + 42;
            int32_t row_h = 26;
            if (my >= body_y && my < app->archive_rect.y + app->archive_rect.h - 4) {
                int idx = (my - body_y) / row_h;
                if (idx >= 0 && idx < app->archive_count) {
                    const fao_archive_entry_t *e = &app->archive[idx];
                    if (e->moves_uci[0] != '\0') {
                        snprintf(app->analysis_uci, sizeof(app->analysis_uci),
                                 "%s", e->moves_uci);
                        snprintf(app->analysis_title,
                                 sizeof(app->analysis_title), "vs %s",
                                 e->opponent);
                        app->analysis_side = e->side;
                        app->screen = FAO_SCREEN_ANALYSIS;
                    } else {
                        fao_show_toast(app,
                                       "No move list saved for this old game");
                    }
                }
            }
        }

        {
            bool hov_set =
                sol_rect_contains_point(app->btn_settings_rect, mx, my);
            bool hov_quit = sol_rect_contains_point(app->btn_quit_rect, mx, my);
            sol_spring_retarget(&app->btn_settings_sp,
                                hov_set ? SOL_ANIM_FX16_ONE : 0);
            sol_spring_retarget(&app->btn_quit_sp,
                                hov_quit ? SOL_ANIM_FX16_ONE : 0);
            if (hov_set && app->mouse_released) {
                fao_show_toast(app, "Settings (themes, pieces, sounds) - soon");
            }
            if (hov_quit && app->mouse_released) {
                app->running = false;
            }
        }
    } else if (app->screen == FAO_SCREEN_BOT_SETUP) {
        bool hov_back = sol_rect_contains_point(app->btn_back_rect, mx, my);
        bool hov_start = sol_rect_contains_point(app->btn_start_rect, mx, my);
        sol_rect_t hit_bar = sol_rect_inset(app->elo_slider_rect, -10, -14);

        sol_spring_retarget(&app->modal_sp, SOL_ANIM_FX16_ONE);
        sol_spring_retarget(&app->btn_back_sp,
                            hov_back ? SOL_ANIM_FX16_ONE : 0);
        sol_spring_retarget(&app->btn_start_sp,
                            hov_start ? SOL_ANIM_FX16_ONE : 0);

        if (app->mouse_pressed && sol_rect_contains_point(hit_bar, mx, my)) {
            app->elo_dragging = true;
            fao_update_elo_from_mouse(app, mx);
        }
        if (app->elo_dragging && app->mouse_down) {
            fao_update_elo_from_mouse(app, mx);
        }
        if (!app->mouse_down) {
            app->elo_dragging = false;
        }

        if (app->mouse_released) {
            if (!app->elo_dragging) {
                for (i = 0; i < 3; ++i) {
                    if (sol_rect_contains_point(app->side_rects[i], mx, my)) {
                        app->bot_cfg.side = (fao_side_choice_t)i;
                    }
                }
                for (i = 0; i < 5; ++i) {
                    if (sol_rect_contains_point(app->time_rects[i], mx, my)) {
                        app->bot_cfg.time_idx = i;
                    }
                }
                if (hov_back) {
                    app->screen = FAO_SCREEN_MENU;
                } else if (hov_start) {
                    app->screen = FAO_SCREEN_GAME_PLACEHOLDER;
                }
            }
            app->elo_dragging = false;
        }
    } else if (app->screen == FAO_SCREEN_GAME_PLACEHOLDER) {
        bool hov = sol_rect_contains_point(app->game_back_rect, mx, my);
        sol_spring_retarget(&app->game_back_sp, hov ? SOL_ANIM_FX16_ONE : 0);
        if (hov && app->mouse_released) {
            app->screen = FAO_SCREEN_MENU;
        }
    }

    for (i = 0; i < 4; ++i) {
        sol_spring_step(&app->cards[i].hover_sp, app->dt_ms);
        sol_spring_step(&app->cards[i].press_sp, app->dt_ms);
        sol_spring_step(&app->cards[i].shake_sp, app->dt_ms);
    }
    sol_spring_step(&app->btn_settings_sp, app->dt_ms);
    sol_spring_step(&app->btn_quit_sp, app->dt_ms);
    sol_spring_step(&app->modal_sp, app->dt_ms);
    sol_spring_step(&app->btn_back_sp, app->dt_ms);
    sol_spring_step(&app->btn_start_sp, app->dt_ms);
    sol_spring_step(&app->game_back_sp, app->dt_ms);
    sol_spring_step(&app->toast_sp, app->dt_ms);
}

static void fao_render_card(fao_app_t *app, sol_cmd_list_t *cmds, int idx) {
    const fao_anim_card_t *c = &app->cards[idx];
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    int32_t hov = c->hover_sp.value_fp16;
    int32_t prs = c->press_sp.value_fp16;
    int32_t shake_x = c->shake_sp.value_fp16 / SOL_ANIM_FX16_ONE;
    int32_t lift_y =
        c->locked ? 0 : (-fao_sp_lerp(0, 5, hov) + fao_sp_lerp(0, 3, prs));
    sol_rect_t r =
        SOL_RECT(c->rect.x + shake_x, c->rect.y + lift_y, c->rect.w, c->rect.h);
    uint8_t hov_u8 = fao_sp_u8(hov);
    sol_color_t bg;
    sol_color_t brd;
    sol_color_t icon_col;
    sol_color_t title_col;
    sol_color_t sub_col;

    if (c->locked) {
        bg = sol_color_lerp(FAO_CARD_LOCK, SOL_ARGB(188, 28, 32, 46), hov_u8);
        brd = sol_color_lerp(FAO_BORDER_LOCK, SOL_ARGB(72, 255, 255, 255),
                             hov_u8);
        icon_col = FAO_TEXT_LOCK;
        title_col = FAO_TEXT_LOCK;
        sub_col = SOL_RGB(88, 96, 118);
    } else if (c->primary) {
        bg = sol_color_lerp(FAO_CARD_PRI, FAO_CARD_PRI_HV, hov_u8);
        brd = sol_color_lerp(SOL_ARGB(130, 145, 195, 255),
                             SOL_ARGB(230, 195, 220, 255), hov_u8);
        icon_col = SOL_COLOR_WHITE;
        title_col = SOL_COLOR_WHITE;
        sub_col = SOL_RGB(214, 226, 252);
    } else {
        bg = sol_color_lerp(FAO_CARD_BG, FAO_CARD_HOV, hov_u8);
        brd = sol_color_lerp(FAO_BORDER, FAO_BORDER_HI, hov_u8);
        icon_col = FAO_ACCENT;
        title_col = FAO_TEXT;
        sub_col = FAO_TEXT_MUTED;
    }

    sol_cmd_box_shadow(cmds, r, 16, 0, c->locked ? 4 : fao_sp_lerp(6, 14, hov),
                       c->locked ? 10 : fao_sp_lerp(14, 24, hov), 0,
                       FAO_SHADOW);
    sol_cmd_fill_rounded_rect_ex(cmds, r, SOL_CORNERS(16, 16, 16, 16), bg);
    sol_cmd_draw_rounded_rect(cmds, r, 16, (!c->locked && hov > 8000) ? 2 : 1,
                              brd);

    {
        sol_rect_t ib = SOL_RECT(r.x + 20, r.y + r.h / 2 - 26, 52, 52);
        sol_color_t ib_bg =
            c->locked
                ? SOL_ARGB(70, 255, 255, 255)
                : (c->primary ? SOL_ARGB(50, 255, 255, 255) : FAO_ACCENT_SOFT);
        sol_cmd_fill_rounded_rect_ex(cmds, ib, SOL_CORNERS(12, 12, 12, 12),
                                     ib_bg);
        if (idx == 0) {
            fao_draw_bot_icon(cmds, ib.x + 26, ib.y + 26, 28, icon_col);
        } else if (idx == 1) {
            fao_draw_friend_icon(cmds, ib.x + 26, ib.y + 26, 28, icon_col);
        } else if (idx == 2) {
            fao_draw_globe_icon(cmds, ib.x + 26, ib.y + 26, 28, icon_col);
        } else {
            fao_draw_chart_icon(cmds, ib.x + 26, ib.y + 26, 28, icon_col);
        }
    }

    {
        int32_t tx = r.x + 88;
        int32_t tw = r.w - 110 - (c->locked ? 32 : 0);
        fao_draw_text(cmds, f_bold, SOL_RECT(tx, r.y + r.h / 2 - 30, tw, 30),
                      c->title, 22, title_col, SOL_ALIGN_LEFT, SOL_VALIGN_TOP,
                      SOL_WRAP_NONE);
        fao_draw_text(
            cmds, f_ui,
            SOL_RECT(tx, r.y + r.h / 2 + 2, tw + (c->locked ? 24 : 0), 42),
            c->subtitle, 14, sub_col, SOL_ALIGN_LEFT, SOL_VALIGN_TOP,
            SOL_WRAP_WORD);
    }

    if (c->locked) {
        sol_rect_t pill = SOL_RECT(r.x + r.w - 76, r.y + 14, 62, 22);
        sol_cmd_fill_rounded_rect_ex(cmds, pill, SOL_CORNERS(11, 11, 11, 11),
                                     SOL_ARGB(55, 255, 255, 255));
        fao_draw_text(cmds, f_mono, pill, "SOON", 11, FAO_TEXT_LOCK,
                      SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        fao_draw_lock_icon(cmds, r.x + r.w - 28, r.y + r.h / 2 + 12, 20,
                           FAO_TEXT_LOCK);
    } else {
        sol_rect_t pill = SOL_RECT(r.x + r.w - 88, r.y + 14, 74, 22);
        sol_cmd_fill_rounded_rect_ex(cmds, pill, SOL_CORNERS(11, 11, 11, 11),
                                     SOL_ARGB(70, 255, 255, 255));
        fao_draw_text(cmds, f_mono, pill, "PLAY", 11, SOL_COLOR_WHITE,
                      SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }
}

static void fao_render_archive_panel(fao_app_t *app, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    sol_rect_t ar = app->archive_rect;
    int32_t row_h = 26;
    int32_t body_y = ar.y + 42;
    int max_rows;
    int i;

    sol_cmd_fill_rounded_rect_ex(cmds, ar, SOL_CORNERS(16, 16, 16, 16),
                                 SOL_ARGB(200, 20, 25, 38));
    sol_cmd_draw_rounded_rect(cmds, ar, 16, 1, FAO_BORDER);

    fao_draw_text(cmds, f_bold, SOL_RECT(ar.x + 18, ar.y + 10, 240, 24),
                  "Match archive", 15, FAO_TEXT, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    fao_draw_text(cmds, f_mono,
                  SOL_RECT(ar.x + ar.w - 260, ar.y + 10, 242, 24),
                  "Local save  •  Click to review", 11, FAO_TEXT_MUTED,
                  SOL_ALIGN_RIGHT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

    sol_cmd_fill_rect(cmds, SOL_RECT(ar.x + 18, ar.y + 38, ar.w - 36, 1),
                      SOL_ARGB(42, 255, 255, 255));

    if (app->archive_count == 0) {
        fao_draw_text(cmds, f_ui,
                      SOL_RECT(ar.x + 18, body_y, ar.w - 36, ar.h - 50),
                      "No saved games yet. Finished games are saved locally.",
                      13, FAO_TEXT_MUTED, SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);
        return;
    }

    max_rows = (ar.h - 52) / row_h;
    if (max_rows < 1) {
        max_rows = 1;
    }
    sol_cmd_set_clip(cmds, SOL_RECT(ar.x, body_y, ar.w, ar.h - 46));
    for (i = 0; i < app->archive_count && i < max_rows; ++i) {
        const fao_archive_entry_t *e = &app->archive[i];
        int32_t ry = body_y + i * row_h;
        char mbuf[24];
        const char *side_lbl = (e->side == 'B') ? "Black" : "White";
        sol_color_t res_col = FAO_TEXT_MUTED;

        bool hov_row = (app->mouse_y >= ry && app->mouse_y < ry + row_h &&
                        app->mouse_x >= ar.x + 12 &&
                        app->mouse_x <= ar.x + ar.w - 12 &&
                        e->moves_uci[0] != '\0');
        if (hov_row) {
            sol_cmd_fill_rounded_rect_ex(
                cmds, SOL_RECT(ar.x + 12, ry + 1, ar.w - 24, row_h - 2),
                SOL_CORNERS(6, 6, 6, 6), SOL_ARGB(62, 98, 148, 255));
        } else if ((i & 1) == 0) {
            sol_cmd_fill_rounded_rect_ex(
                cmds, SOL_RECT(ar.x + 12, ry + 1, ar.w - 24, row_h - 2),
                SOL_CORNERS(6, 6, 6, 6), SOL_ARGB(24, 255, 255, 255));
        }

        if (e->result[0] == 'W') {
            res_col = SOL_RGB(118, 214, 148);
        } else if (e->result[0] == 'L') {
            res_col = SOL_RGB(235, 108, 114);
        }

        fao_draw_text(cmds, f_mono, SOL_RECT(ar.x + 22, ry, 145, row_h),
                      e->date, 12, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        fao_draw_text(cmds, f_ui, SOL_RECT(ar.x + 174, ry, 180, row_h),
                      e->opponent, 13, FAO_TEXT, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        fao_draw_text(cmds, f_mono, SOL_RECT(ar.x + 360, ry, 72, row_h),
                      side_lbl, 12, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        snprintf(mbuf, sizeof(mbuf), "%d moves", (int)e->moves);
        fao_draw_text(cmds, f_mono,
                      SOL_RECT(ar.x + ar.w - 210, ry, 92, row_h), mbuf, 12,
                      FAO_TEXT_MUTED, SOL_ALIGN_RIGHT, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);
        fao_draw_text(cmds, f_bold,
                      SOL_RECT(ar.x + ar.w - 108, ry, 86, row_h), e->result, 13,
                      res_col, SOL_ALIGN_RIGHT, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);
    }
    sol_cmd_set_clip(cmds, SOL_RECT(0, 0, app->win_w, app->win_h));
}

static void fao_render_main_menu(fao_app_t *app, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    int32_t hero_y = app->cards[0].rect.y - 108;
    int i;

    if (f_bold != NULL) {
        sol_text_style_t ts = sol_text_style_default(SOL_COLOR_WHITE);
        ts.px_height = 56;
        ts.gradient_stops = k_title_grad;
        ts.gradient_stop_count = sizeof(k_title_grad) / sizeof(k_title_grad[0]);
        ts.gradient_offset =
            (uint8_t)(((app->now_ms - app->start_ms) / 16ull) & 255u);
        ts.shadow_color = SOL_ARGB(150, 0, 0, 0);
        ts.shadow_x = 0;
        ts.shadow_y = 4;
        sol_text_record_box(cmds, f_bold, SOL_RECT(0, hero_y, app->win_w, 66),
                            "FaOChess", (size_t)-1, &ts, SOL_ALIGN_CENTER,
                            SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    fao_draw_text(cmds, f_ui, SOL_RECT(0, hero_y + 66, app->win_w, 26),
                  "Local Stockfish  •  Own Elo  •  SolsticeSFG GPU", 15,
                  FAO_TEXT_MUTED, SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE,
                  SOL_WRAP_NONE);

    for (i = 0; i < 4; ++i) {
        fao_render_card(app, cmds, i);
    }

    fao_render_archive_panel(app, cmds);

    fao_render_small_btn(cmds, f_ui, app->btn_settings_rect, "Settings (Soon)",
                         app->btn_settings_sp.value_fp16, false, true);
    fao_render_small_btn(cmds, f_ui, app->btn_quit_rect, "Exit",
                         app->btn_quit_sp.value_fp16, false, false);

    fao_draw_text(cmds, f_mono,
                  SOL_RECT(20, app->win_h - 32, app->win_w - 40, 22),
                  app->backend_label, 12, SOL_ARGB(140, 148, 160, 188),
                  SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    fao_draw_text(cmds, f_mono,
                  SOL_RECT(20, app->win_h - 32, app->win_w - 40, 22),
                  "v0.1.0-alpha  •  GPL-3.0", 12, SOL_ARGB(140, 148, 160, 188),
                  SOL_ALIGN_RIGHT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
}

static void fao_render_bot_setup(fao_app_t *app, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    int32_t m_sp = app->modal_sp.value_fp16;
    uint8_t dim_a =
        (uint8_t)fao_clamp_i32((m_sp * 175) / SOL_ANIM_FX16_ONE, 0, 175);
    int32_t mw = fao_clamp_i32(app->win_w - 80, 460, 620);
    int32_t mh = 430;
    int32_t mx = app->win_w / 2 - mw / 2;
    int32_t my = app->win_h / 2 - mh / 2 + fao_sp_lerp(28, 0, m_sp);
    sol_rect_t mr = SOL_RECT(mx, my, mw, mh);
    int i;

    sol_cmd_fill_rect(cmds, SOL_RECT(0, 0, app->win_w, app->win_h),
                      SOL_ARGB(dim_a, 6, 8, 14));
    sol_cmd_blur_rounded(cmds, mr, 20, 14);
    sol_cmd_box_shadow(cmds, mr, 20, 0, 16, 36, 0, SOL_ARGB(190, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(cmds, mr, SOL_CORNERS(20, 20, 20, 20),
                                 FAO_PANEL_BG);
    sol_cmd_draw_rounded_rect(cmds, mr, 20, 1, SOL_ARGB(95, 160, 195, 255));

    fao_draw_text(cmds, f_bold, SOL_RECT(mx + 28, my + 24, mw - 56, 36),
                  "Game against PC", 26, FAO_TEXT, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

    fao_draw_text(cmds, f_ui, SOL_RECT(mx + 28, my + 74, mw - 56, 24),
                  "Playing as", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    for (i = 0; i < 3; ++i) {
        sol_rect_t sr = app->side_rects[i];
        bool sel = ((int32_t)app->bot_cfg.side == i);
        bool hov = sol_rect_contains_point(sr, app->mouse_x, app->mouse_y);
        sr.y += fao_sp_lerp(28, 0, m_sp);
        sol_cmd_fill_rounded_rect_ex(cmds, sr, SOL_CORNERS(12, 12, 12, 12),
                                     sel ? FAO_ACCENT
                                         : (hov ? SOL_ARGB(210, 42, 50, 72)
                                                : SOL_ARGB(180, 28, 33, 48)));
        sol_cmd_draw_rounded_rect(cmds, sr, 12, 1,
                                  sel ? SOL_COLOR_WHITE : FAO_BORDER);
        fao_draw_text(cmds, sel ? f_bold : f_ui, sr, k_side_labels[i], 15,
                      sel ? SOL_COLOR_WHITE : FAO_TEXT, SOL_ALIGN_CENTER,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    {
        char elo_buf[64];
        sol_rect_t sr = app->elo_slider_rect;
        int32_t dy = fao_sp_lerp(28, 0, m_sp);
        sol_color_t ecol = fao_elo_color(app->bot_cfg.elo);
        int32_t track_y;
        int32_t fill_w;
        int32_t knob_x;
        bool hov_s = app->elo_dragging ||
                     sol_rect_contains_point(sol_rect_inset(sr, -10, -14),
                                             app->mouse_x, app->mouse_y);
        static const int32_t k_ticks[5] = {100, 1000, 2000, 3000, 4000};
        int ti;

        sr.y += dy;
        track_y = sr.y + sr.h / 2 - 4;
        fill_w = (int32_t)(((int64_t)(app->bot_cfg.elo - 100) * sr.w) / 3900);
        knob_x = sr.x + fill_w;

        fao_draw_text(cmds, f_ui, SOL_RECT(mx + 28, my + 164 + dy, mw - 56, 24),
                      "Bot strength (Elo)", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

        snprintf(elo_buf, sizeof(elo_buf), "%d  (%s)", app->bot_cfg.elo,
                 fao_elo_tier(app->bot_cfg.elo));
        fao_draw_text(cmds, f_bold,
                      SOL_RECT(mx + 28, my + 164 + dy, mw - 56, 24), elo_buf,
                      15, ecol, SOL_ALIGN_RIGHT, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);

        /* Track & active fill */
        sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(sr.x, track_y, sr.w, 8),
                                     SOL_CORNERS(4, 4, 4, 4),
                                     SOL_RGB(20, 24, 36));
        if (fill_w > 0) {
            sol_cmd_fill_rounded_rect_ex(cmds,
                                         SOL_RECT(sr.x, track_y, fill_w, 8),
                                         SOL_CORNERS(4, 4, 4, 4), ecol);
        }
        sol_cmd_draw_rounded_rect(cmds, SOL_RECT(sr.x, track_y, sr.w, 8), 4, 1,
                                  SOL_ARGB(45, 255, 255, 255));

        /* Knob */
        sol_cmd_fill_circle(cmds, knob_x, track_y + 4, hov_s ? 14 : 11,
                            sol_color_with_alpha(ecol, 90u));
        sol_cmd_fill_circle(cmds, knob_x, track_y + 4, hov_s ? 10 : 8,
                            SOL_COLOR_WHITE);
        sol_cmd_draw_circle(cmds, knob_x, track_y + 4, hov_s ? 10 : 8, 2, ecol);

        /* Tick labels */
        for (ti = 0; ti < 5; ++ti) {
            char tbuf[8];
            int32_t tx =
                sr.x + (int32_t)(((int64_t)(k_ticks[ti] - 100) * sr.w) / 3900);
            snprintf(tbuf, sizeof(tbuf), "%d", k_ticks[ti]);
            fao_draw_text(
                cmds, fao_mono_font(app),
                SOL_RECT(tx - 24, track_y + 16, 48, 16), tbuf, 11,
                SOL_ARGB(145, 148, 160, 188),
                (ti == 0) ? SOL_ALIGN_LEFT
                          : ((ti == 4) ? SOL_ALIGN_RIGHT : SOL_ALIGN_CENTER),
                SOL_VALIGN_TOP, SOL_WRAP_NONE);
        }
    }

    fao_draw_text(cmds, f_ui, SOL_RECT(mx + 28, my + 264, mw - 56, 24),
                  "Time control", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    for (i = 0; i < 5; ++i) {
        sol_rect_t tr = app->time_rects[i];
        bool sel = (app->bot_cfg.time_idx == i);
        bool hov = sol_rect_contains_point(tr, app->mouse_x, app->mouse_y);
        tr.y += fao_sp_lerp(28, 0, m_sp);
        sol_cmd_fill_rounded_rect_ex(cmds, tr, SOL_CORNERS(10, 10, 10, 10),
                                     sel ? FAO_ACCENT
                                         : (hov ? SOL_ARGB(210, 42, 50, 72)
                                                : SOL_ARGB(180, 28, 33, 48)));
        sol_cmd_draw_rounded_rect(cmds, tr, 10, 1,
                                  sel ? SOL_COLOR_WHITE : FAO_BORDER);
        fao_draw_text(cmds, sel ? f_bold : f_ui, tr, k_time_labels[i], 14,
                      sel ? SOL_COLOR_WHITE : FAO_TEXT, SOL_ALIGN_CENTER,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    {
        sol_rect_t back_r = app->btn_back_rect;
        sol_rect_t start_r = app->btn_start_rect;
        back_r.y += fao_sp_lerp(28, 0, m_sp);
        start_r.y += fao_sp_lerp(28, 0, m_sp);
        fao_render_small_btn(cmds, f_ui, back_r, "Back",
                             app->btn_back_sp.value_fp16, false, false);
        fao_render_small_btn(cmds, f_bold, start_r, "Start match",
                             app->btn_start_sp.value_fp16, true, false);
    }
}

static void fao_render_game_placeholder(fao_app_t *app, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    char info[128];

    fao_render_small_btn(cmds, f_ui, app->game_back_rect, "<- Menu",
                         app->game_back_sp.value_fp16, false, false);

    fao_draw_text(cmds, f_bold,
                  SOL_RECT(0, app->win_h / 2 - 42, app->win_w, 40),
                  "Soon: svg.c + board + bitboards", 24, FAO_TEXT,
                  SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

    snprintf(info, sizeof(info), "Selected: %s - Elo %d - %s",
             k_side_labels[(int)app->bot_cfg.side], app->bot_cfg.elo,
             k_time_labels[app->bot_cfg.time_idx]);
    fao_draw_text(cmds, f_ui, SOL_RECT(0, app->win_h / 2 + 8, app->win_w, 30),
                  info, 16, FAO_TEXT_MUTED, SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE,
                  SOL_WRAP_NONE);
}

void fao_menu_render(fao_app_t *app, sol_cmd_list_t *cmds) {
    if (app->screen == FAO_SCREEN_MENU || app->screen == FAO_SCREEN_BOT_SETUP) {
        fao_render_main_menu(app, cmds);
        if (app->screen == FAO_SCREEN_BOT_SETUP ||
            app->modal_sp.value_fp16 > 512) {
            fao_render_bot_setup(app, cmds);
        }
    } else {
        fao_render_game_placeholder(app, cmds);
    }
}
