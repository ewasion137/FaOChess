/*
 * FaOChess - Built-in alpha-beta chess bot
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_BOT_H
#define FAO_BOT_H

#include "fao_board.h"

/* Picks a move for b->side. level_idx: 0..4 (Beginner .. Monster). */
bool fao_bot_pick_move(const fao_board_t *b, int level_idx, uint64_t rng_seed, fao_move_t *out_move);

#endif /* FAO_BOT_H */
