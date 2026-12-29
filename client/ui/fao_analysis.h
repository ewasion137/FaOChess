/*
 * FaOChess - Infinite post-game & free analysis screen
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_ANALYSIS_H
#define FAO_ANALYSIS_H

#include "core/fao_board.h"
#include "fao_app.h"
#include "ui/fao_grade_icons.h"
#include "ui/fao_pieces.h"

#define FAO_ANALYSIS_MAX_MOVES 512
#define FAO_ANALYSIS_MAX_ARROWS 32

typedef struct fao_ana_entry {
    fao_move_t move;
    char san[12];
    bool has_grade;
    fao_grade_t grade;
} fao_ana_entry_t;

typedef struct fao_ana_arrow {
    uint8_t from;
    uint8_t to;
} fao_ana_arrow_t;

typedef struct fao_ana_job fao_ana_job_t;
typedef struct fao_ana_review_job fao_ana_review_job_t;

typedef struct fao_analysis {
    bool initialized;
    char title[64];
    bool flipped;

    fao_ana_entry_t moves[FAO_ANALYSIS_MAX_MOVES];
    int move_count;
    int cursor; /* 0..move_count */

    fao_board_t board;
    fao_move_t legal_moves[256];
    int legal_count;
    fao_game_status_t status;

    /* Last move highlight */
    bool has_last;
    int last_from;
    int last_to;

    /* Board interaction */
    int selected_sq;
    bool dragging;
    int drag_sq;
    int32_t drag_off_x;
    int32_t drag_off_y;

    /* Right-click annotations */
    bool sq_marked[64];
    fao_ana_arrow_t arrows[FAO_ANALYSIS_MAX_ARROWS];
    int arrow_count;
    bool rdrag_active;
    int rdrag_from;

    /* Per-move review worker (runs for any game opened from archive) */
    fao_ana_review_job_t *review_job;
    int grade_counts[FAO_GRADE_COUNT];
    bool review_done;

    /* Infinite engine worker */
    fao_ana_job_t *job;
    int eval_white_cp;
    int eval_depth;
    bool has_best;
    fao_move_t best_move;
    char best_san[12];
    int32_t eval_bar_sp; /* smoothed 0..1000 (500 = equal, 1000 = white winning) */

    /* Layout */
    sol_rect_t sidebar_rect;
    sol_rect_t eval_bar_rect;
    sol_rect_t board_rect;
    sol_rect_t panel_rect;
    sol_rect_t list_rect;
    int32_t sq_px;

    sol_rect_t btn_flip_rect;
    sol_rect_t btn_menu_rect;
    sol_rect_t btn_first_rect;
    sol_rect_t btn_prev_rect;
    sol_rect_t btn_next_rect;
    sol_rect_t btn_last_rect;
    sol_spring_t btn_flip_sp;
    sol_spring_t btn_menu_sp;
} fao_analysis_t;

void fao_analysis_start(fao_analysis_t *a, const char *title,
                        const char *moves_uci, bool flipped);
void fao_analysis_shutdown(fao_analysis_t *a);
bool fao_analysis_update(fao_analysis_t *a, fao_app_t *app);
void fao_analysis_render(const fao_analysis_t *a, fao_app_t *app,
                         const fao_piece_atlas_t *pa,
                         const fao_grade_atlas_t *ga, sol_cmd_list_t *cmds);

#endif /* FAO_ANALYSIS_H */
