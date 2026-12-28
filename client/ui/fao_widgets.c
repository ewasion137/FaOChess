/*
 * FaOChess — Shared UI background, buttons & toast widgets
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ui/fao_theme.h"
#include "ui/fao_widgets.h"

#define FAO_ARCHIVE_FILE "faochess_archive.txt"

void fao_show_toast(fao_app_t *app, const char *msg) {
    snprintf(app->toast_text, sizeof(app->toast_text), "%s", msg);
    app->toast_until_ms = app->now_ms + 2400ull;
    sol_spring_retarget(&app->toast_sp, SOL_ANIM_FX16_ONE);
}

void fao_render_background(fao_app_t *app, sol_cmd_list_t *cmds) {
    int32_t w = app->win_w;
    int32_t h = app->win_h;
    int32_t tile = 84;
    uint64_t t = app->now_ms - app->start_ms;
    int32_t drift_x = (int32_t)((t / 35ull) % (uint64_t)(tile * 2));
    int32_t drift_y = (int32_t)((t / 55ull) % (uint64_t)(tile * 2));
    int32_t r;
    int32_t c;

    /* Keep CLEAR at index 0 for the fast GPU clear path */
    sol_cmd_clear(cmds, FAO_BG_TOP);
    sol_cmd_gradient_4(cmds, SOL_RECT(0, 0, w, h), SOL_RGB(12, 16, 28),
                       SOL_RGB(14, 15, 30), SOL_RGB(18, 22, 36),
                       SOL_RGB(11, 14, 24));

    for (r = -2; r * tile < h + tile * 2; ++r) {
        for (c = -2; c * tile < w + tile * 2; ++c) {
            if (((r + c) & 1) == 0) {
                int32_t x = c * tile + drift_x;
                int32_t y = r * tile + drift_y;
                sol_cmd_fill_rounded_rect_ex(
                    cmds, SOL_RECT(x + 4, y + 4, tile - 8, tile - 8),
                    SOL_CORNERS(10, 10, 10, 10), SOL_ARGB(14, 130, 165, 255));
            }
        }
    }

    sol_cmd_fill_circle(cmds, w / 2, h / 3, fao_clamp_i32(w / 4, 200, 380),
                        SOL_ARGB(18, 98, 148, 255));
}

void fao_render_small_btn(sol_cmd_list_t *cmds, sol_font_t *font, sol_rect_t r,
                          const char *label, int32_t sp_fp16, bool primary,
                          bool locked) {
    uint8_t t = fao_sp_u8(sp_fp16);
    sol_color_t bg = primary
                         ? sol_color_lerp(FAO_ACCENT, SOL_RGB(122, 168, 255), t)
                         : sol_color_lerp(SOL_ARGB(170, 30, 36, 52),
                                          SOL_ARGB(220, 44, 52, 74), t);
    sol_color_t brd = primary ? SOL_ARGB(190, 200, 225, 255)
                              : sol_color_lerp(FAO_BORDER, FAO_BORDER_HI, t);
    sol_color_t tc =
        locked ? FAO_TEXT_LOCK : (primary ? SOL_COLOR_WHITE : FAO_TEXT);

    sol_cmd_fill_rounded_rect_ex(cmds, r, SOL_CORNERS(12, 12, 12, 12), bg);
    sol_cmd_draw_rounded_rect(cmds, r, 12, 1, brd);
    fao_draw_text(cmds, font, r, label, 15, tc, SOL_ALIGN_CENTER,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
}

void fao_render_toast(fao_app_t *app, sol_cmd_list_t *cmds) {
    int32_t t_fp16 = app->toast_sp.value_fp16;
    sol_font_t *f_ui = fao_ui_font(app);
    int32_t tw;
    int32_t ty;
    uint8_t alpha;
    sol_rect_t tr;

    if (t_fp16 <= 256 || app->toast_text[0] == '\0') {
        return;
    }

    alpha = fao_sp_u8(t_fp16);
    tw = fao_clamp_i32(460, 260, app->win_w - 40);
    if (f_ui != NULL) {
        sol_text_style_t st = sol_text_style_default(SOL_COLOR_WHITE);
        sol_text_metrics_t m;
        st.px_height = 14;
        sol_text_measure(f_ui, app->toast_text, (size_t)-1, &st, 0,
                         SOL_WRAP_NONE, &m);
        tw = fao_clamp_i32(m.width + 44, 240, app->win_w - 40);
    }

    ty = fao_sp_lerp(app->win_h + 12, app->win_h - 82, t_fp16);
    tr = SOL_RECT(app->win_w / 2 - tw / 2, ty, tw, 44);

    sol_cmd_box_shadow(cmds, tr, 22, 0, 8, 18, 0,
                       SOL_ARGB((alpha * 150) / 255, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(cmds, tr, SOL_CORNERS(22, 22, 22, 22),
                                 SOL_ARGB((alpha * 235) / 255, 28, 34, 52));
    sol_cmd_draw_rounded_rect(cmds, tr, 22, 1,
                              SOL_ARGB((alpha * 120) / 255, 130, 175, 255));
    fao_draw_text(cmds, f_ui, tr, app->toast_text, 14,
                  SOL_ARGB(alpha, 238, 242, 252), SOL_ALIGN_CENTER,
                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
}

static bool fao_parse_archive_line(const char *line, fao_archive_entry_t *out) {
    char buf[FAO_MAX_UCI_STR + 160];
    char *p;
    char *fields[6];
    int count = 0;

    memset(out, 0, sizeof(*out));
    snprintf(buf, sizeof(buf), "%s", line);
    p = buf;
    fields[count++] = p;
    while (*p != '\0' && count < 6) {
        if (*p == '|') {
            *p = '\0';
            fields[count++] = p + 1;
        } else if (*p == '\r' || *p == '\n') {
            *p = '\0';
            break;
        }
        p++;
    }
    while (*p != '\0') {
        if (*p == '\r' || *p == '\n') {
            *p = '\0';
            break;
        }
        p++;
    }
    if (count < 5) {
        return false;
    }

    snprintf(out->date, sizeof(out->date), "%s", fields[0]);
    snprintf(out->opponent, sizeof(out->opponent), "%s", fields[1]);
    out->side = (fields[2][0] == 'B') ? 'B' : 'W';
    snprintf(out->result, sizeof(out->result), "%s", fields[3]);
    out->moves = (int32_t)atoi(fields[4]);
    if (count >= 6) {
        snprintf(out->moves_uci, sizeof(out->moves_uci), "%s", fields[5]);
    }
    return true;
}

void fao_archive_load(fao_app_t *app) {
    FILE *fp;
    char line[FAO_MAX_UCI_STR + 160];
    fao_archive_entry_t tmp[FAO_MAX_ARCHIVE];
    int n = 0;
    int i;

    app->archive_count = 0;
    fp = fopen(FAO_ARCHIVE_FILE, "r");
    if (fp == NULL) {
        return;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        fao_archive_entry_t e;
        if (!fao_parse_archive_line(line, &e)) {
            continue;
        }
        if (n < FAO_MAX_ARCHIVE) {
            tmp[n++] = e;
        } else {
            memmove(tmp, tmp + 1, sizeof(tmp[0]) * (FAO_MAX_ARCHIVE - 1));
            tmp[FAO_MAX_ARCHIVE - 1] = e;
        }
    }
    fclose(fp);

    /* Store newest first */
    for (i = 0; i < n; ++i) {
        app->archive[i] = tmp[n - 1 - i];
    }
    app->archive_count = n;
}

void fao_archive_append(fao_app_t *app, const char *opponent, char side,
                        const char *result, int32_t moves,
                        const char *moves_uci) {
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    fao_archive_entry_t e;
    FILE *fp;

    memset(&e, 0, sizeof(e));
    if (lt != NULL) {
        strftime(e.date, sizeof(e.date), "%Y-%m-%d %H:%M", lt);
    } else {
        snprintf(e.date, sizeof(e.date), "Unknown");
    }
    snprintf(e.opponent, sizeof(e.opponent), "%s", opponent);
    e.side = (side == 'B') ? 'B' : 'W';
    snprintf(e.result, sizeof(e.result), "%s", result);
    e.moves = moves;
    if (moves_uci != NULL) {
        snprintf(e.moves_uci, sizeof(e.moves_uci), "%s", moves_uci);
    }

    if (app->archive_count < FAO_MAX_ARCHIVE) {
        memmove(app->archive + 1, app->archive,
                sizeof(app->archive[0]) * (size_t)app->archive_count);
        app->archive_count++;
    } else {
        memmove(app->archive + 1, app->archive,
                sizeof(app->archive[0]) * (FAO_MAX_ARCHIVE - 1));
    }
    app->archive[0] = e;

    fp = fopen(FAO_ARCHIVE_FILE, "a");
    if (fp != NULL) {
        fprintf(fp, "%s|%s|%c|%s|%d|%s\n", e.date, e.opponent, e.side, e.result,
                (int)e.moves, e.moves_uci);
        fclose(fp);
    }
}
