/*
 * FaOChess - Lightweight UCI subprocess wrapper for Stockfish
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_UCI_H
#define FAO_UCI_H

#include <stdbool.h>
#include <stdint.h>

typedef struct fao_uci fao_uci_t;

typedef struct fao_uci_result {
    bool has_best;
    char best_uci[8];
    int best_cp;

    bool has_second;
    char second_uci[8];
    int second_cp;

    int depth;
} fao_uci_result_t;

/* Auto-locates Stockfish binary in third_party/stockfish/ or PATH. */
fao_uci_t *fao_uci_open(void);
void fao_uci_close(fao_uci_t *eng);

bool fao_uci_set_option(fao_uci_t *eng, const char *name, const char *value);
bool fao_uci_set_multipv(fao_uci_t *eng, int multipv);
bool fao_uci_set_elo(fao_uci_t *eng, int elo);

/* Runs "position startpos [moves ...]" + "go depth D" or "go movetime MS".
 * Pass depth <= 0 to use movetime_ms only. */
bool fao_uci_analyze(fao_uci_t *eng, const char *moves_uci, int depth,
                     uint32_t movetime_ms, const volatile int *stop_flag,
                     fao_uci_result_t *out);

#endif /* FAO_UCI_H */
