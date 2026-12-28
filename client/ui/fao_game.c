/*
 * FaOChess - Interactive chessboard & bot match screen
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "core/fao_bot.h"
#include "sol_backend.h"
#include "ui/fao_game.h"
#include "ui/fao_theme.h"
#include "ui/fao_widgets.h"

#define FAO_SQ_LIGHT SOL_RGB(224, 229, 238)
#define FAO_SQ_DARK SOL_RGB(88, 108, 138)
#define FAO_SQ_LAST_L SOL_RGB(198, 214, 152)
#define FAO_SQ_LAST_D SOL_RGB(118, 148, 104)
#define FAO_SQ_SEL SOL_ARGB(140, 98, 148, 255)
#define FAO_SQ_CHECK SOL_ARGB(195, 225, 65, 75)
#define FAO_DOT_MOVE SOL_ARGB(110, 22, 28, 42)
#define FAO_RING_CAP SOL_ARGB(150, 22, 28, 42)

static void fao_game_layout(fao_game_t *g, int32_t win_w, int32_t win_h) {
    int32_t panel_w = fao_clamp_i32(win_w / 4, 260, 340);
    int32_t avail_w = win_w - panel_w - 96;
    int32_t avail_h = win_h - 132;
    int32_t raw_sz = (avail_w < avail_h) ? avail_w : avail_h;
    int32_t sq = fao_clamp_i32(raw_sz / 8, 44, 100);
    int32_t bsz = sq * 8;
    int32_t bx = (win_w - panel_w - 32 - bsz) / 2;
    int32_t by = (win_h - bsz) / 2;
    int32_t px;
    int32_t btn_w;

    if (bx < 32) {
        bx = 32;
    }
    g->sq_px = sq;
    g->board_rect = SOL_RECT(bx, by, bsz, bsz);

    px = bx + bsz + 28;
    btn_w = (panel_w - 10) / 2;
    g->btn_new_rect = SOL_RECT(px, by + bsz - 96, btn_w, 42);
    g->btn_flip_rect = SOL_RECT(px + btn_w + 10, by + bsz - 96, btn_w, 42);
    g->btn_resign_rect = SOL_RECT(px, by + bsz - 44, btn_w, 42);
    g->btn_menu_rect = SOL_RECT(px + btn_w + 10, by + bsz - 44, btn_w, 42);

    {
        int32_t pw = sq * 4 + 24;
        int32_t ph = sq + 24;
        int32_t pmx = bx + (bsz - pw) / 2;
        int32_t pmy = by + (bsz - ph) / 2;
        int i;
        for (i = 0; i < 4; ++i) {
            g->promo_rects[i] = SOL_RECT(pmx + 12 + i * sq, pmy + 12, sq, sq);
        }
    }
}

static void fao_sq_to_rect(const fao_game_t *g, int sq, sol_rect_t *out) {
    int f = sq & 7;
    int r = sq >> 3;
    int col = g->flipped ? (7 - f) : f;
    int row = g->flipped ? r : (7 - r);
    out->x = g->board_rect.x + col * g->sq_px;
    out->y = g->board_rect.y + row * g->sq_px;
    out->w = g->sq_px;
    out->h = g->sq_px;
}

static int fao_point_to_sq(const fao_game_t *g, int32_t x, int32_t y) {
    int col;
    int row;
    int f;
    int r;
    if (!sol_rect_contains_point(g->board_rect, x, y) || g->sq_px <= 0) {
        return -1;
    }
    col = (x - g->board_rect.x) / g->sq_px;
    row = (y - g->board_rect.y) / g->sq_px;
    if (col < 0 || col >= 8 || row < 0 || row >= 8) {
        return -1;
    }
    f = g->flipped ? (7 - col) : col;
    r = g->flipped ? row : (7 - row);
    return r * 8 + f;
}

static bool fao_game_is_over(const fao_game_t *g) {
    return g->resigned || g->time_out || g->status == FAO_STATUS_CHECKMATE ||
           g->status == FAO_STATUS_STALEMATE ||
           g->status == FAO_STATUS_DRAW_50 ||
           g->status == FAO_STATUS_DRAW_REP ||
           g->status == FAO_STATUS_DRAW_MATERIAL;
}

static void fao_commit_move(fao_game_t *g, fao_move_t m,
                            sol_rect_t from_start_px, bool from_drag) {
    fao_undo_t u;
    char san[12];
    sol_rect_t dst_r;

    fao_move_to_san_simple(&g->board, m, san);
    if (!fao_board_make_move(&g->board, m, &u)) {
        return;
    }

    if (g->timed) {
        fao_color_t moved_side = (fao_color_t)(g->board.side ^ 1);
        g->clock_ms[moved_side] += g->inc_ms;
    }

    if (g->history_count < FAO_MAX_HISTORY) {
        snprintf(g->history[g->history_count].san, 12, "%s", san);
        g->history[g->history_count].move = m;
        g->history_count++;
    }

    g->has_last_move = true;
    g->last_from = m.from;
    g->last_to = m.to;
    g->selected_sq = -1;

    fao_sq_to_rect(g, m.to, &dst_r);
    if (!from_drag) {
        fao_sq_to_rect(g, m.from, &from_start_px);
    }
    sol_spring_snap(&g->anim_x, from_start_px.x * SOL_ANIM_FX16_ONE);
    sol_spring_snap(&g->anim_y, from_start_px.y * SOL_ANIM_FX16_ONE);
    sol_spring_retarget(&g->anim_x, dst_r.x * SOL_ANIM_FX16_ONE);
    sol_spring_retarget(&g->anim_y, dst_r.y * SOL_ANIM_FX16_ONE);
    g->anim_active = true;

    g->status = fao_board_status(&g->board);
    g->legal_count = fao_gen_legal_moves(&g->board, g->legal_moves, 256);

    if (!fao_game_is_over(g) && (fao_color_t)g->board.side != g->human_side) {
        g->bot_thinking = true;
        g->bot_move_at_ms = sol_time_ms() + 180ull;
    } else {
        g->bot_thinking = false;
    }
}

void fao_game_start(fao_game_t *g, const fao_bot_cfg_t *cfg) {
    static const int64_t k_base_ms[5] = {0, 60000, 180000, 300000, 600000};
    static const int64_t k_inc_ms[5] = {0, 0, 2000, 0, 0};
    int tidx = (cfg != NULL) ? fao_clamp_i32(cfg->time_idx, 0, 4) : 0;

    memset(g, 0, sizeof(*g));
    g->initialized = true;
    fao_board_startpos(&g->board);
    g->legal_count = fao_gen_legal_moves(&g->board, g->legal_moves, 256);
    g->status = FAO_STATUS_ONGOING;

    if (cfg != NULL && cfg->side == FAO_SIDE_BLACK) {
        g->human_side = FAO_BLACK;
    } else if (cfg != NULL && cfg->side == FAO_SIDE_RANDOM) {
        g->human_side = (sol_time_ns() & 1ull) ? FAO_BLACK : FAO_WHITE;
    } else {
        g->human_side = FAO_WHITE;
    }

    g->flipped = (g->human_side == FAO_BLACK);
    g->bot_level = (cfg != NULL) ? fao_clamp_i32(cfg->level_idx, 0, 4) : 2;

    g->timed = (tidx > 0);
    g->clock_ms[FAO_WHITE] = k_base_ms[tidx];
    g->clock_ms[FAO_BLACK] = k_base_ms[tidx];
    g->inc_ms = k_inc_ms[tidx];

    g->selected_sq = -1;
    g->drag_sq = -1;

    sol_spring_init(&g->anim_x, 0, 950, 52);
    sol_spring_init(&g->anim_y, 0, 950, 52);
    g->anim_x.precision_fp16 = 16384; /* 0.25 px snap */
    g->anim_y.precision_fp16 = 16384;
    sol_spring_init(&g->btn_new_sp, 0, 280, 25);
    sol_spring_init(&g->btn_flip_sp, 0, 280, 25);
    sol_spring_init(&g->btn_resign_sp, 0, 280, 25);
    sol_spring_init(&g->btn_menu_sp, 0, 280, 25);

    if (g->human_side == FAO_BLACK) {
        g->bot_thinking = true;
        g->bot_move_at_ms = sol_time_ms() + 110ull;
    }
}

static bool fao_try_human_move(fao_game_t *g, int from_sq, int to_sq,
                               sol_rect_t drag_px, bool from_drag) {
    int i;
    int matches = 0;
    fao_move_t found = {0};

    for (i = 0; i < g->legal_count; ++i) {
        if (g->legal_moves[i].from == (uint8_t)from_sq &&
            g->legal_moves[i].to == (uint8_t)to_sq) {
            found = g->legal_moves[i];
            matches++;
        }
    }
    if (matches == 0) {
        return false;
    }
    if (matches > 1 || (found.flags & FAO_FLAG_PROMO) != 0u) {
        g->promo_pending = true;
        g->promo_from = from_sq;
        g->promo_to = to_sq;
        return true;
    }
    fao_commit_move(g, found, drag_px, from_drag);
    return true;
}

bool fao_game_update(fao_game_t *g, fao_app_t *app) {
    int32_t mx = app->mouse_x;
    int32_t my = app->mouse_y;
    bool hov_new, hov_flip, hov_resign, hov_menu;
    if (!g->initialized) {
        fao_game_start(g, &app->bot_cfg);
    }

    fao_game_layout(g, app->win_w, app->win_h);

    /* Step piece spring */
    if (g->anim_active) {
        sol_spring_step(&g->anim_x, app->dt_ms);
        sol_spring_step(&g->anim_y, app->dt_ms);
        if (sol_spring_is_settled(&g->anim_x) &&
            sol_spring_is_settled(&g->anim_y)) {
            g->anim_active = false;
        }
    }

    /* Clocks */
    if (g->timed && !fao_game_is_over(g) && g->history_count > 0) {
        g->clock_ms[g->board.side] -= (int64_t)app->dt_ms;
        if (g->clock_ms[g->board.side] <= 0) {
            g->clock_ms[g->board.side] = 0;
            g->time_out = true;
            g->time_loser = (fao_color_t)g->board.side;
            g->bot_thinking = false;
        }
    }

    /* Bot turn */
    if (g->bot_thinking && !fao_game_is_over(g) &&
        app->now_ms >= g->bot_move_at_ms) {
        fao_move_t bm;
        if (fao_bot_pick_move(&g->board, g->bot_level, sol_time_ns(), &bm)) {
            sol_rect_t dummy = {0, 0, 0, 0};
            fao_commit_move(g, bm, dummy, false);
        } else {
            g->bot_thinking = false;
        }
    }

    /* Side buttons */
    hov_new = sol_rect_contains_point(g->btn_new_rect, mx, my);
    hov_flip = sol_rect_contains_point(g->btn_flip_rect, mx, my);
    hov_resign = sol_rect_contains_point(g->btn_resign_rect, mx, my);
    hov_menu = sol_rect_contains_point(g->btn_menu_rect, mx, my);

    sol_spring_retarget(&g->btn_new_sp, hov_new ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&g->btn_flip_sp, hov_flip ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&g->btn_resign_sp, hov_resign ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&g->btn_menu_sp, hov_menu ? SOL_ANIM_FX16_ONE : 0);

    sol_spring_step(&g->btn_new_sp, app->dt_ms);
    sol_spring_step(&g->btn_flip_sp, app->dt_ms);
    sol_spring_step(&g->btn_resign_sp, app->dt_ms);
    sol_spring_step(&g->btn_menu_sp, app->dt_ms);

    if (app->mouse_released) {
        if (hov_menu) {
            return false;
        }
        if (hov_new) {
            fao_bot_cfg_t tmp_cfg;
            tmp_cfg.side =
                (g->human_side == FAO_WHITE) ? FAO_SIDE_WHITE : FAO_SIDE_BLACK;
            tmp_cfg.level_idx = g->bot_level;
            tmp_cfg.time_idx = 0;
            if (g->timed) {
                if (g->inc_ms == 2000)
                    tmp_cfg.time_idx = 2;
                else if (g->clock_ms[0] <= 70000)
                    tmp_cfg.time_idx = 1;
                else if (g->clock_ms[0] <= 310000)
                    tmp_cfg.time_idx = 3;
                else
                    tmp_cfg.time_idx = 4;
            }
            fao_game_start(g, &tmp_cfg);
            return true;
        }
        if (hov_flip) {
            g->flipped = !g->flipped;
            return true;
        }
        if (hov_resign && !fao_game_is_over(g)) {
            g->resigned = true;
            g->bot_thinking = false;
            return true;
        }
    }

    if (fao_game_is_over(g) || (fao_color_t)g->board.side != g->human_side) {
        g->dragging = false;
        return true;
    }

    /* Promotion modal input */
    if (g->promo_pending) {
        static const fao_piece_t k_pr[4] = {FAO_QUEEN, FAO_ROOK, FAO_BISHOP,
                                            FAO_KNIGHT};
        if (app->mouse_released) {
            int i;
            bool picked = false;
            for (i = 0; i < 4; ++i) {
                if (sol_rect_contains_point(g->promo_rects[i], mx, my)) {
                    int k;
                    for (k = 0; k < g->legal_count; ++k) {
                        fao_move_t m = g->legal_moves[k];
                        if (m.from == (uint8_t)g->promo_from &&
                            m.to == (uint8_t)g->promo_to &&
                            m.promo == (uint8_t)k_pr[i]) {
                            sol_rect_t dummy = {0, 0, 0, 0};
                            fao_commit_move(g, m, dummy, false);
                            picked = true;
                            break;
                        }
                    }
                    break;
                }
            }
            g->promo_pending = false;
            if (!picked) {
                g->selected_sq = -1;
            }
        }
        return true;
    }

    /* Board click & drag */
    if (app->mouse_pressed) {
        int sq = fao_point_to_sq(g, mx, my);
        if (sq >= 0) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            fao_board_piece_at(&g->board, sq, &col, &pt);

            if (pt != FAO_PIECE_NONE && col == g->human_side) {
                sol_rect_t sr;
                fao_sq_to_rect(g, sq, &sr);
                g->selected_sq = sq;
                g->dragging = true;
                g->drag_sq = sq;
                g->drag_off_x = mx - sr.x;
                g->drag_off_y = my - sr.y;
            } else if (g->selected_sq >= 0) {
                sol_rect_t dummy = {0, 0, 0, 0};
                if (!fao_try_human_move(g, g->selected_sq, sq, dummy, false)) {
                    g->selected_sq = -1;
                }
            }
        } else {
            g->selected_sq = -1;
        }
    }

    if (app->mouse_released && g->dragging) {
        int drop_sq = fao_point_to_sq(g, mx, my);
        sol_rect_t drag_px = SOL_RECT(mx - g->drag_off_x, my - g->drag_off_y,
                                      g->sq_px, g->sq_px);
        g->dragging = false;
        if (drop_sq >= 0 && drop_sq != g->drag_sq) {
            fao_try_human_move(g, g->drag_sq, drop_sq, drag_px, true);
        }
        g->drag_sq = -1;
    }

    return true;
}

static void fao_format_clock(int64_t ms, char out[16]) {
    int64_t sec;
    if (ms < 0) {
        ms = 0;
    }
    sec = (ms + 999) / 1000;
    snprintf(out, 16, "%02d:%02d", (int)(sec / 60), (int)(sec % 60));
}

static void fao_render_player_bar(fao_app_t *app, sol_cmd_list_t *cmds,
                                  sol_rect_t r, const char *name,
                                  bool active_turn, bool timed,
                                  int64_t clk_ms) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    sol_color_t bg =
        active_turn ? SOL_ARGB(230, 34, 42, 62) : SOL_ARGB(195, 22, 26, 38);
    sol_color_t brd = active_turn ? FAO_ACCENT : FAO_BORDER;

    sol_cmd_fill_rounded_rect_ex(cmds, r, SOL_CORNERS(12, 12, 12, 12), bg);
    sol_cmd_draw_rounded_rect(cmds, r, 12, active_turn ? 2 : 1, brd);
    fao_draw_text(cmds, f_bold, SOL_RECT(r.x + 14, r.y, r.w - 110, r.h), name,
                  16, active_turn ? SOL_COLOR_WHITE : FAO_TEXT_MUTED,
                  SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

    if (timed) {
        char cstr[16];
        sol_rect_t cr = SOL_RECT(r.x + r.w - 92, r.y + 7, 82, r.h - 14);
        fao_format_clock(clk_ms, cstr);
        sol_cmd_fill_rounded_rect_ex(cmds, cr, SOL_CORNERS(8, 8, 8, 8),
                                     (active_turn && clk_ms < 15000)
                                         ? SOL_RGB(165, 48, 56)
                                         : SOL_RGB(16, 20, 30));
        fao_draw_text(cmds, f_mono, cr, cstr, 15,
                      active_turn ? SOL_COLOR_WHITE : FAO_TEXT_MUTED,
                      SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }
}

void fao_game_render(const fao_game_t *g, fao_app_t *app,
                     const fao_piece_atlas_t *pa, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    sol_rect_t br = g->board_rect;
    int32_t sq = g->sq_px;
    int row;
    int col;
    int i;
    int king_check_sq = -1;

    if (g->status == FAO_STATUS_CHECK || g->status == FAO_STATUS_CHECKMATE) {
        uint64_t kbb = g->board.pieces[g->board.side][FAO_KING];
        if (kbb != 0ull) {
            int s = 0;
            while (((kbb >> s) & 1ull) == 0ull)
                s++;
            king_check_sq = s;
        }
    }

    /* Board frame & shadow */
    sol_cmd_box_shadow(cmds, SOL_RECT(br.x - 6, br.y - 6, br.w + 12, br.h + 12),
                       14, 0, 12, 28, 0, SOL_ARGB(180, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(br.x - 6, br.y - 6, br.w + 12, br.h + 12),
        SOL_CORNERS(14, 14, 14, 14), SOL_RGB(24, 28, 40));

    /* Squares */
    for (row = 0; row < 8; ++row) {
        for (col = 0; col < 8; ++col) {
            int f = g->flipped ? (7 - col) : col;
            int r = g->flipped ? row : (7 - row);
            int s_idx = r * 8 + f;
            bool light = ((r + f) & 1) != 0;
            bool is_last = g->has_last_move &&
                           (s_idx == g->last_from || s_idx == g->last_to);
            sol_rect_t sr = SOL_RECT(br.x + col * sq, br.y + row * sq, sq, sq);
            sol_color_t sc = light ? (is_last ? FAO_SQ_LAST_L : FAO_SQ_LIGHT)
                                   : (is_last ? FAO_SQ_LAST_D : FAO_SQ_DARK);

            sol_cmd_fill_rect(cmds, sr, sc);
            if (s_idx == g->selected_sq) {
                sol_cmd_fill_rect(cmds, sr, FAO_SQ_SEL);
            }
            if (s_idx == king_check_sq) {
                sol_cmd_fill_rect(cmds, sr, FAO_SQ_CHECK);
            }
        }
    }

    /* Coordinates */
    for (i = 0; i < 8; ++i) {
        char lbl[2] = {0, 0};
        int f = g->flipped ? (7 - i) : i;
        int r = g->flipped ? i : (7 - i);
        bool light_bot = ((r == 0) ? (f & 1) : ((0 + f) & 1)) != 0;
        (void)light_bot;
        lbl[0] = (char)('a' + f);
        fao_draw_text(
            cmds, f_mono,
            SOL_RECT(br.x + i * sq + sq - 14, br.y + br.h - 16, 12, 14), lbl,
            11, ((i + (g->flipped ? 0 : 7)) & 1) ? FAO_SQ_DARK : FAO_SQ_LIGHT,
            SOL_ALIGN_RIGHT, SOL_VALIGN_BOTTOM, SOL_WRAP_NONE);
        lbl[0] = (char)('1' + r);
        fao_draw_text(
            cmds, f_mono, SOL_RECT(br.x + 3, br.y + i * sq + 2, 12, 14), lbl,
            11, ((r + (g->flipped ? 7 : 0)) & 1) ? FAO_SQ_DARK : FAO_SQ_LIGHT,
            SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
    }

    /* Legal move hints */
    if (g->selected_sq >= 0 && !g->promo_pending) {
        for (i = 0; i < g->legal_count; ++i) {
            if (g->legal_moves[i].from == (uint8_t)g->selected_sq) {
                sol_rect_t tr;
                fao_sq_to_rect(g, g->legal_moves[i].to, &tr);
                if ((g->legal_moves[i].flags & FAO_FLAG_CAPTURE) != 0u) {
                    sol_cmd_draw_circle(cmds, tr.x + sq / 2, tr.y + sq / 2,
                                        (sq * 2) / 5, 4, FAO_RING_CAP);
                } else {
                    sol_cmd_fill_circle(cmds, tr.x + sq / 2, tr.y + sq / 2,
                                        sq / 6, FAO_DOT_MOVE);
                }
            }
        }
    }

    /* Pieces on board */
    {
        int s_idx;
        for (s_idx = 0; s_idx < 64; ++s_idx) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            sol_rect_t pr;

            if (g->dragging && s_idx == g->drag_sq) {
                continue;
            }
            if (g->anim_active && g->has_last_move && s_idx == g->last_to) {
                continue;
            }
            fao_board_piece_at(&g->board, s_idx, &col, &pt);
            if (pt == FAO_PIECE_NONE) {
                continue;
            }
            fao_sq_to_rect(g, s_idx, &pr);
            fao_pieces_draw(pa, cmds,
                            SOL_RECT(pr.x + 3, pr.y + 3, sq - 6, sq - 6), col,
                            pt);
        }

        /* Springing moved piece */
        if (g->anim_active && g->has_last_move &&
            !(g->dragging && g->drag_sq == g->last_to)) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            fao_board_piece_at(&g->board, g->last_to, &col, &pt);
            if (pt != FAO_PIECE_NONE) {
                int32_t ax = g->anim_x.value_fp16 / SOL_ANIM_FX16_ONE;
                int32_t ay = g->anim_y.value_fp16 / SOL_ANIM_FX16_ONE;
                fao_pieces_draw(pa, cmds,
                                SOL_RECT(ax + 3, ay + 3, sq - 6, sq - 6), col,
                                pt);
            }
        }

        /* Dragged piece on top with lift shadow */
        if (g->dragging && g->drag_sq >= 0) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            fao_board_piece_at(&g->board, g->drag_sq, &col, &pt);
            if (pt != FAO_PIECE_NONE) {
                int32_t dx = app->mouse_x - g->drag_off_x;
                int32_t dy = app->mouse_y - g->drag_off_y;
                int32_t lift = sq / 10;
                sol_cmd_fill_circle(cmds, dx + sq / 2, dy + sq / 2 + 8, sq / 3,
                                    SOL_ARGB(85, 0, 0, 0));
                fao_pieces_draw(pa, cmds,
                                SOL_RECT(dx - lift / 2, dy - lift / 2,
                                         sq + lift, sq + lift),
                                col, pt);
            }
        }
    }

    /* Right side panel */
    {
        int32_t px = g->btn_new_rect.x;
        int32_t pw = (g->btn_flip_rect.x + g->btn_flip_rect.w) - px;
        fao_color_t top_col = g->flipped ? FAO_WHITE : FAO_BLACK;
        fao_color_t bot_col = (fao_color_t)(top_col ^ 1);
        char top_name[48];
        char bot_name[48];
        const char *status_msg = "Your move";
        sol_color_t status_col = FAO_TEXT;
        sol_rect_t list_r = SOL_RECT(px, br.y + 104, pw, br.h - 266);

        if (top_col == g->human_side) {
            snprintf(top_name, sizeof(top_name), "You");
            snprintf(bot_name, sizeof(bot_name), "FaOBot Lv.%d",
                     g->bot_level + 1);
        } else {
            snprintf(top_name, sizeof(top_name), "FaOBot Lv.%d",
                     g->bot_level + 1);
            snprintf(bot_name, sizeof(bot_name), "You");
        }

        fao_render_player_bar(app, cmds, SOL_RECT(px, br.y, pw, 44), top_name,
                              !fao_game_is_over(g) &&
                                  (fao_color_t)g->board.side == top_col,
                              g->timed, g->clock_ms[top_col]);

        /* Status bar */
        if (g->resigned) {
            status_msg = "Resigned - Bot wins";
            status_col = FAO_GOLD;
        } else if (g->time_out) {
            status_msg = (g->time_loser == FAO_WHITE) ? "Time out - Black wins"
                                                      : "Time out - White wins";
            status_col = FAO_GOLD;
        } else if (g->status == FAO_STATUS_CHECKMATE) {
            status_msg = (g->board.side == FAO_WHITE)
                             ? "Checkmate - Black wins"
                             : "Checkmate - White wins";
            status_col = FAO_GOLD;
        } else if (g->status == FAO_STATUS_STALEMATE) {
            status_msg = "Stalemate - Draw";
            status_col = FAO_TEXT_MUTED;
        } else if (g->status == FAO_STATUS_DRAW_50 ||
                   g->status == FAO_STATUS_DRAW_REP ||
                   g->status == FAO_STATUS_DRAW_MATERIAL) {
            status_msg = "Draw";
            status_col = FAO_TEXT_MUTED;
        } else if (g->bot_thinking) {
            status_msg = "Bot thinking...";
            status_col = FAO_VIOLET;
        } else if (g->status == FAO_STATUS_CHECK) {
            status_msg = "Check!";
            status_col = SOL_RGB(245, 110, 115);
        } else if ((fao_color_t)g->board.side != g->human_side) {
            status_msg = "Opponent turn";
        }

        sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(px, br.y + 54, pw, 38),
                                     SOL_CORNERS(10, 10, 10, 10),
                                     SOL_ARGB(170, 20, 24, 36));
        fao_draw_text(cmds, f_bold, SOL_RECT(px + 12, br.y + 54, pw - 24, 38),
                      status_msg, 14, status_col, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

        /* Move list */
        sol_cmd_fill_rounded_rect_ex(cmds, list_r, SOL_CORNERS(12, 12, 12, 12),
                                     SOL_ARGB(175, 18, 22, 32));
        sol_cmd_draw_rounded_rect(cmds, list_r, 12, 1, FAO_BORDER);
        sol_cmd_set_clip(cmds, list_r);
        if (list_r.h > 60) {
            int max_rows = (list_r.h - 20) / 22;
            int total_rows = (g->history_count + 1) / 2;
            int start_row =
                (total_rows > max_rows) ? (total_rows - max_rows) : 0;
            int r_i;
            for (r_i = start_row; r_i < total_rows; ++r_i) {
                int32_t ry = list_r.y + 10 + (r_i - start_row) * 22;
                char row_num[16];
                int w_idx = r_i * 2;
                int b_idx = r_i * 2 + 1;
                snprintf(row_num, sizeof(row_num), "%d.", r_i + 1);
                fao_draw_text(cmds, f_mono, SOL_RECT(list_r.x + 12, ry, 36, 20),
                              row_num, 13, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                              SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                fao_draw_text(cmds, f_mono, SOL_RECT(list_r.x + 52, ry, 80, 20),
                              g->history[w_idx].san, 13, FAO_TEXT,
                              SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                if (b_idx < g->history_count) {
                    fao_draw_text(
                        cmds, f_mono, SOL_RECT(list_r.x + 138, ry, 80, 20),
                        g->history[b_idx].san, 13, FAO_TEXT, SOL_ALIGN_LEFT,
                        SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                }
            }
        }
        sol_cmd_set_clip(cmds, SOL_RECT(0, 0, app->win_w, app->win_h));
        fao_render_player_bar(
            app, cmds, SOL_RECT(px, br.y + br.h - 150, pw, 44), bot_name,
            !fao_game_is_over(g) && (fao_color_t)g->board.side == bot_col,
            g->timed, g->clock_ms[bot_col]);

        fao_render_small_btn(cmds, f_ui, g->btn_new_rect, "New Game",
                             g->btn_new_sp.value_fp16, true, false);
        fao_render_small_btn(cmds, f_ui, g->btn_flip_rect, "Flip",
                             g->btn_flip_sp.value_fp16, false, false);
        fao_render_small_btn(cmds, f_ui, g->btn_resign_rect, "Resign",
                             g->btn_resign_sp.value_fp16, false,
                             fao_game_is_over(g));
        fao_render_small_btn(cmds, f_ui, g->btn_menu_rect, "Menu",
                             g->btn_menu_sp.value_fp16, false, false);
    }

    /* Promotion picker overlay */
    if (g->promo_pending) {
        static const fao_piece_t k_pr[4] = {FAO_QUEEN, FAO_ROOK, FAO_BISHOP,
                                            FAO_KNIGHT};
        sol_rect_t box =
            SOL_RECT(g->promo_rects[0].x - 12, g->promo_rects[0].y - 12,
                     sq * 4 + 24, sq + 24);
        sol_cmd_fill_rect(cmds, br, SOL_ARGB(140, 8, 10, 18));
        sol_cmd_blur_rounded(cmds, box, 16, 12);
        sol_cmd_box_shadow(cmds, box, 16, 0, 10, 26, 0, SOL_ARGB(190, 0, 0, 0));
        sol_cmd_fill_rounded_rect_ex(cmds, box, SOL_CORNERS(16, 16, 16, 16),
                                     FAO_PANEL_BG);
        sol_cmd_draw_rounded_rect(cmds, box, 16, 1, FAO_BORDER_HI);

        for (i = 0; i < 4; ++i) {
            sol_rect_t pr = g->promo_rects[i];
            bool hov = sol_rect_contains_point(pr, app->mouse_x, app->mouse_y);
            if (hov) {
                sol_cmd_fill_rounded_rect_ex(cmds, pr,
                                             SOL_CORNERS(10, 10, 10, 10),
                                             SOL_ARGB(110, 98, 148, 255));
            }
            fao_pieces_draw(pa, cmds,
                            SOL_RECT(pr.x + 4, pr.y + 4, sq - 8, sq - 8),
                            g->human_side, k_pr[i]);
        }
    }
}
