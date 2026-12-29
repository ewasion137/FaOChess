/*
 * FaOChess - Move grading (11 grades) based on Win% sigmoid
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_REVIEW_H
#define FAO_REVIEW_H

#include "core/fao_board.h"

typedef enum fao_grade {
    FAO_GRADE_BRILLIANT = 0,
    FAO_GRADE_GREAT,
    FAO_GRADE_BEST,
    FAO_GRADE_GOOD,
    FAO_GRADE_BOOK,
    FAO_GRADE_TRICKY,
    FAO_GRADE_INACCURACY,
    FAO_GRADE_MISTAKE,
    FAO_GRADE_BLUNDER,
    FAO_GRADE_MISS,
    FAO_GRADE_FORCED,
    FAO_GRADE_COUNT
} fao_grade_t;

const char *fao_grade_name(fao_grade_t g);
double fao_cp_to_win_pct(int cp);

/* Evaluates move m played on position b (before move).
 * Returns false if cancelled by stop_flag. */
bool fao_review_grade_move(const fao_board_t *b, fao_move_t m, int ply_index,
                           int depth, int qdepth, const volatile int *stop_flag,
                           fao_grade_t *out_grade, int *out_after_white_cp);

#endif /* FAO_REVIEW_H */
