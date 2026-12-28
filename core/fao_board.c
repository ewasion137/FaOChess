/*
 * FaOChess - 64-bit bitboard chess engine & legal move generator
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "fao_board.h"

#define FAO_MB_EMPTY 0xFFu
#define FAO_MB_BLACK 0x80u

static uint64_t g_knight_att[64];
static uint64_t g_king_att[64];
static uint64_t g_pawn_att[2][64];
static uint64_t g_zob_piece[2][6][64];
static uint64_t g_zob_side;
static uint64_t g_zob_castle[16];
static uint64_t g_zob_ep[8];
static bool g_tables_ready = false;

static int fao_ctz64(uint64_t x) {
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

static int fao_popcount64(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(x);
#else
    int c = 0;
    while (x != 0ull) {
        x &= x - 1ull;
        c++;
    }
    return c;
#endif
}

static uint64_t fao_splitmix64(uint64_t *state) {
    uint64_t z = (*state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static uint64_t fao_ray_attacks(int sq, uint64_t occ, int df, int dr) {
    uint64_t att = 0ull;
    int f = (sq & 7) + df;
    int r = (sq >> 3) + dr;
    while (f >= 0 && f < 8 && r >= 0 && r < 8) {
        uint64_t bit = 1ull << (r * 8 + f);
        att |= bit;
        if ((occ & bit) != 0ull) {
            break;
        }
        f += df;
        r += dr;
    }
    return att;
}

static uint64_t fao_bishop_attacks(int sq, uint64_t occ) {
    return fao_ray_attacks(sq, occ, 1, 1) | fao_ray_attacks(sq, occ, -1, 1) |
           fao_ray_attacks(sq, occ, 1, -1) | fao_ray_attacks(sq, occ, -1, -1);
}

static uint64_t fao_rook_attacks(int sq, uint64_t occ) {
    return fao_ray_attacks(sq, occ, 1, 0) | fao_ray_attacks(sq, occ, -1, 0) |
           fao_ray_attacks(sq, occ, 0, 1) | fao_ray_attacks(sq, occ, 0, -1);
}

void fao_chess_init(void) {
    int sq;
    int s;
    int p;
    uint64_t seed = 0xFA0C4E5520260001ull;

    if (g_tables_ready) {
        return;
    }

    for (sq = 0; sq < 64; ++sq) {
        int f = sq & 7;
        int r = sq >> 3;
        static const int kn[8][2] = {{-2, -1}, {-2, 1}, {-1, -2}, {-1, 2},
                                     {1, -2},  {1, 2},  {2, -1},  {2, 1}};
        int i;

        g_knight_att[sq] = 0ull;
        g_king_att[sq] = 0ull;
        g_pawn_att[0][sq] = 0ull;
        g_pawn_att[1][sq] = 0ull;

        for (i = 0; i < 8; ++i) {
            int nf = f + kn[i][0];
            int nr = r + kn[i][1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                g_knight_att[sq] |= 1ull << (nr * 8 + nf);
            }
        }

        for (i = -1; i <= 1; ++i) {
            int j;
            for (j = -1; j <= 1; ++j) {
                if ((i != 0 || j != 0) && f + i >= 0 && f + i < 8 &&
                    r + j >= 0 && r + j < 8) {
                    g_king_att[sq] |= 1ull << ((r + j) * 8 + (f + i));
                }
            }
        }

        if (r < 7) {
            if (f > 0) {
                g_pawn_att[FAO_WHITE][sq] |= 1ull << ((r + 1) * 8 + (f - 1));
            }
            if (f < 7) {
                g_pawn_att[FAO_WHITE][sq] |= 1ull << ((r + 1) * 8 + (f + 1));
            }
        }
        if (r > 0) {
            if (f > 0) {
                g_pawn_att[FAO_BLACK][sq] |= 1ull << ((r - 1) * 8 + (f - 1));
            }
            if (f < 7) {
                g_pawn_att[FAO_BLACK][sq] |= 1ull << ((r - 1) * 8 + (f + 1));
            }
        }
    }

    for (s = 0; s < 2; ++s) {
        for (p = 0; p < 6; ++p) {
            for (sq = 0; sq < 64; ++sq) {
                g_zob_piece[s][p][sq] = fao_splitmix64(&seed);
            }
        }
    }
    g_zob_side = fao_splitmix64(&seed);
    for (s = 0; s < 16; ++s) {
        g_zob_castle[s] = fao_splitmix64(&seed);
    }
    for (s = 0; s < 8; ++s) {
        g_zob_ep[s] = fao_splitmix64(&seed);
    }

    g_tables_ready = true;
}

static uint64_t fao_compute_hash(const fao_board_t *b) {
    uint64_t h = 0ull;
    int s;
    int p;
    for (s = 0; s < 2; ++s) {
        for (p = 0; p < 6; ++p) {
            uint64_t bb = b->pieces[s][p];
            while (bb != 0ull) {
                int sq = fao_ctz64(bb);
                bb &= bb - 1ull;
                h ^= g_zob_piece[s][p][sq];
            }
        }
    }
    if (b->side == FAO_BLACK) {
        h ^= g_zob_side;
    }
    h ^= g_zob_castle[b->castling & 0x0Fu];
    if (b->ep_sq >= 0) {
        h ^= g_zob_ep[b->ep_sq & 7];
    }
    return h;
}

static void fao_put_piece(fao_board_t *b, int sq, fao_color_t col,
                          fao_piece_t p) {
    uint64_t bit = 1ull << sq;
    b->pieces[col][p] |= bit;
    b->occ[col] |= bit;
    b->occ_all |= bit;
    b->mailbox[sq] =
        (uint8_t)(((col == FAO_BLACK) ? FAO_MB_BLACK : 0u) | (uint8_t)p);
}

static void fao_remove_piece(fao_board_t *b, int sq) {
    uint8_t mb = b->mailbox[sq];
    if (mb == FAO_MB_EMPTY) {
        return;
    }
    {
        int col = (mb & FAO_MB_BLACK) ? FAO_BLACK : FAO_WHITE;
        int p = mb & 7;
        uint64_t bit = ~(1ull << sq);
        b->pieces[col][p] &= bit;
        b->occ[col] &= bit;
        b->occ_all &= bit;
        b->mailbox[sq] = FAO_MB_EMPTY;
    }
}

void fao_board_startpos(fao_board_t *b) {
    fao_board_from_fen(
        b, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

bool fao_board_from_fen(fao_board_t *b, const char *fen) {
    int rank = 7;
    int file = 0;
    const char *p = fen;

    if (b == NULL || fen == NULL) {
        return false;
    }
    fao_chess_init();
    memset(b, 0, sizeof(*b));
    memset(b->mailbox, FAO_MB_EMPTY, sizeof(b->mailbox));
    b->ep_sq = -1;
    b->fullmove = 1u;

    while (*p != '\0' && *p != ' ') {
        char ch = *p++;
        if (ch == '/') {
            rank--;
            file = 0;
            if (rank < 0) {
                return false;
            }
        } else if (ch >= '1' && ch <= '8') {
            file += ch - '0';
        } else {
            fao_color_t col = (ch >= 'A' && ch <= 'Z') ? FAO_WHITE : FAO_BLACK;
            char lc = (char)((col == FAO_WHITE) ? (ch + ('a' - 'A')) : ch);
            fao_piece_t pt = FAO_PIECE_NONE;
            if (lc == 'p')
                pt = FAO_PAWN;
            else if (lc == 'n')
                pt = FAO_KNIGHT;
            else if (lc == 'b')
                pt = FAO_BISHOP;
            else if (lc == 'r')
                pt = FAO_ROOK;
            else if (lc == 'q')
                pt = FAO_QUEEN;
            else if (lc == 'k')
                pt = FAO_KING;
            else
                return false;

            if (file < 0 || file >= 8 || rank < 0 || rank >= 8) {
                return false;
            }
            fao_put_piece(b, rank * 8 + file, col, pt);
            file++;
        }
    }

    if (*p == ' ')
        p++;
    b->side = (*p == 'b') ? FAO_BLACK : FAO_WHITE;
    while (*p != '\0' && *p != ' ')
        p++;
    if (*p == ' ')
        p++;

    while (*p != '\0' && *p != ' ') {
        if (*p == 'K')
            b->castling |= FAO_CASTLE_WK;
        else if (*p == 'Q')
            b->castling |= FAO_CASTLE_WQ;
        else if (*p == 'k')
            b->castling |= FAO_CASTLE_BK;
        else if (*p == 'q')
            b->castling |= FAO_CASTLE_BQ;
        p++;
    }
    if (*p == ' ')
        p++;

    if (*p >= 'a' && *p <= 'h' && p[1] >= '1' && p[1] <= '8') {
        b->ep_sq = (int8_t)((p[1] - '1') * 8 + (p[0] - 'a'));
    }

    b->hash = fao_compute_hash(b);
    b->hash_history[0] = b->hash;
    b->history_len = 1u;
    return true;
}

void fao_board_piece_at(const fao_board_t *b, int sq, fao_color_t *out_col,
                        fao_piece_t *out_piece) {
    uint8_t mb;
    if (b == NULL || sq < 0 || sq >= 64) {
        if (out_piece != NULL)
            *out_piece = FAO_PIECE_NONE;
        return;
    }
    mb = b->mailbox[sq];
    if (mb == FAO_MB_EMPTY) {
        if (out_piece != NULL)
            *out_piece = FAO_PIECE_NONE;
        return;
    }
    if (out_col != NULL) {
        *out_col = (mb & FAO_MB_BLACK) ? FAO_BLACK : FAO_WHITE;
    }
    if (out_piece != NULL) {
        *out_piece = (fao_piece_t)(mb & 7u);
    }
}

bool fao_board_is_square_attacked(const fao_board_t *b, int sq,
                                  fao_color_t by_side) {
    uint64_t diag;
    uint64_t ortho;
    /* Note: pawn attack lookup uses opposite color from target sq */
    if ((g_pawn_att[by_side ^ 1][sq] & b->pieces[by_side][FAO_PAWN]) != 0ull) {
        return true;
    }
    if ((g_knight_att[sq] & b->pieces[by_side][FAO_KNIGHT]) != 0ull) {
        return true;
    }
    if ((g_king_att[sq] & b->pieces[by_side][FAO_KING]) != 0ull) {
        return true;
    }
    diag = fao_bishop_attacks(sq, b->occ_all);
    if ((diag & (b->pieces[by_side][FAO_BISHOP] |
                 b->pieces[by_side][FAO_QUEEN])) != 0ull) {
        return true;
    }
    ortho = fao_rook_attacks(sq, b->occ_all);
    if ((ortho & (b->pieces[by_side][FAO_ROOK] |
                  b->pieces[by_side][FAO_QUEEN])) != 0ull) {
        return true;
    }
    return false;
}

bool fao_board_in_check(const fao_board_t *b, fao_color_t side) {
    uint64_t kbb = b->pieces[side][FAO_KING];
    if (kbb == 0ull) {
        return false;
    }
    return fao_board_is_square_attacked(b, fao_ctz64(kbb),
                                        (fao_color_t)(side ^ 1));
}

static void fao_push_move(fao_move_t *list, int *cnt, int max_m, int from,
                          int to, int promo, uint8_t flags) {
    if (*cnt < max_m) {
        list[*cnt].from = (uint8_t)from;
        list[*cnt].to = (uint8_t)to;
        list[*cnt].promo = (uint8_t)promo;
        list[*cnt].flags = flags;
        (*cnt)++;
    }
}

static int fao_gen_pseudo_moves(const fao_board_t *b, fao_move_t *out,
                                int max_m) {
    int cnt = 0;
    int us = b->side;
    int them = us ^ 1;
    uint64_t own = b->occ[us];
    uint64_t enemy = b->occ[them];
    uint64_t pawns = b->pieces[us][FAO_PAWN];
    int push = (us == FAO_WHITE) ? 8 : -8;
    int start_rank = (us == FAO_WHITE) ? 1 : 6;
    int promo_rank = (us == FAO_WHITE) ? 7 : 0;

    while (pawns != 0ull) {
        int sq = fao_ctz64(pawns);
        int to = sq + push;
        uint64_t att;
        pawns &= pawns - 1ull;

        if (to >= 0 && to < 64 && (b->occ_all & (1ull << to)) == 0ull) {
            if ((to >> 3) == promo_rank) {
                int pr;
                for (pr = FAO_QUEEN; pr >= FAO_KNIGHT; --pr) {
                    fao_push_move(out, &cnt, max_m, sq, to, pr, FAO_FLAG_PROMO);
                }
            } else {
                fao_push_move(out, &cnt, max_m, sq, to, 0, 0u);
                if ((sq >> 3) == start_rank) {
                    int to2 = to + push;
                    if ((b->occ_all & (1ull << to2)) == 0ull) {
                        fao_push_move(out, &cnt, max_m, sq, to2, 0, 0u);
                    }
                }
            }
        }

        att = g_pawn_att[us][sq] & enemy;
        while (att != 0ull) {
            int cap_sq = fao_ctz64(att);
            att &= att - 1ull;
            if ((cap_sq >> 3) == promo_rank) {
                int pr;
                for (pr = FAO_QUEEN; pr >= FAO_KNIGHT; --pr) {
                    fao_push_move(out, &cnt, max_m, sq, cap_sq, pr,
                                  FAO_FLAG_CAPTURE | FAO_FLAG_PROMO);
                }
            } else {
                fao_push_move(out, &cnt, max_m, sq, cap_sq, 0,
                              FAO_FLAG_CAPTURE);
            }
        }

        if (b->ep_sq >= 0 &&
            (g_pawn_att[us][sq] & (1ull << b->ep_sq)) != 0ull) {
            fao_push_move(out, &cnt, max_m, sq, b->ep_sq, 0,
                          FAO_FLAG_CAPTURE | FAO_FLAG_EP);
        }
    }

    {
        int pt;
        for (pt = FAO_KNIGHT; pt <= FAO_KING; ++pt) {
            uint64_t bb = b->pieces[us][pt];
            while (bb != 0ull) {
                int sq = fao_ctz64(bb);
                uint64_t att = 0ull;
                bb &= bb - 1ull;

                if (pt == FAO_KNIGHT)
                    att = g_knight_att[sq];
                else if (pt == FAO_BISHOP)
                    att = fao_bishop_attacks(sq, b->occ_all);
                else if (pt == FAO_ROOK)
                    att = fao_rook_attacks(sq, b->occ_all);
                else if (pt == FAO_QUEEN) {
                    att = fao_bishop_attacks(sq, b->occ_all) |
                          fao_rook_attacks(sq, b->occ_all);
                } else {
                    att = g_king_att[sq];
                }

                att &= ~own;
                while (att != 0ull) {
                    int to = fao_ctz64(att);
                    uint8_t fl = ((enemy & (1ull << to)) != 0ull)
                                     ? FAO_FLAG_CAPTURE
                                     : 0u;
                    att &= att - 1ull;
                    fao_push_move(out, &cnt, max_m, sq, to, 0, fl);
                }
            }
        }
    }

    /* Castling */
    if (us == FAO_WHITE) {
        if ((b->castling & FAO_CASTLE_WK) != 0u &&
            (b->occ_all & ((1ull << 5) | (1ull << 6))) == 0ull &&
            !fao_board_is_square_attacked(b, 4, FAO_BLACK) &&
            !fao_board_is_square_attacked(b, 5, FAO_BLACK) &&
            !fao_board_is_square_attacked(b, 6, FAO_BLACK)) {
            fao_push_move(out, &cnt, max_m, 4, 6, 0, FAO_FLAG_CASTLE);
        }
        if ((b->castling & FAO_CASTLE_WQ) != 0u &&
            (b->occ_all & ((1ull << 1) | (1ull << 2) | (1ull << 3))) == 0ull &&
            !fao_board_is_square_attacked(b, 4, FAO_BLACK) &&
            !fao_board_is_square_attacked(b, 3, FAO_BLACK) &&
            !fao_board_is_square_attacked(b, 2, FAO_BLACK)) {
            fao_push_move(out, &cnt, max_m, 4, 2, 0, FAO_FLAG_CASTLE);
        }
    } else {
        if ((b->castling & FAO_CASTLE_BK) != 0u &&
            (b->occ_all & ((1ull << 61) | (1ull << 62))) == 0ull &&
            !fao_board_is_square_attacked(b, 60, FAO_WHITE) &&
            !fao_board_is_square_attacked(b, 61, FAO_WHITE) &&
            !fao_board_is_square_attacked(b, 62, FAO_WHITE)) {
            fao_push_move(out, &cnt, max_m, 60, 62, 0, FAO_FLAG_CASTLE);
        }
        if ((b->castling & FAO_CASTLE_BQ) != 0u &&
            (b->occ_all & ((1ull << 57) | (1ull << 58) | (1ull << 59))) ==
                0ull &&
            !fao_board_is_square_attacked(b, 60, FAO_WHITE) &&
            !fao_board_is_square_attacked(b, 59, FAO_WHITE) &&
            !fao_board_is_square_attacked(b, 58, FAO_WHITE)) {
            fao_push_move(out, &cnt, max_m, 60, 58, 0, FAO_FLAG_CASTLE);
        }
    }

    return cnt;
}

static uint8_t fao_castle_mask_for_sq(int sq) {
    switch (sq) {
    case 0:
        return (uint8_t)~FAO_CASTLE_WQ;
    case 4:
        return (uint8_t)~(FAO_CASTLE_WK | FAO_CASTLE_WQ);
    case 7:
        return (uint8_t)~FAO_CASTLE_WK;
    case 56:
        return (uint8_t)~FAO_CASTLE_BQ;
    case 60:
        return (uint8_t)~(FAO_CASTLE_BK | FAO_CASTLE_BQ);
    case 63:
        return (uint8_t)~FAO_CASTLE_BK;
    default:
        return 0x0Fu;
    }
}

bool fao_board_make_move(fao_board_t *b, fao_move_t m, fao_undo_t *undo) {
    fao_color_t us = (fao_color_t)b->side;
    fao_color_t them = (fao_color_t)(us ^ 1);
    fao_piece_t moved = FAO_PIECE_NONE;
    fao_color_t dummy_col;
    int cap_sq = m.to;

    fao_board_piece_at(b, m.from, &dummy_col, &moved);
    if (moved == FAO_PIECE_NONE) {
        return false;
    }

    undo->castling = b->castling;
    undo->ep_sq = b->ep_sq;
    undo->halfmove = b->halfmove;
    undo->history_len = b->history_len;
    undo->hash = b->hash;
    undo->captured_piece = FAO_PIECE_NONE;

    if ((m.flags & FAO_FLAG_EP) != 0u) {
        cap_sq = (us == FAO_WHITE) ? (m.to - 8) : (m.to + 8);
    }

    if ((m.flags & FAO_FLAG_CAPTURE) != 0u) {
        fao_piece_t cap_p = FAO_PIECE_NONE;
        fao_board_piece_at(b, cap_sq, &dummy_col, &cap_p);
        undo->captured_piece = (uint8_t)cap_p;
        fao_remove_piece(b, cap_sq);
    }

    fao_remove_piece(b, m.from);
    fao_put_piece(b, m.to, us,
                  ((m.flags & FAO_FLAG_PROMO) != 0u) ? (fao_piece_t)m.promo
                                                     : moved);

    if ((m.flags & FAO_FLAG_CASTLE) != 0u) {
        if (m.to == 6) {
            fao_remove_piece(b, 7);
            fao_put_piece(b, 5, us, FAO_ROOK);
        } else if (m.to == 2) {
            fao_remove_piece(b, 0);
            fao_put_piece(b, 3, us, FAO_ROOK);
        } else if (m.to == 62) {
            fao_remove_piece(b, 63);
            fao_put_piece(b, 61, us, FAO_ROOK);
        } else if (m.to == 58) {
            fao_remove_piece(b, 56);
            fao_put_piece(b, 59, us, FAO_ROOK);
        }
    }

    b->castling &= fao_castle_mask_for_sq(m.from);
    b->castling &= fao_castle_mask_for_sq(m.to);

    if (moved == FAO_PAWN && ((m.to - m.from == 16) || (m.from - m.to == 16))) {
        b->ep_sq = (int8_t)((m.from + m.to) / 2);
    } else {
        b->ep_sq = -1;
    }

    if (moved == FAO_PAWN || (m.flags & FAO_FLAG_CAPTURE) != 0u) {
        b->halfmove = 0u;
    } else {
        b->halfmove++;
    }

    if (us == FAO_BLACK) {
        b->fullmove++;
    }
    b->side = (uint8_t)them;

    if (fao_board_in_check(b, us)) {
        fao_board_unmake_move(b, m, undo);
        return false;
    }

    b->hash = fao_compute_hash(b);
    if (b->history_len < 1024u) {
        b->hash_history[b->history_len++] = b->hash;
    }
    return true;
}

void fao_board_unmake_move(fao_board_t *b, fao_move_t m,
                           const fao_undo_t *undo) {
    fao_color_t them = (fao_color_t)b->side;
    fao_color_t us = (fao_color_t)(them ^ 1);
    fao_piece_t cur_p = FAO_PIECE_NONE;
    fao_color_t dummy_col;
    int cap_sq = m.to;

    b->side = (uint8_t)us;
    if (us == FAO_BLACK) {
        b->fullmove--;
    }

    fao_board_piece_at(b, m.to, &dummy_col, &cur_p);
    fao_remove_piece(b, m.to);
    fao_put_piece(b, m.from, us,
                  ((m.flags & FAO_FLAG_PROMO) != 0u) ? FAO_PAWN : cur_p);

    if ((m.flags & FAO_FLAG_CASTLE) != 0u) {
        if (m.to == 6) {
            fao_remove_piece(b, 5);
            fao_put_piece(b, 7, us, FAO_ROOK);
        } else if (m.to == 2) {
            fao_remove_piece(b, 3);
            fao_put_piece(b, 0, us, FAO_ROOK);
        } else if (m.to == 62) {
            fao_remove_piece(b, 61);
            fao_put_piece(b, 63, us, FAO_ROOK);
        } else if (m.to == 58) {
            fao_remove_piece(b, 59);
            fao_put_piece(b, 56, us, FAO_ROOK);
        }
    }

    if ((m.flags & FAO_FLAG_CAPTURE) != 0u &&
        undo->captured_piece != FAO_PIECE_NONE) {
        if ((m.flags & FAO_FLAG_EP) != 0u) {
            cap_sq = (us == FAO_WHITE) ? (m.to - 8) : (m.to + 8);
        }
        fao_put_piece(b, cap_sq, them, (fao_piece_t)undo->captured_piece);
    }

    b->castling = undo->castling;
    b->ep_sq = undo->ep_sq;
    b->halfmove = undo->halfmove;
    b->hash = undo->hash;
    b->history_len = undo->history_len;
}

int fao_gen_legal_moves(const fao_board_t *b, fao_move_t *out_moves,
                        int max_moves) {
    fao_move_t pseudo[256];
    int n_pseudo = fao_gen_pseudo_moves(b, pseudo, 256);
    fao_board_t tmp = *b;
    int legal = 0;
    int i;

    for (i = 0; i < n_pseudo && legal < max_moves; ++i) {
        fao_undo_t u;
        if (fao_board_make_move(&tmp, pseudo[i], &u)) {
            out_moves[legal++] = pseudo[i];
            fao_board_unmake_move(&tmp, pseudo[i], &u);
            tmp.history_len = b->history_len;
        }
    }
    return legal;
}

static bool fao_is_insufficient_material(const fao_board_t *b) {
    int total;
    if (b->pieces[0][FAO_PAWN] || b->pieces[1][FAO_PAWN] ||
        b->pieces[0][FAO_ROOK] || b->pieces[1][FAO_ROOK] ||
        b->pieces[0][FAO_QUEEN] || b->pieces[1][FAO_QUEEN]) {
        return false;
    }
    total = fao_popcount64(b->occ_all);
    if (total <= 3) {
        return true; /* K vs K, K+N vs K, K+B vs K */
    }
    if (total == 4 && fao_popcount64(b->pieces[0][FAO_BISHOP]) == 1 &&
        fao_popcount64(b->pieces[1][FAO_BISHOP]) == 1) {
        int b0 = fao_ctz64(b->pieces[0][FAO_BISHOP]);
        int b1 = fao_ctz64(b->pieces[1][FAO_BISHOP]);
        int c0 = ((b0 >> 3) + (b0 & 7)) & 1;
        int c1 = ((b1 >> 3) + (b1 & 7)) & 1;
        return c0 == c1;
    }
    return false;
}

fao_game_status_t fao_board_status(const fao_board_t *b) {
    fao_move_t moves[256];
    int n = fao_gen_legal_moves(b, moves, 256);
    bool in_chk = fao_board_in_check(b, (fao_color_t)b->side);

    if (n == 0) {
        return in_chk ? FAO_STATUS_CHECKMATE : FAO_STATUS_STALEMATE;
    }
    if (b->halfmove >= 100u) {
        return FAO_STATUS_DRAW_50;
    }
    if (fao_is_insufficient_material(b)) {
        return FAO_STATUS_DRAW_MATERIAL;
    }
    {
        int reps = 0;
        int i;
        for (i = 0; i < (int)b->history_len; ++i) {
            if (b->hash_history[i] == b->hash) {
                reps++;
                if (reps >= 3) {
                    return FAO_STATUS_DRAW_REP;
                }
            }
        }
    }
    return in_chk ? FAO_STATUS_CHECK : FAO_STATUS_ONGOING;
}

void fao_move_to_uci(fao_move_t m, char out[6]) {
    out[0] = (char)('a' + (m.from & 7));
    out[1] = (char)('1' + (m.from >> 3));
    out[2] = (char)('a' + (m.to & 7));
    out[3] = (char)('1' + (m.to >> 3));
    if ((m.flags & FAO_FLAG_PROMO) != 0u) {
        static const char k_pr[] = {'p', 'n', 'b', 'r', 'q', 'k'};
        out[4] = (m.promo < 6u) ? k_pr[m.promo] : 'q';
        out[5] = '\0';
    } else {
        out[4] = '\0';
    }
}

void fao_move_to_san_simple(const fao_board_t *b, fao_move_t m, char out[12]) {
    fao_piece_t pt = FAO_PIECE_NONE;
    fao_color_t col;
    char to_f = (char)('a' + (m.to & 7));
    char to_r = (char)('1' + (m.to >> 3));
    int pos = 0;

    if ((m.flags & FAO_FLAG_CASTLE) != 0u) {
        if ((m.to & 7) == 6) {
            snprintf(out, 12, "O-O");
        } else {
            snprintf(out, 12, "O-O-O");
        }
    } else {
        fao_board_piece_at(b, m.from, &col, &pt);
        if (pt == FAO_PAWN) {
            if ((m.flags & FAO_FLAG_CAPTURE) != 0u) {
                out[pos++] = (char)('a' + (m.from & 7));
                out[pos++] = 'x';
            }
            out[pos++] = to_f;
            out[pos++] = to_r;
            if ((m.flags & FAO_FLAG_PROMO) != 0u) {
                static const char k_pr[] = {'P', 'N', 'B', 'R', 'Q', 'K'};
                out[pos++] = '=';
                out[pos++] = (m.promo < 6u) ? k_pr[m.promo] : 'Q';
            }
        } else {
            static const char k_pch[] = {'P', 'N', 'B', 'R', 'Q', 'K'};
            out[pos++] = (pt < 6) ? k_pch[pt] : '?';
            if ((m.flags & FAO_FLAG_CAPTURE) != 0u) {
                out[pos++] = 'x';
            }
            out[pos++] = to_f;
            out[pos++] = to_r;
        }
        out[pos] = '\0';
    }

    {
        fao_board_t after = *b;
        fao_undo_t u;
        if (fao_board_make_move(&after, m, &u)) {
            fao_game_status_t st = fao_board_status(&after);
            if (st == FAO_STATUS_CHECKMATE) {
                size_t l = strlen(out);
                if (l < 10u) {
                    out[l] = '#';
                    out[l + 1u] = '\0';
                }
            } else if (st == FAO_STATUS_CHECK) {
                size_t l = strlen(out);
                if (l < 10u) {
                    out[l] = '+';
                    out[l + 1u] = '\0';
                }
            }
        }
    }
}
