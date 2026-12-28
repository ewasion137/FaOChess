/*
 * FaOChess - Interactive chessboard & bot match screen
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_GAME_H
#define FAO_GAME_H

#include "core/fao_board.h"
#include "fao_app.h"
#include "ui/fao_pieces.h"

#define FAO_MAX_HISTORY 512
#define FAO_MAX_ARROWS 32

typedef struct fao_arrow {
    uint8_t from;
    uint8_t to;
} fao_arrow_t;

typedef struct fao_bot_job fao_bot_job_t;
typedef struct fao_review_job fao_review_job_t;

enum {
    FAO_GRADE_BRILLIANT = 0,
    FAO_GRADE_GREAT,
    FAO_GRADE_BEST,
    FAO_GRADE_GOOD,
    FAO_GRADE_BOOK,
    FAO_GRADE_TRICKY,
    FAO_GRADE_MISTAKE,
    FAO_GRADE_BLUNDER,
    FAO_GRADE_COUNT
};

typedef struct fao_hist_entry {
    char san[12];
    fao_move_t move;
} fao_hist_entry_t;

typedef struct fao_game {
    bool initialized;
    fao_board_t board;
    fao_move_t legal_moves[256];
    int legal_count;
    fao_game_status_t status;

    fao_color_t human_side;
    fao_side_choice_t side_choice;
    bool flipped;
    bool resigned;
    bool time_out;
    bool archive_saved;
    fao_color_t time_loser;
    int32_t bot_elo;

    /* Clocks (milliseconds) */
    bool timed;
    int64_t clock_ms[2];
    int64_t inc_ms;
    bool bot_thinking;
    uint64_t bot_move_at_ms;
    fao_bot_job_t *bot_job;

    /* Post-game move review (in-memory only, not saved) */
    fao_review_job_t *review_job;
    bool review_started;
    bool review_done;
    int review_counts[FAO_GRADE_COUNT];

    /* Game-over modal buttons */
    sol_rect_t over_modal_rect;
    sol_rect_t btn_review_rect;
    sol_rect_t btn_newbot_rect;
    sol_rect_t btn_rematch_rect;
    sol_spring_t btn_review_sp;
    sol_spring_t btn_newbot_sp;
    sol_spring_t btn_rematch_sp;

    /* Interaction */
    int selected_sq;
    bool dragging;
    int drag_sq;
    int32_t drag_off_x;
    int32_t drag_off_y;

    /* Premove */
    bool has_premove;
    int premove_from;
    int premove_to;
    uint8_t premove_promo;

    /* Right-click annotations */
    bool sq_marked[64];
    fao_arrow_t arrows[FAO_MAX_ARROWS];
    int arrow_count;
    bool rdrag_active;
    int rdrag_from;

    /* Promotion modal */
    bool promo_pending;
    int promo_from;
    int promo_to;
    sol_rect_t promo_rects[4];

    /* Last move highlight + spring animation */
    bool has_last_move;
    int last_from;
    int last_to;
    sol_spring_t anim_x;
    sol_spring_t anim_y;
    bool anim_active;

    /* History */
    fao_hist_entry_t history[FAO_MAX_HISTORY];
    int history_count;

    /* Computed geometry & UI buttons */
    sol_rect_t sidebar_rect;
    sol_rect_t panel_rect;
    sol_rect_t top_profile_rect;
    sol_rect_t bot_profile_rect;
    sol_rect_t board_rect;
    int32_t sq_px;
    sol_rect_t btn_new_rect;
    sol_rect_t btn_flip_rect;
    sol_rect_t btn_resign_rect;
    sol_rect_t btn_friends_rect;
    sol_rect_t btn_online_rect;
    sol_rect_t btn_analysis_rect;
    sol_rect_t btn_menu_rect;
    sol_spring_t btn_new_sp;
    sol_spring_t btn_flip_sp;
    sol_spring_t btn_resign_sp;
    sol_spring_t btn_menu_sp;
} fao_game_t;

void fao_game_start(fao_game_t *g, const fao_bot_cfg_t *cfg);
void fao_game_shutdown(fao_game_t *g);
bool fao_game_update(fao_game_t *g, fao_app_t *app);
void fao_game_render(const fao_game_t *g, fao_app_t *app, const fao_piece_atlas_t *pa,
                     sol_cmd_list_t *cmds);

#endif /* FAO_GAME_H */
