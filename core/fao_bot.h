/*
 * FaOChess - Built-in alpha-beta chess bot
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_BOT_H
#define FAO_BOT_H

#include "fao_board.h"

/* Picks a move for b->side. elo is clamped to 100..4000. */
bool fao_bot_pick_move(const fao_board_t *b, int elo, uint64_t rng_seed, fao_move_t *out_move);

/* Same as fao_bot_pick_move, with optional wall-clock cap (0 = none) and stop flag. */
bool fao_bot_pick_move_ex(const fao_board_t *b, int elo, uint64_t rng_seed,
                          uint32_t max_ms, const volatile int *stop_flag,
                          fao_move_t *out_move);

/* Evaluates position from side-to-move perspective (centipawns; +-FAO_MATE for mate). */
bool fao_bot_search_depth(const fao_board_t *b, int depth, int qdepth,
                          uint32_t max_ms, const volatile int *stop_flag,
                          int *out_score_cp, fao_move_t *out_best_move);

int fao_bot_static_eval(const fao_board_t *b);
/* Returns best move + score and 2nd-best move + score (for move grading). */
bool fao_bot_search_top2(const fao_board_t *b, int depth, int qdepth,
                         uint32_t max_ms, const volatile int *stop_flag,
                         int *out_best_cp, fao_move_t *out_best_move,
                         int *out_second_cp, fao_move_t *out_second_move,
                         bool *out_has_second);

#endif /* FAO_BOT_H */
