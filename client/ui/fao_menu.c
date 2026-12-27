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
static const char *const k_level_labels[5] = {
    "Starter\n~600", "Amateur\n~1000", "Medium\n~1400", "Professional\n~1900",
    "Maximum\nMAX"};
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
    app->cards[0].subtitle = "Against PC (Stockfish) • Selecting difficulty and time";
    app->cards[0].locked = false;
    app->cards[0].primary = true;

    app->cards[1].title = "Play with friends";
    app->cards[1].subtitle = "Private room • Crossplatform";
    app->cards[1].lock_reason =
        "«Play with friends» - soon (after play with computer mode)";
    app->cards[1].locked = true;

    app->cards[2].title = "Online match";
    app->cards[2].subtitle = "Your own ELO rating • opponent matching";
    app->cards[2].lock_reason =
        "«Online match» - soon (Needed server)";
    app->cards[2].locked = true;

    app->cards[3].title = "Match analysis";
    app->cards[3].subtitle = "Infinite match analysis using Stockfish on CPU";
    app->cards[3].lock_reason =
        "«Match analysis» - soon (Connect Stockfish 19)";
    app->cards[3].locked = true;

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
    app->bot_cfg.level_idx = 2; /* Клубный ~1400 */
    app->bot_cfg.time_idx = 3;  /* 5+0 */
}

static void fao_menu_layout(fao_app_t *app) {
    int32_t w = app->win_w;
    int32_t h = app->win_h;
    int32_t content_w = fao_clamp_i32(w - 80, 520, 860);
    int32_t cx = w / 2;
    int32_t start_x = cx - content_w / 2;
    int32_t gap = 18;
    int32_t card_w = (content_w - gap) / 2;
    int32_t card_h = fao_clamp_i32((h - 320) / 2, 118, 152);
    int32_t grid_y = h / 2 - card_h - gap / 2 + 24;
    int32_t bot_y = grid_y + card_h * 2 + gap + 22;

    app->cards[0].rect = SOL_RECT(start_x, grid_y, card_w, card_h);
    app->cards[1].rect =
        SOL_RECT(start_x + card_w + gap, grid_y, card_w, card_h);
    app->cards[2].rect =
        SOL_RECT(start_x, grid_y + card_h + gap, card_w, card_h);
    app->cards[3].rect =
        SOL_RECT(start_x + card_w + gap, grid_y + card_h + gap, card_w, card_h);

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
        int32_t lvl_w = (inner_w - 32) / 5;
        int32_t tm_w = (inner_w - 32) / 5;
        int i;

        for (i = 0; i < 3; ++i) {
            app->side_rects[i] =
                SOL_RECT(inner_x + i * (side_w + 10), my + 104, side_w, 44);
        }
        for (i = 0; i < 5; ++i) {
            app->level_rects[i] =
                SOL_RECT(inner_x + i * (lvl_w + 8), my + 194, lvl_w, 56);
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

        sol_spring_retarget(&app->modal_sp, SOL_ANIM_FX16_ONE);
        sol_spring_retarget(&app->btn_back_sp,
                            hov_back ? SOL_ANIM_FX16_ONE : 0);
        sol_spring_retarget(&app->btn_start_sp,
                            hov_start ? SOL_ANIM_FX16_ONE : 0);

        if (app->mouse_released) {
            for (i = 0; i < 3; ++i) {
                if (sol_rect_contains_point(app->side_rects[i], mx, my)) {
                    app->bot_cfg.side = (fao_side_choice_t)i;
                }
            }
            for (i = 0; i < 5; ++i) {
                if (sol_rect_contains_point(app->level_rects[i], mx, my)) {
                    app->bot_cfg.level_idx = i;
                }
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

static void fao_render_main_menu(fao_app_t *app, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    int32_t hero_y = app->cards[0].rect.y - 122;
    int i;

    if (f_bold != NULL) {
        sol_text_style_t ts = sol_text_style_default(SOL_COLOR_WHITE);
        ts.px_height = 60;
        ts.gradient_stops = k_title_grad;
        ts.gradient_stop_count = sizeof(k_title_grad) / sizeof(k_title_grad[0]);
        ts.gradient_offset =
            (uint8_t)(((app->now_ms - app->start_ms) / 16ull) & 255u);
        ts.shadow_color = SOL_ARGB(150, 0, 0, 0);
        ts.shadow_x = 0;
        ts.shadow_y = 4;
        sol_text_record_box(cmds, f_bold, SOL_RECT(0, hero_y, app->win_w, 72),
                            "FaOChess", (size_t)-1, &ts, SOL_ALIGN_CENTER,
                            SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    fao_draw_text(cmds, f_ui, SOL_RECT(0, hero_y + 72, app->win_w, 28),
                  "Local Stockfish  •  Own Elo  •  SolsticeSFG GPU", 15,
                  FAO_TEXT_MUTED, SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE,
                  SOL_WRAP_NONE);

    for (i = 0; i < 4; ++i) {
        fao_render_card(app, cmds, i);
    }

    fao_render_small_btn(cmds, f_ui, app->btn_settings_rect,
                         "Settings (Soon)", app->btn_settings_sp.value_fp16,
                         false, true);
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

    fao_draw_text(cmds, f_ui, SOL_RECT(mx + 28, my + 164, mw - 56, 24),
                  "Bot difficulty", 14, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    for (i = 0; i < 5; ++i) {
        sol_rect_t lr = app->level_rects[i];
        bool sel = (app->bot_cfg.level_idx == i);
        bool hov = sol_rect_contains_point(lr, app->mouse_x, app->mouse_y);
        lr.y += fao_sp_lerp(28, 0, m_sp);
        sol_cmd_fill_rounded_rect_ex(cmds, lr, SOL_CORNERS(12, 12, 12, 12),
                                     sel ? FAO_VIOLET
                                         : (hov ? SOL_ARGB(210, 42, 50, 72)
                                                : SOL_ARGB(180, 28, 33, 48)));
        sol_cmd_draw_rounded_rect(cmds, lr, 12, 1,
                                  sel ? SOL_COLOR_WHITE : FAO_BORDER);
        fao_draw_text(cmds, sel ? f_bold : f_ui, lr, k_level_labels[i], 13,
                      sel ? SOL_COLOR_WHITE : FAO_TEXT, SOL_ALIGN_CENTER,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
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

    snprintf(info, sizeof(info), "Selected: %s  •  Level %d  •  %s",
             k_side_labels[(int)app->bot_cfg.side], app->bot_cfg.level_idx + 1,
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
