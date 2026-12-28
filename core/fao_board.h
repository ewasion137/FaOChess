/*
 * FaOChess - 64-bit bitboard chess engine & legal move generator
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_BOARD_H
#define FAO_BOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef enum fao_color {
    FAO_WHITE = 0,
    FAO_BLACK = 1
} fao_color_t;

typedef enum fao_piece {
    FAO_PAWN = 0,
    FAO_KNIGHT,
    FAO_BISHOP,
    FAO_ROOK,
    FAO_QUEEN,
    FAO_KING,
    FAO_PIECE_NONE
} fao_piece_t;

typedef enum fao_game_status {
    FAO_STATUS_ONGOING = 0,
    FAO_STATUS_CHECK,
    FAO_STATUS_CHECKMATE,
    FAO_STATUS_STALEMATE,
    FAO_STATUS_DRAW_50,
    FAO_STATUS_DRAW_REP,
    FAO_STATUS_DRAW_MATERIAL
} fao_game_status_t;

enum {
    FAO_CASTLE_WK = 1u << 0,
    FAO_CASTLE_WQ = 1u << 1,
    FAO_CASTLE_BK = 1u << 2,
    FAO_CASTLE_BQ = 1u << 3
};

enum {
    FAO_FLAG_CAPTURE = 1u << 0,
    FAO_FLAG_EP      = 1u << 1,
    FAO_FLAG_CASTLE  = 1u << 2,
    FAO_FLAG_PROMO   = 1u << 3
};

typedef struct fao_move {
    uint8_t from;
    uint8_t to;
    uint8_t promo; /* fao_piece_t when FAO_FLAG_PROMO is set */
    uint8_t flags;
} fao_move_t;

typedef struct fao_undo {
    uint8_t captured_piece;
    uint8_t castling;
    int8_t ep_sq;
    uint16_t halfmove;
    uint16_t history_len;
    uint64_t hash;
} fao_undo_t;

typedef struct fao_board {
    uint64_t pieces[2][6];
    uint64_t occ[2];
    uint64_t occ_all;
    uint8_t mailbox[64]; /* high bit 0x80 = black, low 3 bits = piece, 0xFF = empty */

    uint8_t side;
    uint8_t castling;
    int8_t ep_sq; /* -1 if none, else 0..63 */
    uint16_t halfmove;
    uint16_t fullmove;
    uint64_t hash;

    uint64_t hash_history[1024];
    uint16_t history_len;
} fao_board_t;

void fao_chess_init(void);
void fao_board_startpos(fao_board_t *b);
bool fao_board_from_fen(fao_board_t *b, const char *fen);

void fao_board_piece_at(const fao_board_t *b, int sq, fao_color_t *out_col, fao_piece_t *out_piece);
bool fao_board_is_square_attacked(const fao_board_t *b, int sq, fao_color_t by_side);
bool fao_board_in_check(const fao_board_t *b, fao_color_t side);

int fao_gen_legal_moves(const fao_board_t *b, fao_move_t *out_moves, int max_moves);
bool fao_board_make_move(fao_board_t *b, fao_move_t m, fao_undo_t *undo);
void fao_board_unmake_move(fao_board_t *b, fao_move_t m, const fao_undo_t *undo);

fao_game_status_t fao_board_status(const fao_board_t *b);
void fao_move_to_uci(fao_move_t m, char out[6]);
void fao_move_to_san_simple(const fao_board_t *b, fao_move_t m, char out[12]);

#endif /* FAO_BOARD_H */
