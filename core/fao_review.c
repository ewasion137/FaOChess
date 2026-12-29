/*
 * FaOChess - Strict Win%-based move classifier (11 grades)
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>

#include "core/fao_bot.h"
#include "core/fao_review.h"

static const char *const k_grade_names[FAO_GRADE_COUNT] = {
    "Brilliant", "Great", "Best", "Good", "Book", "Tricky",
    "Inaccuracy", "Mistake", "Blunder", "Miss", "Forced"
};

static const int k_mat_val[6] = {100, 320, 330, 500, 900, 0};

const char *fao_grade_name(fao_grade_t g) {
    if ((int)g < 0 || g >= FAO_GRADE_COUNT) {
        return "";
    }
    return k_grade_names[g];
}

double fao_cp_to_win_pct(int cp) {
    if (cp >= 24000) {
        return 100.0;
    }
    if (cp <= -24000) {
        return 0.0;
    }
    return 50.0 + 50.0 * (2.0 / (1.0 + exp(-0.00368208 * (double)cp)) - 1.0);
}

/* True only when m puts a minor/major piece en prise to a cheaper attacker */
static bool fao_is_true_sacrifice(const fao_board_t *before, fao_move_t m,
                                  int best_cp) {
    fao_color_t us = (fao_color_t)before->side;
    fao_color_t them = (fao_color_t)(us ^ 1);
    fao_color_t dummy;
    fao_piece_t moved = FAO_PIECE_NONE;
    fao_piece_t captured = FAO_PIECE_NONE;
    int moved_v;
    int cap_v = 0;
    fao_board_t after = *before;
    fao_undo_t u;
    fao_move_t replies[256];
    int n_rep;
    int i;
    int cheapest_att = 10000;

    if (best_cp < -50 || best_cp > 600) {
        return false;
    }

    fao_board_piece_at(before, m.from, &dummy, &moved);
    if (moved < FAO_KNIGHT || moved > FAO_QUEEN) {
        return false;
    }
    moved_v = k_mat_val[moved];

    if ((m.flags & FAO_FLAG_CAPTURE) != 0u) {
        fao_board_piece_at(before, m.to, &dummy, &captured);
        if (captured < 6) {
            cap_v = k_mat_val[captured];
        }
        /* Taking equal or higher value piece is a trade/capture, not a sac */
        if (cap_v >= moved_v) {
            return false;
        }
    }

    if (!fao_board_make_move(&after, m, &u)) {
        return false;
    }
    if (!fao_board_is_square_attacked(&after, m.to, them)) {
        return false;
    }

    n_rep = fao_gen_legal_moves(&after, replies, 256);
    for (i = 0; i < n_rep; ++i) {
        if (replies[i].to == m.to) {
            fao_piece_t att = FAO_PIECE_NONE;
            fao_board_piece_at(&after, replies[i].from, &dummy, &att);
            if (att < 6 && k_mat_val[att] < cheapest_att) {
                cheapest_att = k_mat_val[att];
            }
        }
    }
    return (cheapest_att < moved_v - cap_v);
}

bool fao_review_grade_move(const fao_board_t *b, fao_move_t m, int ply_index,
                           int depth, int qdepth, const volatile int *stop_flag,
                           fao_grade_t *out_grade, int *out_after_white_cp) {
    fao_move_t legal[256];
    int n_legal = fao_gen_legal_moves(b, legal, 256);
    fao_move_t best_m = {0};
    fao_move_t second_m = {0};
    int best_cp = 0;
    int second_cp = -30000;
    bool has_second = false;
    fao_board_t after = *b;
    fao_undo_t u;
    int after_cp = 0;
    double best_win;
    double after_win;
    double second_win;
    double loss_win;
    bool is_best;
    int sign_white = (b->side == FAO_WHITE) ? 1 : -1;

    if (n_legal <= 0) {
        return false;
    }

    if (n_legal == 1) {
        *out_grade = FAO_GRADE_FORCED;
        if (out_after_white_cp != NULL && fao_board_make_move(&after, m, &u)) {
            int opp_cp = 0;
            fao_move_t dummy = {0};
            if (fao_bot_search_depth(&after, 1, qdepth, 0u, stop_flag, &opp_cp,
                                     &dummy)) {
                *out_after_white_cp = (-opp_cp) * sign_white;
            }
        }
        return true;
    }

    if (!fao_bot_search_top2(b, depth, qdepth, 0u, stop_flag, &best_cp, &best_m,
                             &second_cp, &second_m, &has_second)) {
        return false;
    }

    if (!fao_board_make_move(&after, m, &u)) {
        return false;
    }

    is_best = (m.from == best_m.from && m.to == best_m.to &&
               m.promo == best_m.promo);

    if (is_best) {
        after_cp = best_cp;
    } else {
        int opp_cp = 0;
        fao_move_t opp_b = {0};
        if (fao_gen_legal_moves(&after, legal, 256) == 0) {
            after_cp = fao_board_in_check(&after, (fao_color_t)after.side)
                           ? 25000
                           : 0;
        } else if (!fao_bot_search_depth(&after, depth - 1 > 1 ? depth - 1 : 1,
                                         qdepth, 0u, stop_flag, &opp_cp,
                                         &opp_b)) {
            return false;
        } else {
            after_cp = -opp_cp;
        }
    }

    if (out_after_white_cp != NULL) {
        *out_after_white_cp = after_cp * sign_white;
    }

    best_win = fao_cp_to_win_pct(best_cp);
    after_win = fao_cp_to_win_pct(after_cp);
    second_win = has_second ? fao_cp_to_win_pct(second_cp) : best_win;
    loss_win = best_win - after_win;
    if (loss_win < 0.0) {
        loss_win = 0.0;
    }

    /* Opening book only if the move stays sound */
    if (ply_index < 6 && loss_win <= 4.0) {
        *out_grade = FAO_GRADE_BOOK;
        return true;
    }

    /* Brilliant: rare true sacrifice, sound position, clearly better than #2 */
    if (is_best && has_second && (best_cp - second_cp) >= 120 &&
        fao_is_true_sacrifice(b, m, best_cp)) {
        *out_grade = FAO_GRADE_BRILLIANT;
        return true;
    }

    /* Miss: threw away a big advantage or forced mate */
    if (!is_best && (best_cp >= 250 || best_cp >= 24000) &&
        loss_win >= 16.0) {
        *out_grade = FAO_GRADE_MISS;
        return true;
    }

    /* Blunder / Mistake / Inaccuracy */
    if (after_cp <= -24000 && best_cp > -24000) {
        *out_grade = FAO_GRADE_BLUNDER;
        return true;
    }
    if (loss_win >= 20.0) {
        *out_grade = FAO_GRADE_BLUNDER;
        return true;
    }
    if (loss_win >= 10.0) {
        *out_grade = FAO_GRADE_MISTAKE;
        return true;
    }
    if (loss_win >= 5.0) {
        *out_grade = FAO_GRADE_INACCURACY;
        return true;
    }

    /* Great: only strong move */
    if (is_best && has_second && best_win >= 35.0 && second_cp < 500 &&
        (best_win - second_win) >= 12.0) {
        *out_grade = FAO_GRADE_GREAT;
        return true;
    }

    /* Tricky: small loss, not lost, forces a narrow reply from the opponent */
    if (!is_best && loss_win <= 4.5 && after_cp >= -100 && after_cp <= 550) {
        int ob = 0;
        int os = -30000;
        bool ohs = false;
        fao_move_t om1 = {0}, om2 = {0};
        if (fao_bot_search_top2(&after, 2, 2, 0u, stop_flag, &ob, &om1, &os,
                                &om2, &ohs) &&
            ohs) {
            double gap = fao_cp_to_win_pct(ob) - fao_cp_to_win_pct(os);
            if (gap >= 14.0) {
                *out_grade = FAO_GRADE_TRICKY;
                return true;
            }
        }
    }

    if (is_best || loss_win <= 1.5) {
        *out_grade = FAO_GRADE_BEST;
        return true;
    }

    *out_grade = FAO_GRADE_GOOD;
    return true;
}
