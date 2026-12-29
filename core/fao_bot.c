/*
 * FaOChess - Built-in alpha-beta chess bot with Elo scaling (100..4000)
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fao_bot.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static uint64_t fao_bot_now_ms(void) { return (uint64_t)GetTickCount64(); }
#else
#include <sys/time.h>
static uint64_t fao_bot_now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000ull + (uint64_t)(tv.tv_usec / 1000);
}
#endif

#define FAO_INF 30000
#define FAO_MATE 25000

typedef struct fao_search {
    uint64_t nodes;
    uint64_t max_nodes;
    uint64_t deadline_ms;
    const volatile int *stop_flag;
    bool aborted;
} fao_search_t;

static bool fao_search_should_stop(fao_search_t *sr) {
    sr->nodes++;
    if (sr->max_nodes > 0u && sr->nodes >= sr->max_nodes) {
        sr->aborted = true;
        return true;
    }
    if ((sr->nodes & 1023ull) == 0ull) {
        if (sr->stop_flag != NULL && *sr->stop_flag) {
            sr->aborted = true;
            return true;
        }
        if (sr->deadline_ms > 0u && fao_bot_now_ms() >= sr->deadline_ms) {
            sr->aborted = true;
            return true;
        }
    }
    return false;
}

static const int k_piece_val[6] = {100, 320, 330, 500, 900, 0};

static const int k_pst_center[64] = {
    -10, -5, 0,  0,  0,  0,  -5, -10, -5,  0,  5,  5,  5,  5,  0,  -5,
    0,   5,  10, 15, 15, 10, 5,  0,   0,   5,  15, 22, 22, 15, 5,  0,
    0,   5,  15, 22, 22, 15, 5,  0,   0,   5,  10, 15, 15, 10, 5,  0,
    -5,  0,  5,  5,  5,  5,  0,  -5,  -10, -5, 0,  0,  0,  0,  -5, -10};

static int fao_ctz_bot(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll(x);
#else
    int c = 0;
    while ((x & 1ull) == 0ull) {
        x >>= 1;
        c++;
    }
    return c;
#endif
}

static int fao_eval(const fao_board_t *b) {
    int score = 0;
    int s;
    int p;
    for (s = 0; s < 2; ++s) {
        int sign = (s == FAO_WHITE) ? 1 : -1;
        for (p = 0; p < 6; ++p) {
            uint64_t bb = b->pieces[s][p];
            while (bb != 0ull) {
                int sq = fao_ctz_bot(bb);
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

static int fao_score_move(const fao_board_t *b, fao_move_t m,
                          fao_move_t pv_move, bool has_pv) {
    int sc = 0;
    if (has_pv && m.from == pv_move.from && m.to == pv_move.to &&
        m.promo == pv_move.promo) {
        return 100000;
    }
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

static void fao_sort_moves(const fao_board_t *b, fao_move_t *moves, int n,
                           fao_move_t pv_move, bool has_pv) {
    int scores[256];
    int i;
    for (i = 0; i < n; ++i) {
        scores[i] = fao_score_move(b, moves[i], pv_move, has_pv);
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

static int fao_quiesce(fao_board_t *b, fao_search_t *sr, int alpha, int beta,
                       int qdepth) {
    int stand;
    fao_move_t moves[256];
    fao_move_t dummy = {0};
    int n;
    int i;

    if (fao_search_should_stop(sr)) {
        return 0;
    }

    stand = fao_eval(b);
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
    fao_sort_moves(b, moves, n, dummy, false);
    for (i = 0; i < n; ++i) {
        fao_undo_t u;
        int sc;
        if ((moves[i].flags & (FAO_FLAG_CAPTURE | FAO_FLAG_PROMO)) == 0u) {
            continue;
        }
        if (!fao_board_make_move(b, moves[i], &u)) {
            continue;
        }
        sc = -fao_quiesce(b, sr, -beta, -alpha, qdepth - 1);
        fao_board_unmake_move(b, moves[i], &u);
        if (sr->aborted) {
            return 0;
        }
        if (sc >= beta) {
            return beta;
        }
        if (sc > alpha) {
            alpha = sc;
        }
    }
    return alpha;
}

static int fao_alphabeta(fao_board_t *b, fao_search_t *sr, int depth,
                         int qdepth, int ply, int alpha, int beta) {
    fao_move_t moves[256];
    fao_move_t dummy = {0};
    int n;
    int i;

    if (fao_search_should_stop(sr)) {
        return 0;
    }
    if (b->halfmove >= 100u) {
        return 0;
    }
    if (depth <= 0) {
        return fao_quiesce(b, sr, alpha, beta, qdepth);
    }

    n = fao_gen_legal_moves(b, moves, 256);
    if (n == 0) {
        return fao_board_in_check(b, (fao_color_t)b->side) ? (-FAO_MATE + ply)
                                                           : 0;
    }

    fao_sort_moves(b, moves, n, dummy, false);
    for (i = 0; i < n; ++i) {
        fao_undo_t u;
        int sc;
        if (!fao_board_make_move(b, moves[i], &u)) {
            continue;
        }
        sc = -fao_alphabeta(b, sr, depth - 1, qdepth, ply + 1, -beta, -alpha);
        fao_board_unmake_move(b, moves[i], &u);
        if (sr->aborted) {
            return 0;
        }
        if (sc >= beta) {
            return beta;
        }
        if (sc > alpha) {
            alpha = sc;
        }
    }
    return alpha;
}

static uint64_t fao_rng_next(uint64_t *seed) {
    *seed = (*seed) * 6364136223846793005ull + 1442695040888963407ull;
    return (*seed) >> 33;
}

bool fao_bot_pick_move(const fao_board_t *b, int elo, uint64_t rng_seed,
                       fao_move_t *out_move) {
    return fao_bot_pick_move_ex(b, elo, rng_seed, 0u, NULL, out_move);
}

bool fao_bot_pick_move_ex(const fao_board_t *b, int elo, uint64_t rng_seed,
                          uint32_t max_ms, const volatile int *stop_flag,
                          fao_move_t *out_move) {
    fao_move_t moves[256];
    int n = fao_gen_legal_moves(b, moves, 256);
    fao_board_t tmp = *b;
    fao_move_t best_move;
    int max_depth;
    int qdepth;
    int noise_cp;
    int blunder_pct;
    uint64_t node_cap = 0u;
    uint64_t deadline_ms = (max_ms > 0u) ? (fao_bot_now_ms() + max_ms) : 0u;
    int d;
    bool has_best = false;

    if (n <= 0 || out_move == NULL) {
        return false;
    }

    if (elo < 100)
        elo = 100;
    if (elo > 4000)
        elo = 4000;

    if (elo < 400) {
        /* 100..399: frequent blunders, shallow vision */
        max_depth = 1;
        qdepth = 0;
        noise_cp = 520 - (elo - 100); /* 520..220 */
        blunder_pct = 65 - ((elo - 100) * 45) / 300;
    } else if (elo < 800) {
        /* 400..799: sees mate-in-1, misses tactics */
        max_depth = 2;
        qdepth = 0;
        noise_cp = 210 - ((elo - 400) * 110) / 400; /* 210..100 */
        blunder_pct = 0;
    } else if (elo < 1200) {
        max_depth = 2;
        qdepth = 1;
        noise_cp = 100 - ((elo - 800) * 55) / 400; /* 100..45 */
        blunder_pct = 0;
    } else if (elo < 1600) {
        max_depth = 2;
        qdepth = 3;
        noise_cp = 45 - ((elo - 1200) * 35) / 400; /* 45..10 */
        blunder_pct = 0;
    } else if (elo < 2200) {
        max_depth = 3;
        qdepth = 4;
        noise_cp = (2200 - elo) / 50; /* 12..0 */
        blunder_pct = 0;
        node_cap = 200000ull;
    } else if (elo < 3000) {
        max_depth = 4;
        qdepth = 4;
        noise_cp = 0;
        blunder_pct = 0;
        node_cap = 350000ull;
    } else {
        max_depth = (elo >= 4000) ? 5 : 4;
        qdepth = 5;
        noise_cp = 0;
        blunder_pct = 0;
        node_cap = 0u;
    }

    if (blunder_pct > 0 &&
        (int)(fao_rng_next(&rng_seed) % 100u) < blunder_pct) {
        *out_move = moves[(size_t)(fao_rng_next(&rng_seed) % (uint64_t)n)];
        return true;
    }

    best_move = moves[0];

    for (d = 1; d <= max_depth; ++d) {
        fao_search_t sr;
        int best_sc = -FAO_INF;
        fao_move_t iter_best = best_move;
        int i;

        sr.nodes = 0u;
        sr.max_nodes = node_cap;
        sr.deadline_ms = deadline_ms;
        sr.stop_flag = stop_flag;
        sr.aborted = false;

        fao_sort_moves(&tmp, moves, n, best_move, has_best);

        for (i = 0; i < n; ++i) {
            fao_undo_t u;
            int sc;
            if (!fao_board_make_move(&tmp, moves[i], &u)) {
                continue;
            }
            if (d <= 1) {
                sc = -fao_quiesce(&tmp, &sr, -FAO_INF, FAO_INF, qdepth);
            } else {
                sc = -fao_alphabeta(&tmp, &sr, d - 1, qdepth, 1, -FAO_INF,
                                    FAO_INF);
            }
            fao_board_unmake_move(&tmp, moves[i], &u);
            if (sr.aborted) {
                break;
            }

            if (noise_cp > 0 && sc > -FAO_MATE + 100 && sc < FAO_MATE - 100) {
                sc += (int)(fao_rng_next(&rng_seed) %
                            (uint64_t)(noise_cp * 2 + 1)) -
                      noise_cp;
            }
            if (sc > best_sc) {
                best_sc = sc;
                iter_best = moves[i];
            }
        }

        if (!sr.aborted) {
            best_move = iter_best;
            has_best = true;
            if (best_sc >= FAO_MATE - 64) {
                break;
            }
        } else {
            break;
        }
    }

    *out_move = best_move;
    return true;
}

int fao_bot_static_eval(const fao_board_t *b) { return fao_eval(b); }

bool fao_bot_search_depth(const fao_board_t *b, int depth, int qdepth,
                          uint32_t max_ms, const volatile int *stop_flag,
                          int *out_score_cp, fao_move_t *out_best_move) {
    fao_move_t moves[256];
    int n = fao_gen_legal_moves(b, moves, 256);
    fao_board_t tmp = *b;
    fao_search_t sr;
    fao_move_t best_move = {0};
    int best_sc = -FAO_INF;
    int i;

    if (out_score_cp == NULL || out_best_move == NULL) {
        return false;
    }
    if (n <= 0) {
        *out_score_cp =
            fao_board_in_check(b, (fao_color_t)b->side) ? -FAO_MATE : 0;
        return false;
    }
    if (depth < 1) {
        depth = 1;
    }

    sr.nodes = 0u;
    sr.max_nodes = 0u;
    sr.deadline_ms = (max_ms > 0u) ? (fao_bot_now_ms() + max_ms) : 0u;
    sr.stop_flag = stop_flag;
    sr.aborted = false;

    best_move = moves[0];
    fao_sort_moves(&tmp, moves, n, *out_best_move, false);

    for (i = 0; i < n; ++i) {
        fao_undo_t u;
        int sc;
        if (!fao_board_make_move(&tmp, moves[i], &u)) {
            continue;
        }
        if (depth <= 1) {
            sc = -fao_quiesce(&tmp, &sr, -FAO_INF, FAO_INF, qdepth);
        } else {
            sc = -fao_alphabeta(&tmp, &sr, depth - 1, qdepth, 1, -FAO_INF,
                                FAO_INF);
        }
        fao_board_unmake_move(&tmp, moves[i], &u);
        if (sr.aborted) {
            return false;
        }
        if (sc > best_sc) {
            best_sc = sc;
            best_move = moves[i];
        }
    }

    *out_score_cp = best_sc;
    *out_best_move = best_move;
    return true;
}

bool fao_bot_search_top2(const fao_board_t *b, int depth, int qdepth,
                         uint32_t max_ms, const volatile int *stop_flag,
                         int *out_best_cp, fao_move_t *out_best_move,
                         int *out_second_cp, fao_move_t *out_second_move,
                         bool *out_has_second) {
    fao_move_t moves[256];
    int n = fao_gen_legal_moves(b, moves, 256);
    fao_board_t tmp = *b;
    fao_search_t sr;
    fao_move_t best_m = {0};
    fao_move_t second_m = {0};
    int best_sc = -FAO_INF;
    int second_sc = -FAO_INF;
    bool has_best = false;
    bool has_second = false;
    int i;

    if (out_best_cp == NULL || out_best_move == NULL || n <= 0) {
        return false;
    }
    if (depth < 1) {
        depth = 1;
    }

    sr.nodes = 0u;
    sr.max_nodes = 0u;
    sr.deadline_ms = (max_ms > 0u) ? (fao_bot_now_ms() + max_ms) : 0u;
    sr.stop_flag = stop_flag;
    sr.aborted = false;

    fao_sort_moves(&tmp, moves, n, best_m, false);

    for (i = 0; i < n; ++i) {
        fao_undo_t u;
        int sc;
        if (!fao_board_make_move(&tmp, moves[i], &u)) {
            continue;
        }
        if (depth <= 1) {
            sc = -fao_quiesce(&tmp, &sr, -FAO_INF, FAO_INF, qdepth);
        } else {
            sc = -fao_alphabeta(&tmp, &sr, depth - 1, qdepth, 1, -FAO_INF,
                                FAO_INF);
        }
        fao_board_unmake_move(&tmp, moves[i], &u);
        if (sr.aborted) {
            return false;
        }
        if (!has_best || sc > best_sc) {
            if (has_best) {
                second_sc = best_sc;
                second_m = best_m;
                has_second = true;
            }
            best_sc = sc;
            best_m = moves[i];
            has_best = true;
        } else if (!has_second || sc > second_sc) {
            second_sc = sc;
            second_m = moves[i];
            has_second = true;
        }
    }

    *out_best_cp = best_sc;
    *out_best_move = best_m;
    if (out_second_cp != NULL)
        *out_second_cp = second_sc;
    if (out_second_move != NULL)
        *out_second_move = second_m;
    if (out_has_second != NULL)
        *out_has_second = has_second;
    return has_best;
}
