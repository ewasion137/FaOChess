/*
 * FaOChess - Built-in alpha-beta chess bot
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fao_bot.h"

#define FAO_INF 30000
#define FAO_MATE 25000

static const int k_piece_val[6] = {100, 320, 330, 500, 900, 0};

static const int k_pst_center[64] = {
    -10, -5, 0,  0,  0,  0,  -5, -10, -5,  0,  5,  5,  5,  5,  0,  -5,
    0,   5,  10, 15, 15, 10, 5,  0,   0,   5,  15, 22, 22, 15, 5,  0,
    0,   5,  15, 22, 22, 15, 5,  0,   0,   5,  10, 15, 15, 10, 5,  0,
    -5,  0,  5,  5,  5,  5,  0,  -5,  -10, -5, 0,  0,  0,  0,  -5, -10};

static int fao_eval(const fao_board_t *b) {
    int score = 0;
    int s;
    int p;
    for (s = 0; s < 2; ++s) {
        int sign = (s == FAO_WHITE) ? 1 : -1;
        for (p = 0; p < 6; ++p) {
            uint64_t bb = b->pieces[s][p];
            while (bb != 0ull) {
                int sq;
#if defined(__GNUC__) || defined(__clang__)
                sq = __builtin_ctzll(bb);
#else
                sq = 0;
                while (((bb >> sq) & 1ull) == 0ull)
                    sq++;
#endif
                bb &= bb - 1ull;
                score += sign * k_piece_val[p];
                if (p == FAO_PAWN) {
                    int adv = (s == FAO_WHITE) ? (sq >> 3) : (7 - (sq >> 3));
                    score += sign * (adv * 6 + k_pst_center[sq] / 2);
                } else if (p != FAO_KING) {
                    score += sign * k_pst_center[sq];
                }
            }
        }
    }
    return (b->side == FAO_WHITE) ? score : -score;
}

static int fao_score_move(const fao_board_t *b, fao_move_t m) {
    int sc = 0;
    if ((m.flags & FAO_FLAG_CAPTURE) != 0u) {
        fao_piece_t cap = FAO_PIECE_NONE;
        fao_piece_t att = FAO_PIECE_NONE;
        fao_color_t c;
        fao_board_piece_at(b, m.to, &c, &cap);
        fao_board_piece_at(b, m.from, &c, &att);
        sc += 1000 + ((cap < 6) ? k_piece_val[cap] : 100) -
              ((att < 6) ? k_piece_val[att] / 10 : 0);
    }
    if ((m.flags & FAO_FLAG_PROMO) != 0u) {
        sc += 800 + ((m.promo < 6) ? k_piece_val[m.promo] : 900);
    }
    sc += k_pst_center[m.to] - k_pst_center[m.from];
    return sc;
}

static void fao_sort_moves(const fao_board_t *b, fao_move_t *moves, int n) {
    int scores[256];
    int i;
    for (i = 0; i < n; ++i) {
        scores[i] = fao_score_move(b, moves[i]);
    }
    for (i = 1; i < n; ++i) {
        fao_move_t km = moves[i];
        int ks = scores[i];
        int j = i - 1;
        while (j >= 0 && scores[j] < ks) {
            moves[j + 1] = moves[j];
            scores[j + 1] = scores[j];
            j--;
        }
        moves[j + 1] = km;
        scores[j + 1] = ks;
    }
}

static int fao_quiesce(fao_board_t *b, int alpha, int beta, int qdepth) {
    int stand = fao_eval(b);
    fao_move_t moves[256];
    int n;
    int i;

    if (stand >= beta) {
        return beta;
    }
    if (stand > alpha) {
        alpha = stand;
    }
    if (qdepth <= 0) {
        return alpha;
    }

    n = fao_gen_legal_moves(b, moves, 256);
    fao_sort_moves(b, moves, n);
    for (i = 0; i < n; ++i) {
        fao_undo_t u;
        int sc;
        if ((moves[i].flags & (FAO_FLAG_CAPTURE | FAO_FLAG_PROMO)) == 0u) {
            continue;
        }
        if (!fao_board_make_move(b, moves[i], &u)) {
            continue;
        }
        sc = -fao_quiesce(b, -beta, -alpha, qdepth - 1);
        fao_board_unmake_move(b, moves[i], &u);
        if (sc >= beta) {
            return beta;
        }
        if (sc > alpha) {
            alpha = sc;
        }
    }
    return alpha;
}

static int fao_alphabeta(fao_board_t *b, int depth, int ply, int alpha,
                         int beta) {
    fao_move_t moves[256];
    int n;
    int i;

    if (b->halfmove >= 100u) {
        return 0;
    }
    if (depth <= 0) {
        return fao_quiesce(b, alpha, beta, 4);
    }

    n = fao_gen_legal_moves(b, moves, 256);
    if (n == 0) {
        return fao_board_in_check(b, (fao_color_t)b->side) ? (-FAO_MATE + ply)
                                                           : 0;
    }

    fao_sort_moves(b, moves, n);
    for (i = 0; i < n; ++i) {
        fao_undo_t u;
        int sc;
        if (!fao_board_make_move(b, moves[i], &u)) {
            continue;
        }
        sc = -fao_alphabeta(b, depth - 1, ply + 1, -beta, -alpha);
        fao_board_unmake_move(b, moves[i], &u);
        if (sc >= beta) {
            return beta;
        }
        if (sc > alpha) {
            alpha = sc;
        }
    }
    return alpha;
}

bool fao_bot_pick_move(const fao_board_t *b, int level_idx, uint64_t rng_seed,
                       fao_move_t *out_move) {
    fao_move_t moves[256];
    int n = fao_gen_legal_moves(b, moves, 256);
    fao_board_t tmp = *b;
    int depth;
    int qdepth;
    int noise_cp;
    int blunder_pct;
    int best_sc = -FAO_INF;
    int best_idx = 0;
    int i;

    if (n <= 0 || out_move == NULL) {
        return false;
    }

    rng_seed = rng_seed * 6364136223846793005ull + 1442695040888963407ull;

    if (level_idx <= 0) {
        /* Beginner (~500-600): no quiescence, frequent random mistakes */
        depth = 1;
        qdepth = 0;
        noise_cp = 260;
        blunder_pct = 30;
    } else if (level_idx == 1) {
        /* Amateur (~900-1000) */
        depth = 1;
        qdepth = 1;
        noise_cp = 140;
        blunder_pct = 10;
    } else if (level_idx == 2) {
        /* Club (~1300-1400) */
        depth = 2;
        qdepth = 2;
        noise_cp = 45;
        blunder_pct = 0;
    } else if (level_idx == 3) {
        /* Strong (~1700-1800) */
        depth = 3;
        qdepth = 4;
        noise_cp = 0;
        blunder_pct = 0;
    } else {
        /* Built-in max before Stockfish UCI hookup */
        depth = 4;
        qdepth = 4;
        noise_cp = 0;
        blunder_pct = 0;
    }

    if (blunder_pct > 0 && (int)((rng_seed >> 33) % 100u) < blunder_pct) {
        rng_seed = rng_seed * 6364136223846793005ull + 1442695040888963407ull;
        *out_move = moves[(size_t)((rng_seed >> 33) % (uint64_t)n)];
        return true;
    }

    fao_sort_moves(&tmp, moves, n);

    for (i = 0; i < n; ++i) {
        fao_undo_t u;
        int sc;
        if (!fao_board_make_move(&tmp, moves[i], &u)) {
            continue;
        }
        if (depth <= 1) {
            sc = -fao_quiesce(&tmp, -FAO_INF, FAO_INF, qdepth);
        } else {
            sc = -fao_alphabeta(&tmp, depth - 1, 1, -FAO_INF, FAO_INF);
        }
        fao_board_unmake_move(&tmp, moves[i], &u);

        if (noise_cp > 0) {
            rng_seed =
                rng_seed * 6364136223846793005ull + 1442695040888963407ull;
            sc += (int)((rng_seed >> 33) % (uint64_t)(noise_cp * 2 + 1)) -
                  noise_cp;
        }
        if (sc > best_sc) {
            best_sc = sc;
            best_idx = i;
        }
    }

    *out_move = moves[best_idx];
    return true;
}
