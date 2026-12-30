/*
 * FaOChess - SVG chess piece atlas loader
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_PIECES_H
#define FAO_PIECES_H

#include "core/fao_board.h"
#include "solsticesfg.h"

#define FAO_PIECE_SPRITE_PX 160
#define FAO_MAX_PIECE_SETS 32

typedef struct fao_piece_atlas {
    sol_image_t atlas;
    bool loaded;
    uint32_t version;
    char set_name[64];
} fao_piece_atlas_t;

int fao_pieces_list_sets(char out_names[][64], int max_sets);
bool fao_pieces_load_set(fao_piece_atlas_t *pa, const char *preferred_set);
bool fao_pieces_load(fao_piece_atlas_t *pa);
void fao_pieces_destroy(fao_piece_atlas_t *pa);
void fao_pieces_draw(const fao_piece_atlas_t *pa, sol_cmd_list_t *cmds, sol_rect_t dst,
                     fao_color_t col, fao_piece_t piece);

#endif /* FAO_PIECES_H */
