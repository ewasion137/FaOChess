/*
 * FaOChess - Infinite post-game & free analysis screen
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "core/fao_bot.h"
#include "engine/fao_uci.h"
#include "ui/fao_analysis.h"
#include "ui/fao_theme.h"
#include "ui/fao_widgets.h"

#define FAO_ANA_SQ_LIGHT SOL_RGB(224, 229, 238)
#define FAO_ANA_SQ_DARK SOL_RGB(88, 108, 138)
#define FAO_ANA_SQ_LAST_L SOL_RGB(198, 214, 152)
#define FAO_ANA_SQ_LAST_D SOL_RGB(118, 148, 104)
#define FAO_ANA_SQ_SEL SOL_ARGB(140, 98, 148, 255)
#define FAO_ANA_SQ_MARK SOL_ARGB(150, 224, 66, 66)
#define FAO_ANA_SQ_CHECK SOL_ARGB(195, 225, 65, 75)
#define FAO_ANA_BEST_COL SOL_ARGB(210, 62, 198, 142)
#define FAO_ANA_USER_COL SOL_ARGB(205, 240, 156, 40)

struct fao_ana_job {
    fao_board_t board;
    volatile int stop;
    volatile int white_cp;
    volatile int depth;
    volatile int has_best;
    volatile uint32_t best_packed;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
};

struct fao_ana_review_job {
    fao_move_t moves[FAO_ANALYSIS_MAX_MOVES];
    int move_count;
    volatile int stop;
    volatile int done;
    volatile int grades[FAO_ANALYSIS_MAX_MOVES];
    volatile int has_grade[FAO_ANALYSIS_MAX_MOVES];
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
};

static bool fao_ana_is_sac_sf(const fao_board_t *before, fao_move_t m,
                              int best_cp) {
    static const int k_v[6] = {100, 320, 330, 500, 900, 0};
    fao_color_t them = (fao_color_t)(before->side ^ 1);
    fao_color_t dummy;
    fao_piece_t moved = FAO_PIECE_NONE;
    fao_piece_t cap = FAO_PIECE_NONE;
    int mv, cv = 0;
    fao_board_t after = *before;
    fao_undo_t u;
    fao_move_t reps[256];
    int nr, i, cheap = 10000;

    if (best_cp < -50 || best_cp > 600) {
        return false;
    }
    fao_board_piece_at(before, m.from, &dummy, &moved);
    if (moved < FAO_KNIGHT || moved > FAO_QUEEN) {
        return false;
    }
    mv = k_v[moved];
    if ((m.flags & FAO_FLAG_CAPTURE) != 0u) {
        fao_board_piece_at(before, m.to, &dummy, &cap);
        if (cap < 6) {
            cv = k_v[cap];
        }
        if (cv >= mv) {
            return false;
        }
    }
    if (!fao_board_make_move(&after, m, &u) ||
        !fao_board_is_square_attacked(&after, m.to, them)) {
        return false;
    }
    nr = fao_gen_legal_moves(&after, reps, 256);
    for (i = 0; i < nr; ++i) {
        if (reps[i].to == m.to) {
            fao_piece_t att = FAO_PIECE_NONE;
            fao_board_piece_at(&after, reps[i].from, &dummy, &att);
            if (att < 6 && k_v[att] < cheap) {
                cheap = k_v[att];
            }
        }
    }
    return (cheap < mv - cv);
}

static fao_grade_t fao_ana_classify_sf(const fao_board_t *b, fao_move_t m,
                                       int ply, int n_legal,
                                       const fao_uci_result_t *pre,
                                       int after_cp) {
    char played[6];
    bool is_best;
    double best_w, after_w, sec_w, loss_w;

    if (n_legal == 1) {
        return FAO_GRADE_FORCED;
    }
    fao_move_to_uci(m, played);
    is_best = (pre->has_best && strcmp(played, pre->best_uci) == 0);
    if (is_best) {
        after_cp = pre->best_cp;
    }

    best_w = fao_cp_to_win_pct(pre->best_cp);
    after_w = fao_cp_to_win_pct(after_cp);
    sec_w = pre->has_second ? fao_cp_to_win_pct(pre->second_cp) : best_w;
    loss_w = best_w - after_w;
    if (loss_w < 0.0) {
        loss_w = 0.0;
    }

    /* Only genuine sound first-2-move openings count as Book */
    if (ply < 4 && loss_w <= 1.2) {
        return FAO_GRADE_BOOK;
    }
    if (is_best && pre->has_second && (pre->best_cp - pre->second_cp) >= 120 &&
        fao_ana_is_sac_sf(b, m, pre->best_cp)) {
        return FAO_GRADE_BRILLIANT;
    }
    if (!is_best && (pre->best_cp >= 250 || pre->best_cp >= 24000) &&
        loss_w >= 16.0) {
        return FAO_GRADE_MISS;
    }
    if ((after_cp <= -24000 && pre->best_cp > -24000) || loss_w >= 20.0) {
        return FAO_GRADE_BLUNDER;
    }
    if (loss_w >= 10.0) {
        return FAO_GRADE_MISTAKE;
    }
    if (loss_w >= 5.0) {
        return FAO_GRADE_INACCURACY;
    }
    if (is_best && pre->has_second && best_w >= 35.0 && pre->second_cp < 500 &&
        (best_w - sec_w) >= 12.0) {
        return FAO_GRADE_GREAT;
    }
    if (is_best || loss_w <= 1.5) {
        return FAO_GRADE_BEST;
    }
    return FAO_GRADE_GOOD;
}

static void fao_ana_run_review(fao_ana_review_job_t *rjob) {
    fao_uci_t *sf = fao_uci_open();
    fao_board_t b;
    int i;

    if (sf != NULL) {
        fao_uci_result_t prev_res = {0};
        fao_uci_result_t cur_res = {0};
        char hist_uci[FAO_MAX_UCI_STR];
        size_t hlen = 0;

        fao_uci_set_multipv(sf, 2);
        fao_uci_set_elo(sf, 4000);
        hist_uci[0] = '\0';
        fao_board_startpos(&b);

        if (rjob->move_count > 0 && !rjob->stop) {
            fao_uci_analyze(sf, hist_uci, 12, 0u, &rjob->stop, &prev_res);
        }

        for (i = 0; i < rjob->move_count && !rjob->stop; ++i) {
            fao_move_t m = rjob->moves[i];
            fao_move_t legal[256];
            int n_legal = fao_gen_legal_moves(&b, legal, 256);
            fao_board_t before = b;
            fao_undo_t u;
            char tok[6];
            size_t tlen;
            int after_cp = 0;
            fao_grade_t gr;

            fao_move_to_uci(m, tok);
            tlen = strlen(tok);
            if (hlen + tlen + 2 < sizeof(hist_uci)) {
                if (hlen > 0) {
                    hist_uci[hlen++] = ' ';
                }
                memcpy(hist_uci + hlen, tok, tlen);
                hlen += tlen;
                hist_uci[hlen] = '\0';
            }
            fao_board_make_move(&b, m, &u);

            if (fao_gen_legal_moves(&b, legal, 256) == 0) {
                after_cp =
                    fao_board_in_check(&b, (fao_color_t)b.side) ? 25000 : 0;
                memset(&cur_res, 0, sizeof(cur_res));
            } else if (fao_uci_analyze(sf, hist_uci, 12, 0u, &rjob->stop,
                                       &cur_res)) {
                after_cp = -cur_res.best_cp;
            } else {
                break;
            }

            gr = fao_ana_classify_sf(&before, m, i, n_legal, &prev_res,
                                     after_cp);
#ifdef _WIN32
            InterlockedExchange((volatile LONG *)&rjob->grades[i], (LONG)gr);
            InterlockedExchange((volatile LONG *)&rjob->has_grade[i], 1L);
#else
            __atomic_store_n(&rjob->grades[i], (int)gr, __ATOMIC_RELEASE);
            __atomic_store_n(&rjob->has_grade[i], 1, __ATOMIC_RELEASE);
#endif
            prev_res = cur_res;
        }
        fao_uci_close(sf);
    } else {
        fao_board_startpos(&b);
        for (i = 0; i < rjob->move_count && !rjob->stop; ++i) {
            fao_move_t m = rjob->moves[i];
            fao_undo_t u;
            fao_grade_t gr = FAO_GRADE_GOOD;
            if (fao_review_grade_move(&b, m, i, 2, 2, &rjob->stop, &gr, NULL)) {
#ifdef _WIN32
                InterlockedExchange((volatile LONG *)&rjob->grades[i],
                                    (LONG)gr);
                InterlockedExchange((volatile LONG *)&rjob->has_grade[i], 1L);
#else
                __atomic_store_n(&rjob->grades[i], (int)gr, __ATOMIC_RELEASE);
                __atomic_store_n(&rjob->has_grade[i], 1, __ATOMIC_RELEASE);
#endif
            }
            fao_board_make_move(&b, m, &u);
        }
    }

#ifdef _WIN32
    InterlockedExchange((volatile LONG *)&rjob->done, 1L);
#else
    __atomic_store_n(&rjob->done, 1, __ATOMIC_RELEASE);
#endif
}

#ifdef _WIN32
static DWORD WINAPI fao_ana_review_thread_fn(LPVOID param) {
    fao_ana_run_review((fao_ana_review_job_t *)param);
    return 0;
}
#else
static void *fao_ana_review_thread_fn(void *param) {
    fao_ana_run_review((fao_ana_review_job_t *)param);
    return NULL;
}
#endif

static void fao_ana_stop_review(fao_analysis_t *a) {
    fao_ana_review_job_t *rjob = a->review_job;
    if (rjob == NULL) {
        return;
    }
    rjob->stop = 1;
#ifdef _WIN32
    if (rjob->thread != NULL) {
        WaitForSingleObject(rjob->thread, INFINITE);
        CloseHandle(rjob->thread);
    }
#else
    pthread_join(rjob->thread, NULL);
#endif
    free(rjob);
    a->review_job = NULL;
}

static void fao_ana_start_review(fao_analysis_t *a) {
    fao_ana_review_job_t *rjob;
    int i;
    fao_ana_stop_review(a);
    memset(a->grade_counts, 0, sizeof(a->grade_counts));
    a->review_done = false;
    for (i = 0; i < a->move_count; ++i) {
        a->moves[i].has_grade = false;
    }
    if (a->move_count <= 0) {
        a->review_done = true;
        return;
    }
    rjob = (fao_ana_review_job_t *)calloc(1, sizeof(*rjob));
    if (rjob == NULL) {
        a->review_done = true;
        return;
    }
    rjob->move_count = a->move_count;
    for (i = 0; i < a->move_count; ++i) {
        rjob->moves[i] = a->moves[i].move;
    }
#ifdef _WIN32
    rjob->thread =
        CreateThread(NULL, 0, fao_ana_review_thread_fn, rjob, 0, NULL);
    if (rjob->thread == NULL) {
        free(rjob);
        a->review_done = true;
        return;
    }
#else
    if (pthread_create(&rjob->thread, NULL, fao_ana_review_thread_fn, rjob) !=
        0) {
        free(rjob);
        a->review_done = true;
        return;
    }
#endif
    a->review_job = rjob;
}

static uint32_t fao_pack_move(fao_move_t m) {
    return (uint32_t)m.from | ((uint32_t)m.to << 8) |
           ((uint32_t)m.promo << 16) | ((uint32_t)m.flags << 24);
}

static fao_move_t fao_unpack_move(uint32_t v) {
    fao_move_t m;
    m.from = (uint8_t)(v & 0xFFu);
    m.to = (uint8_t)((v >> 8) & 0xFFu);
    m.promo = (uint8_t)((v >> 16) & 0xFFu);
    m.flags = (uint8_t)((v >> 24) & 0xFFu);
    return m;
}

static void fao_ana_run_search(fao_ana_job_t *job) {
    int d;
    int sign = (job->board.side == FAO_WHITE) ? 1 : -1;

    /* Instant static eval before depth 1 finishes */
    {
        int st = fao_bot_static_eval(&job->board) * sign;
#ifdef _WIN32
        InterlockedExchange((volatile LONG *)&job->white_cp, (LONG)st);
#else
        __atomic_store_n(&job->white_cp, st, __ATOMIC_RELEASE);
#endif
    }

    for (d = 1; d <= 14; ++d) {
        int score = 0;
        fao_move_t bm = {0};
        int qd = (d <= 2) ? 2 : ((d <= 4) ? 4 : 5);
        if (job->stop) {
            break;
        }
        if (!fao_bot_search_depth(&job->board, d, qd, 0u, &job->stop, &score,
                                  &bm)) {
            break;
        }
        {
            int wcp = score * sign;
            uint32_t packed = fao_pack_move(bm);
#ifdef _WIN32
            InterlockedExchange((volatile LONG *)&job->white_cp, (LONG)wcp);
            InterlockedExchange((volatile LONG *)&job->best_packed,
                                (LONG)packed);
            InterlockedExchange((volatile LONG *)&job->has_best, 1L);
            InterlockedExchange((volatile LONG *)&job->depth, (LONG)d);
#else
            __atomic_store_n(&job->white_cp, wcp, __ATOMIC_RELEASE);
            __atomic_store_n(&job->best_packed, packed, __ATOMIC_RELEASE);
            __atomic_store_n(&job->has_best, 1, __ATOMIC_RELEASE);
            __atomic_store_n(&job->depth, d, __ATOMIC_RELEASE);
#endif
        }
    }
}

#ifdef _WIN32
static DWORD WINAPI fao_ana_thread_fn(LPVOID param) {
    fao_ana_run_search((fao_ana_job_t *)param);
    return 0;
}
#else
static void *fao_ana_thread_fn(void *param) {
    fao_ana_run_search((fao_ana_job_t *)param);
    return NULL;
}
#endif

static void fao_ana_stop_job(fao_analysis_t *a) {
    fao_ana_job_t *job = a->job;
    if (job == NULL) {
        return;
    }
    job->stop = 1;
#ifdef _WIN32
    if (job->thread != NULL) {
        WaitForSingleObject(job->thread, INFINITE);
        CloseHandle(job->thread);
    }
#else
    pthread_join(job->thread, NULL);
#endif
    free(job);
    a->job = NULL;
}

static void fao_ana_start_job(fao_analysis_t *a) {
    fao_ana_job_t *job;
    fao_ana_stop_job(a);

    a->eval_depth = 0;
    a->has_best = false;
    a->best_san[0] = '\0';

    if (a->legal_count <= 0) {
        if (a->status == FAO_STATUS_CHECKMATE) {
            a->eval_white_cp = (a->board.side == FAO_WHITE) ? -25000 : 25000;
        } else {
            a->eval_white_cp = 0;
        }
        return;
    }

    job = (fao_ana_job_t *)calloc(1, sizeof(*job));
    if (job == NULL) {
        return;
    }
    job->board = a->board;

#ifdef _WIN32
    job->thread = CreateThread(NULL, 0, fao_ana_thread_fn, job, 0, NULL);
    if (job->thread == NULL) {
        free(job);
        return;
    }
#else
    if (pthread_create(&job->thread, NULL, fao_ana_thread_fn, job) != 0) {
        free(job);
        return;
    }
#endif
    a->job = job;
}

static void fao_ana_rebuild_board(fao_analysis_t *a) {
    int i;
    fao_board_startpos(&a->board);
    a->has_last = false;
    for (i = 0; i < a->cursor && i < a->move_count; ++i) {
        fao_undo_t u;
        fao_board_make_move(&a->board, a->moves[i].move, &u);
        a->has_last = true;
        a->last_from = a->moves[i].move.from;
        a->last_to = a->moves[i].move.to;
    }
    a->selected_sq = -1;
    a->dragging = false;
    a->drag_sq = -1;
    a->arrow_count = 0;
    memset(a->sq_marked, 0, sizeof(a->sq_marked));
    a->status = fao_board_status(&a->board);
    a->legal_count = fao_gen_legal_moves(&a->board, a->legal_moves, 256);
    fao_ana_start_job(a);
}

static bool fao_parse_uci_token(const fao_board_t *b, const char *tok,
                                fao_move_t *out) {
    fao_move_t legal[256];
    int n = fao_gen_legal_moves(b, legal, 256);
    int i;
    if (strlen(tok) < 4) {
        return false;
    }
    for (i = 0; i < n; ++i) {
        char uci[6];
        fao_move_to_uci(legal[i], uci);
        if (strcmp(uci, tok) == 0) {
            *out = legal[i];
            return true;
        }
    }
    return false;
}

void fao_analysis_shutdown(fao_analysis_t *a) {
    fao_ana_stop_review(a);
    fao_ana_stop_job(a);
    a->initialized = false;
}

void fao_analysis_start(fao_analysis_t *a, const char *title,
                        const char *moves_uci, bool flipped) {
    fao_board_t tmp;

    fao_ana_stop_review(a);
    fao_ana_stop_job(a);
    memset(a, 0, sizeof(*a));
    a->initialized = true;
    a->flipped = flipped;
    a->eval_bar_sp = 500;
    a->selected_sq = -1;
    a->drag_sq = -1;
    a->rdrag_from = -1;

    snprintf(a->title, sizeof(a->title), "%s",
             (title != NULL && title[0] != '\0') ? title : "Analysis");

    sol_spring_init(&a->btn_flip_sp, 0, 280, 25);
    sol_spring_init(&a->btn_menu_sp, 0, 280, 25);

    fao_board_startpos(&tmp);
    if (moves_uci != NULL && moves_uci[0] != '\0') {
        const char *p = moves_uci;
        while (*p != '\0' && a->move_count < FAO_ANALYSIS_MAX_MOVES) {
            char tok[16];
            int k = 0;
            fao_move_t m;
            fao_undo_t u;
            while (*p == ' ' || *p == '\t') {
                p++;
            }
            if (*p == '\0') {
                break;
            }
            while (*p != '\0' && *p != ' ' && *p != '\t' && k < 15) {
                tok[k++] = *p++;
            }
            tok[k] = '\0';
            if (!fao_parse_uci_token(&tmp, tok, &m)) {
                break;
            }
            fao_move_to_san_simple(&tmp, m, a->moves[a->move_count].san);
            a->moves[a->move_count].move = m;
            fao_board_make_move(&tmp, m, &u);
            a->move_count++;
        }
    }

    a->cursor = 0;
    fao_ana_rebuild_board(a);
    fao_ana_start_review(a);
}

static void fao_ana_layout(fao_analysis_t *a, int32_t win_w, int32_t win_h) {
    int32_t left_w = fao_clamp_i32(win_w / 6, 176, 212);
    int32_t panel_w = fao_clamp_i32(win_w / 4, 250, 320);
    int32_t eval_w = 28;
    int32_t avail_w = win_w - left_w - panel_w - eval_w - 104;
    int32_t avail_h = win_h - 96;
    int32_t raw_sz = (avail_w < avail_h) ? avail_w : avail_h;
    int32_t sq = fao_clamp_i32(raw_sz / 8, 42, 92);
    int32_t bsz = sq * 8;
    int32_t center_x0 = left_w + 36;
    int32_t center_w = win_w - left_w - panel_w - 72;
    int32_t bx = center_x0 + (center_w - (bsz + eval_w + 10)) / 2 + eval_w + 10;
    int32_t by = (win_h - bsz) / 2;
    int32_t px;
    int32_t sx;
    int32_t sw;
    int32_t nw;
    int32_t ny;

    if (bx < left_w + eval_w + 40) {
        bx = left_w + eval_w + 40;
    }

    a->sq_px = sq;
    a->eval_bar_rect = SOL_RECT(bx - eval_w - 10, by, eval_w, bsz);
    a->board_rect = SOL_RECT(bx, by, bsz, bsz);

    a->sidebar_rect = SOL_RECT(18, 18, left_w, win_h - 36);
    sx = a->sidebar_rect.x + 14;
    sw = a->sidebar_rect.w - 28;
    a->btn_flip_rect = SOL_RECT(sx, a->sidebar_rect.y + 66, sw, 40);
    a->btn_menu_rect =
        SOL_RECT(sx, a->sidebar_rect.y + a->sidebar_rect.h - 54, sw, 40);

    px = bx + bsz + 24;
    if (px + panel_w > win_w - 18) {
        panel_w = win_w - 18 - px;
    }
    a->panel_rect = SOL_RECT(px, by, panel_w, bsz);
    a->list_rect = SOL_RECT(px, by + 76, panel_w, bsz - 128);

    nw = (panel_w - 18) / 4;
    ny = by + bsz - 42;
    a->btn_first_rect = SOL_RECT(px, ny, nw, 42);
    a->btn_prev_rect = SOL_RECT(px + nw + 6, ny, nw, 42);
    a->btn_next_rect = SOL_RECT(px + (nw + 6) * 2, ny, nw, 42);
    a->btn_last_rect = SOL_RECT(px + (nw + 6) * 3, ny, nw, 42);
}

static void fao_ana_sq_to_rect(const fao_analysis_t *a, int sq,
                               sol_rect_t *out) {
    int f = sq & 7;
    int r = sq >> 3;
    int col = a->flipped ? (7 - f) : f;
    int row = a->flipped ? r : (7 - r);
    out->x = a->board_rect.x + col * a->sq_px;
    out->y = a->board_rect.y + row * a->sq_px;
    out->w = a->sq_px;
    out->h = a->sq_px;
}

static int fao_ana_point_to_sq(const fao_analysis_t *a, int32_t x, int32_t y) {
    int col, row, f, r;
    if (!sol_rect_contains_point(a->board_rect, x, y) || a->sq_px <= 0) {
        return -1;
    }
    col = (x - a->board_rect.x) / a->sq_px;
    row = (y - a->board_rect.y) / a->sq_px;
    if (col < 0 || col >= 8 || row < 0 || row >= 8) {
        return -1;
    }
    f = a->flipped ? (7 - col) : col;
    r = a->flipped ? row : (7 - row);
    return r * 8 + f;
}

static void fao_ana_toggle_arrow(fao_analysis_t *a, int from_sq, int to_sq) {
    int i;
    for (i = 0; i < a->arrow_count; ++i) {
        if (a->arrows[i].from == (uint8_t)from_sq &&
            a->arrows[i].to == (uint8_t)to_sq) {
            a->arrow_count--;
            a->arrows[i] = a->arrows[a->arrow_count];
            return;
        }
    }
    if (a->arrow_count < FAO_ANALYSIS_MAX_ARROWS) {
        a->arrows[a->arrow_count].from = (uint8_t)from_sq;
        a->arrows[a->arrow_count].to = (uint8_t)to_sq;
        a->arrow_count++;
    }
}

static bool fao_ana_try_move(fao_analysis_t *a, int from_sq, int to_sq) {
    int i;
    fao_move_t match = {0};
    bool found = false;
    for (i = 0; i < a->legal_count; ++i) {
        fao_move_t m = a->legal_moves[i];
        if (m.from == (uint8_t)from_sq && m.to == (uint8_t)to_sq) {
            if ((m.flags & FAO_FLAG_PROMO) == 0u || m.promo == FAO_QUEEN) {
                match = m;
                found = true;
                break;
            }
        }
    }
    if (!found || a->cursor >= FAO_ANALYSIS_MAX_MOVES) {
        return false;
    }
    fao_move_to_san_simple(&a->board, match, a->moves[a->cursor].san);
    a->moves[a->cursor].move = match;
    a->cursor++;
    a->move_count = a->cursor;
    fao_ana_rebuild_board(a);
    fao_ana_start_review(a);
    return true;
}

bool fao_analysis_update(fao_analysis_t *a, fao_app_t *app) {
    int32_t mx = app->mouse_x;
    int32_t my = app->mouse_y;
    bool hov_flip, hov_menu;

    if (!a->initialized) {
        fao_analysis_start(a, app->analysis_title, app->analysis_uci,
                           app->analysis_side == 'B');
    }

    fao_ana_layout(a, app->win_w, app->win_h);

    /* Pull live per-move grades from background review thread */
    if (a->review_job != NULL) {
        int gi;
        int done_f;
        memset(a->grade_counts, 0, sizeof(a->grade_counts));
        for (gi = 0; gi < a->move_count; ++gi) {
            int hg;
            int grv;
#ifdef _WIN32
            hg = (int)InterlockedCompareExchange(
                (volatile LONG *)&a->review_job->has_grade[gi], 0L, 0L);
            grv = (int)InterlockedCompareExchange(
                (volatile LONG *)&a->review_job->grades[gi], 0L, 0L);
#else
            hg = __atomic_load_n(&a->review_job->has_grade[gi],
                                 __ATOMIC_ACQUIRE);
            grv = __atomic_load_n(&a->review_job->grades[gi], __ATOMIC_ACQUIRE);
#endif
            if (hg && grv >= 0 && grv < FAO_GRADE_COUNT) {
                a->moves[gi].has_grade = true;
                a->moves[gi].grade = (fao_grade_t)grv;
                a->grade_counts[grv]++;
            }
        }
#ifdef _WIN32
        done_f = (int)InterlockedCompareExchange(
            (volatile LONG *)&a->review_job->done, 0L, 0L);
#else
        done_f = __atomic_load_n(&a->review_job->done, __ATOMIC_ACQUIRE);
#endif
        if (done_f) {
            fao_ana_stop_review(a);
            a->review_done = true;
        }
    }

    /* Pull live infinite engine results */
    if (a->job != NULL) {
        int wcp, d, hb;
        uint32_t packed;
#ifdef _WIN32
        wcp = (int)InterlockedCompareExchange(
            (volatile LONG *)&a->job->white_cp, 0L, 0L);
        d = (int)InterlockedCompareExchange((volatile LONG *)&a->job->depth, 0L,
                                            0L);
        hb = (int)InterlockedCompareExchange((volatile LONG *)&a->job->has_best,
                                             0L, 0L);
        packed = (uint32_t)InterlockedCompareExchange(
            (volatile LONG *)&a->job->best_packed, 0L, 0L);
#else
        wcp = __atomic_load_n(&a->job->white_cp, __ATOMIC_ACQUIRE);
        d = __atomic_load_n(&a->job->depth, __ATOMIC_ACQUIRE);
        hb = __atomic_load_n(&a->job->has_best, __ATOMIC_ACQUIRE);
        packed = __atomic_load_n(&a->job->best_packed, __ATOMIC_ACQUIRE);
#endif
        a->eval_white_cp = wcp;
        if (d > a->eval_depth) {
            a->eval_depth = d;
        }
        if (hb) {
            fao_move_t bm = fao_unpack_move(packed);
            a->best_move = bm;
            a->has_best = true;
            fao_move_to_san_simple(&a->board, bm, a->best_san);
        }
    }

    /* Smooth eval bar target (0..1000) */
    {
        int clamped = fao_clamp_i32(a->eval_white_cp, -1000, 1000);
        int target = 500 + (clamped * 450) / 1000;
        int diff = target - a->eval_bar_sp;
        a->eval_bar_sp += diff / 5;
        if (diff != 0 && diff / 5 == 0) {
            a->eval_bar_sp += (diff > 0) ? 1 : -1;
        }
    }

    /* Keyboard stepping */
    if (app->key_left && a->cursor > 0) {
        a->cursor--;
        fao_ana_rebuild_board(a);
    } else if (app->key_right && a->cursor < a->move_count) {
        a->cursor++;
        fao_ana_rebuild_board(a);
    } else if (app->key_home && a->cursor != 0) {
        a->cursor = 0;
        fao_ana_rebuild_board(a);
    } else if (app->key_end && a->cursor != a->move_count) {
        a->cursor = a->move_count;
        fao_ana_rebuild_board(a);
    }

    hov_flip = sol_rect_contains_point(a->btn_flip_rect, mx, my);
    hov_menu = sol_rect_contains_point(a->btn_menu_rect, mx, my);
    sol_spring_retarget(&a->btn_flip_sp, hov_flip ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&a->btn_menu_sp, hov_menu ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_step(&a->btn_flip_sp, app->dt_ms);
    sol_spring_step(&a->btn_menu_sp, app->dt_ms);

    if (app->mouse_released) {
        if (hov_menu) {
            fao_analysis_shutdown(a);
            return false;
        }
        if (hov_flip) {
            a->flipped = !a->flipped;
            return true;
        }
        if (sol_rect_contains_point(a->btn_first_rect, mx, my) &&
            a->cursor != 0) {
            a->cursor = 0;
            fao_ana_rebuild_board(a);
            return true;
        }
        if (sol_rect_contains_point(a->btn_prev_rect, mx, my) &&
            a->cursor > 0) {
            a->cursor--;
            fao_ana_rebuild_board(a);
            return true;
        }
        if (sol_rect_contains_point(a->btn_next_rect, mx, my) &&
            a->cursor < a->move_count) {
            a->cursor++;
            fao_ana_rebuild_board(a);
            return true;
        }
        if (sol_rect_contains_point(a->btn_last_rect, mx, my) &&
            a->cursor != a->move_count) {
            a->cursor = a->move_count;
            fao_ana_rebuild_board(a);
            return true;
        }

        /* Clicking a move inside the move list */
        if (sol_rect_contains_point(a->list_rect, mx, my) &&
            a->move_count > 0) {
            int max_rows = (a->list_rect.h - 20) / 24;
            int total_rows = (a->move_count + 1) / 2;
            int start_row = 0;
            int cur_row = (a->cursor > 0) ? ((a->cursor - 1) / 2) : 0;
            int row_hit;
            int idx;
            if (total_rows > max_rows && cur_row >= max_rows / 2) {
                start_row = cur_row - max_rows / 2;
                if (start_row + max_rows > total_rows) {
                    start_row = total_rows - max_rows;
                }
            }
            row_hit = (my - (a->list_rect.y + 10)) / 24;
            if (row_hit >= 0 && start_row + row_hit < total_rows) {
                int r_i = start_row + row_hit;
                if (mx < a->list_rect.x + 124) {
                    idx = r_i * 2 + 1;
                } else {
                    idx = r_i * 2 + 2;
                }
                if (idx >= 1 && idx <= a->move_count) {
                    a->cursor = idx;
                    fao_ana_rebuild_board(a);
                    return true;
                }
            }
        }
    }

    /* Right-click annotations */
    if (app->rmouse_pressed) {
        int sq = fao_ana_point_to_sq(a, mx, my);
        if (sq >= 0) {
            a->rdrag_active = true;
            a->rdrag_from = sq;
        }
    }
    if (app->rmouse_released && a->rdrag_active) {
        int drop_sq = fao_ana_point_to_sq(a, mx, my);
        a->rdrag_active = false;
        if (drop_sq >= 0) {
            if (drop_sq == a->rdrag_from) {
                a->sq_marked[drop_sq] = !a->sq_marked[drop_sq];
            } else {
                fao_ana_toggle_arrow(a, a->rdrag_from, drop_sq);
            }
        }
        a->rdrag_from = -1;
    }

    /* Left-click explore moves */
    if (app->mouse_pressed) {
        int sq = fao_ana_point_to_sq(a, mx, my);
        if (sq >= 0) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            a->arrow_count = 0;
            memset(a->sq_marked, 0, sizeof(a->sq_marked));
            fao_board_piece_at(&a->board, sq, &col, &pt);
            if (pt != FAO_PIECE_NONE && (uint8_t)col == a->board.side) {
                sol_rect_t sr;
                fao_ana_sq_to_rect(a, sq, &sr);
                a->selected_sq = sq;
                a->dragging = true;
                a->drag_sq = sq;
                a->drag_off_x = mx - sr.x;
                a->drag_off_y = my - sr.y;
            } else if (a->selected_sq >= 0) {
                if (!fao_ana_try_move(a, a->selected_sq, sq)) {
                    a->selected_sq = -1;
                }
            }
        } else {
            a->selected_sq = -1;
        }
    }
    if (app->mouse_released && a->dragging) {
        int drop_sq = fao_ana_point_to_sq(a, mx, my);
        a->dragging = false;
        if (drop_sq >= 0 && drop_sq != a->drag_sq) {
            fao_ana_try_move(a, a->drag_sq, drop_sq);
        }
        a->drag_sq = -1;
    }

    return true;
}

static void fao_ana_draw_arrow_head(sol_cmd_list_t *cmds, float tx, float ty,
                                    float ux, float uy, int32_t sq_px,
                                    sol_color_t col) {
    float head_len = (float)sq_px * 0.34f;
    float head_hw = (float)sq_px * 0.21f;
    float px = -uy;
    float py = ux;
    float bx = tx - ux * head_len;
    float by = ty - uy * head_len;
    int s;
    for (s = 0; s <= 10; ++s) {
        float t = (float)s / 10.0f;
        sol_cmd_draw_line_aa(
            cmds, (int32_t)(tx + ((bx + px * head_hw * t) - tx) * 0.99f),
            (int32_t)(ty + ((by + py * head_hw * t) - ty) * 0.99f),
            (int32_t)(tx + ((bx - px * head_hw * t) - tx) * 0.99f),
            (int32_t)(ty + ((by - py * head_hw * t) - ty) * 0.99f), 3, col);
    }
    sol_cmd_draw_line_aa(cmds, (int32_t)bx, (int32_t)by, (int32_t)tx,
                         (int32_t)ty, fao_clamp_i32(sq_px / 10, 4, 8), col);
}

static void fao_ana_draw_arrow(const fao_analysis_t *a, sol_cmd_list_t *cmds,
                               int from_sq, int to_sq, sol_color_t col) {
    sol_rect_t r0, r1;
    float x0, y0, x1, y1, dx, dy, len, ux, uy, sx, sy, tx, ty, ex, ey;
    int32_t w = fao_clamp_i32(a->sq_px / 8, 5, 11);
    if (from_sq < 0 || from_sq >= 64 || to_sq < 0 || to_sq >= 64 ||
        from_sq == to_sq) {
        return;
    }
    fao_ana_sq_to_rect(a, from_sq, &r0);
    fao_ana_sq_to_rect(a, to_sq, &r1);
    x0 = (float)(r0.x + a->sq_px / 2);
    y0 = (float)(r0.y + a->sq_px / 2);
    x1 = (float)(r1.x + a->sq_px / 2);
    y1 = (float)(r1.y + a->sq_px / 2);
    dx = x1 - x0;
    dy = y1 - y0;
    len = sqrtf(dx * dx + dy * dy);
    if (len < 1.0f) {
        return;
    }
    ux = dx / len;
    uy = dy / len;
    sx = x0 + ux * ((float)a->sq_px * 0.16f);
    sy = y0 + uy * ((float)a->sq_px * 0.16f);
    tx = x1 - ux * ((float)a->sq_px * 0.06f);
    ty = y1 - uy * ((float)a->sq_px * 0.06f);
    ex = tx - ux * ((float)a->sq_px * 0.26f);
    ey = ty - uy * ((float)a->sq_px * 0.26f);
    sol_cmd_draw_line_aa(cmds, (int32_t)sx, (int32_t)sy, (int32_t)ex,
                         (int32_t)ey, w, col);
    fao_ana_draw_arrow_head(cmds, tx, ty, ux, uy, a->sq_px, col);
}

static void fao_format_eval(int cp, char out[20]) {
    if (cp >= 24000) {
        snprintf(out, 20, "+M");
    } else if (cp <= -24000) {
        snprintf(out, 20, "-M");
    } else {
        float v = (float)cp / 100.0f;
        snprintf(out, 20, "%+.1f", v);
    }
}

void fao_analysis_render(const fao_analysis_t *a, fao_app_t *app,
                         const fao_piece_atlas_t *pa,
                         const fao_grade_atlas_t *ga, sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    sol_rect_t br = a->board_rect;
    int32_t sq = a->sq_px;
    int row, col, i;
    int king_check_sq = -1;

    if (a->status == FAO_STATUS_CHECK || a->status == FAO_STATUS_CHECKMATE) {
        uint64_t kbb = a->board.pieces[a->board.side][FAO_KING];
        if (kbb != 0ull) {
            int s = 0;
            while (((kbb >> s) & 1ull) == 0ull) {
                s++;
            }
            king_check_sq = s;
        }
    }

    /* Left sidebar */
    {
        sol_rect_t sb = a->sidebar_rect;
        sol_cmd_fill_rounded_rect_ex(cmds, sb, SOL_CORNERS(16, 16, 16, 16),
                                     SOL_ARGB(200, 18, 22, 34));
        sol_cmd_draw_rounded_rect(cmds, sb, 16, 1, FAO_BORDER);
        fao_draw_text(cmds, f_bold,
                      SOL_RECT(sb.x + 16, sb.y + 18, sb.w - 32, 30), "Analysis",
                      20, SOL_COLOR_WHITE, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);
        fao_render_small_btn(cmds, f_ui, a->btn_flip_rect, "Flip Board",
                             a->btn_flip_sp.value_fp16, false, false);
        fao_render_small_btn(cmds, f_ui, a->btn_menu_rect, "Main Menu",
                             a->btn_menu_sp.value_fp16, false, false);
    }

    /* Vertical eval bar */
    {
        sol_rect_t eb = a->eval_bar_rect;
        int32_t white_h = (eb.h * a->eval_bar_sp) / 1000;
        sol_rect_t wr = SOL_RECT(eb.x, eb.y + eb.h - white_h, eb.w, white_h);
        char eval_s[20];
        fao_format_eval(a->eval_white_cp, eval_s);
        sol_cmd_fill_rounded_rect_ex(cmds, eb, SOL_CORNERS(6, 6, 6, 6),
                                     SOL_RGB(28, 32, 42));
        if (white_h > 0) {
            sol_cmd_fill_rect(cmds, wr, SOL_RGB(232, 236, 244));
        }
        sol_cmd_draw_rounded_rect(cmds, eb, 6, 1, FAO_BORDER);
        if (a->eval_white_cp >= 0) {
            fao_draw_text(cmds, f_mono,
                          SOL_RECT(eb.x, eb.y + eb.h - 20, eb.w, 18), eval_s, 9,
                          SOL_RGB(24, 28, 38), SOL_ALIGN_CENTER,
                          SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        } else {
            fao_draw_text(cmds, f_mono, SOL_RECT(eb.x, eb.y + 2, eb.w, 18),
                          eval_s, 9, SOL_RGB(232, 236, 244), SOL_ALIGN_CENTER,
                          SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        }
    }

    /* Board frame & squares */
    sol_cmd_box_shadow(cmds, SOL_RECT(br.x - 6, br.y - 6, br.w + 12, br.h + 12),
                       14, 0, 12, 28, 0, SOL_ARGB(180, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(br.x - 6, br.y - 6, br.w + 12, br.h + 12),
        SOL_CORNERS(14, 14, 14, 14), SOL_RGB(24, 28, 40));

    {
        fao_board_colors_t bc = fao_get_board_colors(app->cfg.board_theme);
        for (row = 0; row < 8; ++row) {
            for (col = 0; col < 8; ++col) {
                int f = a->flipped ? (7 - col) : col;
                int r = a->flipped ? row : (7 - row);
                int s_idx = r * 8 + f;
                bool light = ((r + f) & 1) != 0;
                bool is_last = a->has_last &&
                               (s_idx == a->last_from || s_idx == a->last_to);
                sol_rect_t sr =
                    SOL_RECT(br.x + col * sq, br.y + row * sq, sq, sq);
                sol_color_t sc = light ? (is_last ? bc.last_light : bc.light)
                                       : (is_last ? bc.last_dark : bc.dark);
                sol_cmd_fill_rect(cmds, sr, sc);
                if (s_idx == a->selected_sq) {
                    sol_cmd_fill_rect(cmds, sr, FAO_ANA_SQ_SEL);
                }
                if (s_idx == king_check_sq) {
                    sol_cmd_fill_rect(cmds, sr, FAO_ANA_SQ_CHECK);
                }
                if (a->sq_marked[s_idx]) {
                    sol_cmd_fill_rect(cmds, sr, FAO_ANA_SQ_MARK);
                }
            }
        }
    }

    /* Pieces */
    for (i = 0; i < 64; ++i) {
        fao_color_t pc;
        fao_piece_t pt = FAO_PIECE_NONE;
        sol_rect_t pr;
        if (a->dragging && i == a->drag_sq) {
            continue;
        }
        fao_board_piece_at(&a->board, i, &pc, &pt);
        if (pt == FAO_PIECE_NONE) {
            continue;
        }
        fao_ana_sq_to_rect(a, i, &pr);
        fao_pieces_draw(pa, cmds, SOL_RECT(pr.x + 3, pr.y + 3, sq - 6, sq - 6),
                        pc, pt);
    }
    if (a->dragging && a->drag_sq >= 0) {
        fao_color_t pc;
        fao_piece_t pt = FAO_PIECE_NONE;
        fao_board_piece_at(&a->board, a->drag_sq, &pc, &pt);
        if (pt != FAO_PIECE_NONE) {
            int32_t dx = app->mouse_x - a->drag_off_x;
            int32_t dy = app->mouse_y - a->drag_off_y;
            fao_pieces_draw(pa, cmds, SOL_RECT(dx, dy, sq, sq), pc, pt);
        }
    }

    /* Grade badge on the destination square of the active move */
    if (a->has_last && a->cursor > 0 && a->cursor <= a->move_count &&
        a->moves[a->cursor - 1].has_grade) {
        sol_rect_t tr;
        int32_t bsz = fao_clamp_i32(sq / 3, 18, 28);
        fao_ana_sq_to_rect(a, a->last_to, &tr);
        fao_grade_icons_draw(ga, cmds,
                             SOL_RECT(tr.x + sq - bsz + 2, tr.y - 2, bsz, bsz),
                             a->moves[a->cursor - 1].grade);
    }

    /* Best move arrow from infinite engine */
    if (a->has_best) {
        fao_ana_draw_arrow(a, cmds, a->best_move.from, a->best_move.to,
                           FAO_ANA_BEST_COL);
    }
    /* User arrows */
    for (i = 0; i < a->arrow_count; ++i) {
        fao_ana_draw_arrow(a, cmds, a->arrows[i].from, a->arrows[i].to,
                           FAO_ANA_USER_COL);
    }
    if (a->rdrag_active && a->rdrag_from >= 0) {
        int hs = fao_ana_point_to_sq(a, app->mouse_x, app->mouse_y);
        if (hs >= 0 && hs != a->rdrag_from) {
            fao_ana_draw_arrow(a, cmds, a->rdrag_from, hs,
                               sol_color_with_alpha(FAO_ANA_USER_COL, 145u));
        }
    }

    /* Right panel: engine readout + clickable move list + step buttons */
    {
        int32_t px = a->panel_rect.x;
        int32_t py = a->panel_rect.y;
        int32_t pw = a->panel_rect.w;
        char eval_s[20];
        char line_s[96];
        sol_rect_t lr = a->list_rect;

        fao_format_eval(a->eval_white_cp, eval_s);
        sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(px, py, pw, 66),
                                     SOL_CORNERS(12, 12, 12, 12),
                                     SOL_ARGB(200, 20, 24, 36));
        sol_cmd_draw_rounded_rect(cmds, SOL_RECT(px, py, pw, 66), 12, 1,
                                  FAO_BORDER);
        fao_draw_text(cmds, f_bold, SOL_RECT(px + 14, py + 8, pw - 28, 22),
                      a->title, 14, FAO_TEXT, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);
        if (a->has_best) {
            snprintf(line_s, sizeof(line_s), "Eval %s  |  d%d  |  Best: %s",
                     eval_s, a->eval_depth, a->best_san);
        } else {
            snprintf(line_s, sizeof(line_s), "Eval %s  |  d%d", eval_s,
                     a->eval_depth);
        }
        fao_draw_text(cmds, f_mono, SOL_RECT(px + 14, py + 34, pw - 28, 22),
                      line_s, 12, SOL_RGB(118, 214, 162), SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

        sol_cmd_fill_rounded_rect_ex(cmds, lr, SOL_CORNERS(12, 12, 12, 12),
                                     SOL_ARGB(185, 18, 22, 32));
        sol_cmd_draw_rounded_rect(cmds, lr, 12, 1, FAO_BORDER);
        sol_cmd_set_clip(cmds, lr);
        if (lr.h > 40) {
            int max_rows = (lr.h - 20) / 24;
            int total_rows = (a->move_count + 1) / 2;
            int start_row = 0;
            int cur_row = (a->cursor > 0) ? ((a->cursor - 1) / 2) : 0;
            int r_i;
            if (total_rows > max_rows && cur_row >= max_rows / 2) {
                start_row = cur_row - max_rows / 2;
                if (start_row + max_rows > total_rows) {
                    start_row = total_rows - max_rows;
                }
            }
            for (r_i = start_row; r_i < total_rows; ++r_i) {
                int32_t ry = lr.y + 10 + (r_i - start_row) * 24;
                char num[16];
                int wi = r_i * 2;
                int bi = wi + 1;
                snprintf(num, sizeof(num), "%d.", r_i + 1);
                fao_draw_text(cmds, f_mono, SOL_RECT(lr.x + 10, ry, 28, 22),
                              num, 12, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                              SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                if (a->cursor == wi + 1) {
                    sol_cmd_fill_rounded_rect_ex(
                        cmds, SOL_RECT(lr.x + 38, ry + 1, 84, 20),
                        SOL_CORNERS(6, 6, 6, 6), SOL_ARGB(120, 98, 148, 255));
                }
                if (a->moves[wi].has_grade) {
                    fao_grade_icons_draw(ga, cmds,
                                         SOL_RECT(lr.x + 40, ry + 3, 16, 16),
                                         a->moves[wi].grade);
                }
                fao_draw_text(cmds, f_mono, SOL_RECT(lr.x + 59, ry, 62, 22),
                              a->moves[wi].san, 13, FAO_TEXT, SOL_ALIGN_LEFT,
                              SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                if (bi < a->move_count) {
                    if (a->cursor == bi + 1) {
                        sol_cmd_fill_rounded_rect_ex(
                            cmds, SOL_RECT(lr.x + 126, ry + 1, 84, 20),
                            SOL_CORNERS(6, 6, 6, 6),
                            SOL_ARGB(120, 98, 148, 255));
                    }
                    if (a->moves[bi].has_grade) {
                        fao_grade_icons_draw(
                            ga, cmds, SOL_RECT(lr.x + 128, ry + 3, 16, 16),
                            a->moves[bi].grade);
                    }
                    fao_draw_text(
                        cmds, f_mono, SOL_RECT(lr.x + 147, ry, 62, 22),
                        a->moves[bi].san, 13, FAO_TEXT, SOL_ALIGN_LEFT,
                        SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                }
            }
        }
        sol_cmd_set_clip(cmds, SOL_RECT(0, 0, app->win_w, app->win_h));

        fao_render_small_btn(cmds, f_mono, a->btn_first_rect, "|<", 0, false,
                             a->cursor == 0);
        fao_render_small_btn(cmds, f_mono, a->btn_prev_rect, "<", 0, false,
                             a->cursor == 0);
        fao_render_small_btn(cmds, f_mono, a->btn_next_rect, ">", 0, false,
                             a->cursor >= a->move_count);
        fao_render_small_btn(cmds, f_mono, a->btn_last_rect, ">|", 0, false,
                             a->cursor >= a->move_count);
    }
}
