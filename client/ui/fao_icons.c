/*
 * FaOChess — Procedural vector UI icons
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ui/fao_icons.h"
#include "ui/fao_theme.h"

void fao_draw_lock_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy,
                        int32_t size, sol_color_t col) {
    int32_t bw = size;
    int32_t bh = (size * 7) / 10;
    int32_t bx = cx - bw / 2;
    int32_t by = cy - bh / 2 + size / 6;
    int32_t sr = bw / 3;
    int32_t thick = fao_clamp_i32(size / 8, 2, 4);

    sol_cmd_draw_circle(cmds, cx, by + 1, sr, thick, col);
    sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(bx, by, bw, bh),
                                 SOL_CORNERS(4, 4, 4, 4), col);
    sol_cmd_fill_circle(cmds, cx, by + bh / 2 - 1,
                        fao_clamp_i32(size / 9, 2, 4), SOL_RGB(22, 26, 37));
    sol_cmd_fill_rect(cmds, SOL_RECT(cx - 1, by + bh / 2, 2, bh / 4),
                      SOL_RGB(22, 26, 37));
}

void fao_draw_bot_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy,
                       int32_t size, sol_color_t col) {
    int32_t hw = size / 2;
    int32_t hh = (size * 2) / 5;
    int32_t bx = cx - hw;
    int32_t by = cy - hh + 3;

    sol_cmd_draw_line_aa(cmds, cx, by, cx, by - size / 4, 2, col);
    sol_cmd_fill_circle(cmds, cx, by - size / 4 - 2, 3, FAO_GOLD);
    sol_cmd_draw_rounded_rect(cmds, SOL_RECT(bx, by, hw * 2, hh * 2), 7, 2,
                              col);
    sol_cmd_fill_circle(cmds, cx - size / 6, cy + 2, 3, SOL_COLOR_WHITE);
    sol_cmd_fill_circle(cmds, cx + size / 6, cy + 2, 3, SOL_COLOR_WHITE);
    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(cx - size / 3, cy + hh - 4, (size * 2) / 3, 3),
        SOL_CORNERS(2, 2, 2, 2), sol_color_with_alpha(col, 140u));
}

void fao_draw_friend_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy,
                          int32_t size, sol_color_t col) {
    int32_t r = size / 5;
    sol_cmd_fill_circle(cmds, cx - size / 6, cy - size / 6, r, col);
    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(cx - size / 2, cy + 2, (size * 3) / 5, size / 3),
        SOL_CORNERS(8, 8, 3, 3), col);
    sol_cmd_fill_circle(cmds, cx + size / 4, cy - size / 8, (r * 4) / 5,
                        sol_color_with_alpha(col, 175u));
    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(cx + 2, cy + 4, (size * 2) / 5, size / 4),
        SOL_CORNERS(7, 7, 3, 3), sol_color_with_alpha(col, 175u));
}

void fao_draw_globe_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy,
                         int32_t size, sol_color_t col) {
    int32_t r = (size * 2) / 5;
    sol_cmd_draw_circle(cmds, cx, cy, r, 2, col);
    sol_cmd_draw_line_aa(cmds, cx - r, cy, cx + r, cy, 2, col);
    sol_cmd_draw_line_aa(cmds, cx, cy - r, cx, cy + r, 2, col);
    sol_cmd_draw_line_aa(cmds, cx - (r * 3) / 4, cy - r / 2, cx + (r * 3) / 4,
                         cy - r / 2, 1, sol_color_with_alpha(col, 160u));
    sol_cmd_draw_line_aa(cmds, cx - (r * 3) / 4, cy + r / 2, cx + (r * 3) / 4,
                         cy + r / 2, 1, sol_color_with_alpha(col, 160u));
}

void fao_draw_chart_icon(sol_cmd_list_t *cmds, int32_t cx, int32_t cy,
                         int32_t size, sol_color_t col) {
    int32_t base_y = cy + size / 3;
    int32_t bw = fao_clamp_i32(size / 6, 4, 8);
    int32_t gap = bw + 3;

    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(cx - gap - bw / 2, base_y - size / 4, bw, size / 4),
        SOL_CORNERS(2, 2, 1, 1), col);
    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(cx - bw / 2, base_y - size / 2, bw, size / 2),
        SOL_CORNERS(2, 2, 1, 1), col);
    sol_cmd_fill_rounded_rect_ex(cmds,
                                 SOL_RECT(cx + gap - bw / 2,
                                          base_y - (size * 2) / 3, bw,
                                          (size * 2) / 3),
                                 SOL_CORNERS(2, 2, 1, 1), col);
}
