/*
 * FaOChess - Interactive chessboard & bot match screen
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "core/fao_bot.h"
#include "engine/fao_uci.h"
#include "sol_backend.h"
#include "ui/fao_game.h"
#include "ui/fao_theme.h"
#include "ui/fao_widgets.h"

#define FAO_BOT_THINK_MS 0ull
#define FAO_BOT_SEARCH_MS 0u

#define FAO_SQ_LIGHT SOL_RGB(224, 229, 238)
#define FAO_SQ_DARK SOL_RGB(88, 108, 138)
#define FAO_SQ_LAST_L SOL_RGB(198, 214, 152)
#define FAO_SQ_LAST_D SOL_RGB(118, 148, 104)
#define FAO_SQ_SEL SOL_ARGB(140, 98, 148, 255)
#define FAO_SQ_PREMOVE SOL_ARGB(135, 196, 72, 72)
#define FAO_SQ_MARK SOL_ARGB(150, 224, 66, 66)
#define FAO_SQ_CHECK SOL_ARGB(195, 225, 65, 75)
#define FAO_ARROW_COL SOL_ARGB(205, 240, 156, 40)
#define FAO_DOT_MOVE SOL_ARGB(110, 22, 28, 42)
#define FAO_RING_CAP SOL_ARGB(150, 22, 28, 42)

struct fao_bot_job {
    fao_board_t board;
    char moves_uci[FAO_MAX_UCI_STR];
    int elo;
    uint64_t seed;
    uint32_t max_ms;
    volatile int stop;
    volatile int done;
    bool ok;
    fao_move_t move;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
};

static bool fao_bot_run_job(fao_bot_job_t *job) {
    if (job->elo >= 1320) {
        fao_uci_t *sf = fao_uci_open();
        if (sf != NULL) {
            fao_uci_result_t res;
            int depth =
                (job->elo >= 4000) ? 16 : ((job->elo >= 3000) ? 14 : 12);
            fao_uci_set_multipv(sf, 1);
            fao_uci_set_elo(sf, job->elo);
            if (fao_uci_analyze(sf, job->moves_uci, depth, 0u, &job->stop,
                                &res) &&
                res.has_best) {
                fao_move_t legal[256];
                int n = fao_gen_legal_moves(&job->board, legal, 256);
                int i;
                for (i = 0; i < n; ++i) {
                    char u[6];
                    fao_move_to_uci(legal[i], u);
                    if (strcmp(u, res.best_uci) == 0) {
                        job->move = legal[i];
                        fao_uci_close(sf);
                        return true;
                    }
                }
            }
            fao_uci_close(sf);
        }
    }
    return fao_bot_pick_move_ex(&job->board, job->elo, job->seed, job->max_ms,
                                &job->stop, &job->move);
}

#ifdef _WIN32
static DWORD WINAPI fao_bot_thread_fn(LPVOID param) {
    fao_bot_job_t *job = (fao_bot_job_t *)param;
    job->ok = fao_bot_run_job(job);
    InterlockedExchange((volatile LONG *)&job->done, 1L);
    return 0;
}
#else
static void *fao_bot_thread_fn(void *param) {
    fao_bot_job_t *job = (fao_bot_job_t *)param;
    job->ok = fao_bot_run_job(job);
    __atomic_store_n(&job->done, 1, __ATOMIC_RELEASE);
    return NULL;
}
#endif

static bool fao_bot_job_is_done(const fao_bot_job_t *job) {
#ifdef _WIN32
    return InterlockedCompareExchange((volatile LONG *)&job->done, 0L, 0L) !=
           0L;
#else
    return __atomic_load_n(&job->done, __ATOMIC_ACQUIRE) != 0;
#endif
}

struct fao_review_job {
    fao_move_t moves[FAO_MAX_HISTORY];
    int move_count;
    fao_color_t human_side;
    volatile int stop;
    volatile int done;
    int counts[FAO_GRADE_COUNT];
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
};

static void fao_build_moves_uci(const fao_game_t *g,
                                char out[FAO_MAX_UCI_STR]) {
    int i;
    size_t pos = 0;
    out[0] = '\0';
    for (i = 0; i < g->history_count; ++i) {
        char uci[6];
        size_t len;
        fao_move_to_uci(g->history[i].move, uci);
        len = strlen(uci);
        if (pos + len + 2 >= FAO_MAX_UCI_STR) {
            break;
        }
        if (pos > 0) {
            out[pos++] = ' ';
        }
        memcpy(out + pos, uci, len);
        pos += len;
        out[pos] = '\0';
    }
}

static void fao_run_review_job(fao_review_job_t *job) {
    fao_board_t b;
    int i;
    fao_board_startpos(&b);

    for (i = 0; i < job->move_count && !job->stop; ++i) {
        fao_move_t m = job->moves[i];
        fao_undo_t u;
        bool is_human = ((fao_color_t)b.side == job->human_side);

        fao_grade_t gr = FAO_GRADE_GOOD;
        if (is_human &&
            fao_review_grade_move(&b, m, i, 2, 2, &job->stop, &gr, NULL)) {
            job->counts[gr]++;
        }
        fao_board_make_move(&b, m, &u);
    }

#ifdef _WIN32
    InterlockedExchange((volatile LONG *)&job->done, 1L);
#else
    __atomic_store_n(&job->done, 1, __ATOMIC_RELEASE);
#endif
}

#ifdef _WIN32
static DWORD WINAPI fao_review_thread_fn(LPVOID param) {
    fao_run_review_job((fao_review_job_t *)param);
    return 0;
}
#else
static void *fao_review_thread_fn(void *param) {
    fao_run_review_job((fao_review_job_t *)param);
    return NULL;
}
#endif

static void fao_review_job_join_free(fao_game_t *g, bool cancel) {
    fao_review_job_t *job = g->review_job;
    if (job == NULL) {
        return;
    }
    if (cancel) {
        job->stop = 1;
    }
#ifdef _WIN32
    if (job->thread != NULL) {
        WaitForSingleObject(job->thread, INFINITE);
        CloseHandle(job->thread);
    }
#else
    pthread_join(job->thread, NULL);
#endif
    free(job);
    g->review_job = NULL;
}

static void fao_start_review_job(fao_game_t *g) {
    fao_review_job_t *job;
    int i;
    fao_review_job_join_free(g, true);
    g->review_started = true;
    g->review_done = false;
    memset(g->review_counts, 0, sizeof(g->review_counts));

    job = (fao_review_job_t *)calloc(1, sizeof(*job));
    if (job == NULL) {
        g->review_done = true;
        return;
    }
    job->move_count = g->history_count;
    job->human_side = g->human_side;
    for (i = 0; i < g->history_count; ++i) {
        job->moves[i] = g->history[i].move;
    }
#ifdef _WIN32
    job->thread = CreateThread(NULL, 0, fao_review_thread_fn, job, 0, NULL);
    if (job->thread == NULL) {
        free(job);
        g->review_done = true;
        return;
    }
#else
    if (pthread_create(&job->thread, NULL, fao_review_thread_fn, job) != 0) {
        free(job);
        g->review_done = true;
        return;
    }
#endif
    g->review_job = job;
}

static void fao_bot_job_join_free(fao_game_t *g, bool cancel) {
    fao_bot_job_t *job = g->bot_job;
    if (job == NULL) {
        return;
    }
    if (cancel) {
        job->stop = 1;
    }
#ifdef _WIN32
    if (job->thread != NULL) {
        WaitForSingleObject(job->thread, INFINITE);
        CloseHandle(job->thread);
    }
#else
    pthread_join(job->thread, NULL);
#endif
    free(job);
    g->bot_job = NULL;
}

static void fao_start_bot_turn(fao_game_t *g) {
    fao_bot_job_t *job;

    fao_bot_job_join_free(g, true);

    g->bot_thinking = true;
    g->bot_move_at_ms = sol_time_ms() + FAO_BOT_THINK_MS;

    job = (fao_bot_job_t *)calloc(1, sizeof(*job));
    if (job == NULL) {
        g->bot_thinking = false;
        return;
    }
    job->board = g->board;
    fao_build_moves_uci(g, job->moves_uci);
    job->elo = g->bot_elo;
    job->seed = sol_time_ns();
    job->max_ms = FAO_BOT_SEARCH_MS;

#ifdef _WIN32
    job->thread = CreateThread(NULL, 0, fao_bot_thread_fn, job, 0, NULL);
    if (job->thread == NULL) {
        free(job);
        g->bot_thinking = false;
        return;
    }
#else
    if (pthread_create(&job->thread, NULL, fao_bot_thread_fn, job) != 0) {
        free(job);
        g->bot_thinking = false;
        return;
    }
#endif
    g->bot_job = job;
}

static void fao_clear_annotations(fao_game_t *g) {
    memset(g->sq_marked, 0, sizeof(g->sq_marked));
    g->arrow_count = 0;
}

static void fao_toggle_arrow(fao_game_t *g, int from_sq, int to_sq) {
    int i;
    for (i = 0; i < g->arrow_count; ++i) {
        if (g->arrows[i].from == (uint8_t)from_sq &&
            g->arrows[i].to == (uint8_t)to_sq) {
            g->arrow_count--;
            g->arrows[i] = g->arrows[g->arrow_count];
            return;
        }
    }
    if (g->arrow_count < FAO_MAX_ARROWS) {
        g->arrows[g->arrow_count].from = (uint8_t)from_sq;
        g->arrows[g->arrow_count].to = (uint8_t)to_sq;
        g->arrow_count++;
    }
}

static void fao_clear_premove(fao_game_t *g) {
    g->has_premove = false;
    g->premove_from = -1;
    g->premove_to = -1;
    g->premove_promo = FAO_QUEEN;
}

static void fao_set_premove(fao_game_t *g, int from_sq, int to_sq) {
    fao_color_t col;
    fao_piece_t pt = FAO_PIECE_NONE;
    if (from_sq == to_sq) {
        return;
    }
    fao_board_piece_at(&g->board, from_sq, &col, &pt);
    if (pt == FAO_PIECE_NONE || col != g->human_side) {
        return;
    }
    g->has_premove = true;
    g->premove_from = from_sq;
    g->premove_to = to_sq;
    g->premove_promo = FAO_QUEEN;
}

static int fao_popcnt64(uint64_t x) {
    int c = 0;
    while (x != 0ull) {
        x &= x - 1ull;
        c++;
    }
    return c;
}

static bool fao_random_is_black(void) {
    static uint64_t s_counter = 0x9e3779b97f4a7c15ull;
    uint64_t x = sol_time_ns() ^ ((uint64_t)time(NULL) << 16) ^
                 (++s_counter * 0xbf58476d1ce4e5b9ull);
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ull;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebull;
    x ^= x >> 31;
    return (x & 1ull) != 0ull;
}

static void fao_game_layout(fao_game_t *g, int32_t win_w, int32_t win_h) {
    int32_t left_w = fao_clamp_i32(win_w / 6, 176, 216);
    int32_t panel_w = fao_clamp_i32(win_w / 4, 240, 300);
    int32_t profile_h = 52;
    int32_t prof_gap = 10;
    int32_t avail_w = win_w - left_w - panel_w - 88;
    int32_t avail_h = win_h - (profile_h + prof_gap) * 2 - 48;
    int32_t raw_sz = (avail_w < avail_h) ? avail_w : avail_h;
    int32_t sq = fao_clamp_i32(raw_sz / 8, 40, 92);
    int32_t bsz = sq * 8;
    int32_t center_x0 = left_w + 36;
    int32_t center_w = win_w - left_w - panel_w - 72;
    int32_t bx = center_x0 + (center_w - bsz) / 2;
    int32_t total_h = profile_h + prof_gap + bsz + prof_gap + profile_h;
    int32_t top_y = (win_h - total_h) / 2;
    int32_t by = top_y + profile_h + prof_gap;
    int32_t px;
    int32_t sx;
    int32_t sw;
    int32_t sy;

    if (bx < left_w + 32) {
        bx = left_w + 32;
    }
    if (top_y < 16) {
        top_y = 16;
        by = top_y + profile_h + prof_gap;
    }

    g->sq_px = sq;
    g->top_profile_rect = SOL_RECT(bx, top_y, bsz, profile_h);
    g->board_rect = SOL_RECT(bx, by, bsz, bsz);
    g->bot_profile_rect = SOL_RECT(bx, by + bsz + prof_gap, bsz, profile_h);

    /* Left sidebar menu */
    g->sidebar_rect = SOL_RECT(18, 18, left_w, win_h - 36);
    sx = g->sidebar_rect.x + 14;
    sw = g->sidebar_rect.w - 28;
    sy = g->sidebar_rect.y + 66;
    g->btn_new_rect = SOL_RECT(sx, sy, sw, 40);
    g->btn_flip_rect = SOL_RECT(sx, sy + 50, sw, 40);
    g->btn_resign_rect = SOL_RECT(sx, sy + 100, sw, 40);

    g->btn_friends_rect = SOL_RECT(sx, sy + 174, sw, 38);
    g->btn_online_rect = SOL_RECT(sx, sy + 220, sw, 38);
    g->btn_analysis_rect = SOL_RECT(sx, sy + 266, sw, 38);

    g->btn_menu_rect =
        SOL_RECT(sx, g->sidebar_rect.y + g->sidebar_rect.h - 54, sw, 40);

    /* Right panel */
    px = bx + bsz + 24;
    if (px + panel_w > win_w - 18) {
        panel_w = win_w - 18 - px;
    }
    g->panel_rect = SOL_RECT(px, top_y, panel_w, total_h);

    /* Game-over modal centered over board */
    {
        int32_t mw = fao_clamp_i32(bsz - 40, 340, 420);
        int32_t mh = 342;
        int32_t mx_m = bx + (bsz - mw) / 2;
        int32_t my_m = by + (bsz - mh) / 2;
        int32_t half_w = (mw - 46) / 2;
        g->over_modal_rect = SOL_RECT(mx_m, my_m, mw, mh);
        g->btn_review_rect = SOL_RECT(mx_m + 18, my_m + mh - 102, mw - 36, 40);
        g->btn_newbot_rect = SOL_RECT(mx_m + 18, my_m + mh - 52, half_w, 38);
        g->btn_rematch_rect =
            SOL_RECT(mx_m + 18 + half_w + 10, my_m + mh - 52, half_w, 38);
    }

    {
        int32_t pw = sq * 4 + 24;
        int32_t ph = sq + 24;
        int32_t pmx = bx + (bsz - pw) / 2;
        int32_t pmy = by + (bsz - ph) / 2;
        int i;
        for (i = 0; i < 4; ++i) {
            g->promo_rects[i] = SOL_RECT(pmx + 12 + i * sq, pmy + 12, sq, sq);
        }
    }
}

static void fao_sq_to_rect(const fao_game_t *g, int sq, sol_rect_t *out) {
    int f = sq & 7;
    int r = sq >> 3;
    int col = g->flipped ? (7 - f) : f;
    int row = g->flipped ? r : (7 - r);
    out->x = g->board_rect.x + col * g->sq_px;
    out->y = g->board_rect.y + row * g->sq_px;
    out->w = g->sq_px;
    out->h = g->sq_px;
}

static int fao_point_to_sq(const fao_game_t *g, int32_t x, int32_t y) {
    int col;
    int row;
    int f;
    int r;
    if (!sol_rect_contains_point(g->board_rect, x, y) || g->sq_px <= 0) {
        return -1;
    }
    col = (x - g->board_rect.x) / g->sq_px;
    row = (y - g->board_rect.y) / g->sq_px;
    if (col < 0 || col >= 8 || row < 0 || row >= 8) {
        return -1;
    }
    f = g->flipped ? (7 - col) : col;
    r = g->flipped ? row : (7 - row);
    return r * 8 + f;
}

static bool fao_game_is_over(const fao_game_t *g) {
    return g->resigned || g->time_out || g->status == FAO_STATUS_CHECKMATE ||
           g->status == FAO_STATUS_STALEMATE ||
           g->status == FAO_STATUS_DRAW_50 ||
           g->status == FAO_STATUS_DRAW_REP ||
           g->status == FAO_STATUS_DRAW_MATERIAL;
}

static void fao_commit_move(fao_game_t *g, fao_move_t m,
                            sol_rect_t from_start_px, bool from_drag) {
    fao_undo_t u;
    char san[12];
    sol_rect_t dst_r;

    fao_move_to_san_simple(&g->board, m, san);
    if (!fao_board_make_move(&g->board, m, &u)) {
        return;
    }

    if (g->timed) {
        fao_color_t moved_side = (fao_color_t)(g->board.side ^ 1);
        g->clock_ms[moved_side] += g->inc_ms;
    }

    if (g->history_count < FAO_MAX_HISTORY) {
        snprintf(g->history[g->history_count].san, 12, "%s", san);
        g->history[g->history_count].move = m;
        g->history_count++;
    }

    g->has_last_move = true;
    g->last_from = m.from;
    g->last_to = m.to;
    g->selected_sq = -1;

    fao_sq_to_rect(g, m.to, &dst_r);
    if (!from_drag) {
        fao_sq_to_rect(g, m.from, &from_start_px);
    }
    sol_spring_snap(&g->anim_x, from_start_px.x * SOL_ANIM_FX16_ONE);
    sol_spring_snap(&g->anim_y, from_start_px.y * SOL_ANIM_FX16_ONE);
    sol_spring_retarget(&g->anim_x, dst_r.x * SOL_ANIM_FX16_ONE);
    sol_spring_retarget(&g->anim_y, dst_r.y * SOL_ANIM_FX16_ONE);
    g->anim_active = g->use_animations;

    g->status = fao_board_status(&g->board);
    g->legal_count = fao_gen_legal_moves(&g->board, g->legal_moves, 256);

    if (!fao_game_is_over(g) && (fao_color_t)g->board.side != g->human_side) {
        fao_start_bot_turn(g);
    } else {
        g->bot_thinking = false;
    }
}

void fao_game_shutdown(fao_game_t *g) {
    fao_review_job_join_free(g, true);
    fao_bot_job_join_free(g, true);
    g->bot_thinking = false;
    g->initialized = false;
}

void fao_game_start(fao_game_t *g, const fao_bot_cfg_t *cfg) {
    static const int64_t k_base_ms[5] = {0, 60000, 180000, 300000, 600000};
    static const int64_t k_inc_ms[5] = {0, 0, 2000, 0, 0};
    int tidx = (cfg != NULL) ? fao_clamp_i32(cfg->time_idx, 0, 4) : 0;

    fao_review_job_join_free(g, true);
    fao_bot_job_join_free(g, true);
    memset(g, 0, sizeof(*g));
    g->initialized = true;
    fao_board_startpos(&g->board);
    g->legal_count = fao_gen_legal_moves(&g->board, g->legal_moves, 256);
    g->status = FAO_STATUS_ONGOING;

    g->side_choice = (cfg != NULL) ? cfg->side : FAO_SIDE_WHITE;
    if (g->side_choice == FAO_SIDE_BLACK) {
        g->human_side = FAO_BLACK;
    } else if (g->side_choice == FAO_SIDE_RANDOM) {
        g->human_side = fao_random_is_black() ? FAO_BLACK : FAO_WHITE;
    } else {
        g->human_side = FAO_WHITE;
    }

    g->flipped = (g->human_side == FAO_BLACK);
    g->bot_elo = (cfg != NULL) ? fao_clamp_i32(cfg->elo, 100, 4000) : 1000;

    g->timed = (tidx > 0);
    g->clock_ms[FAO_WHITE] = k_base_ms[tidx];
    g->clock_ms[FAO_BLACK] = k_base_ms[tidx];
    g->inc_ms = k_inc_ms[tidx];

    g->selected_sq = -1;
    g->drag_sq = -1;
    g->rdrag_from = -1;
    fao_clear_premove(g);
    fao_clear_annotations(g);

    sol_spring_init(&g->anim_x, 0, 950, 52);
    sol_spring_init(&g->anim_y, 0, 950, 52);
    g->anim_x.precision_fp16 = 16384; /* 0.25 px snap */
    g->anim_y.precision_fp16 = 16384;
    sol_spring_init(&g->btn_new_sp, 0, 280, 25);
    sol_spring_init(&g->btn_flip_sp, 0, 280, 25);
    sol_spring_init(&g->btn_resign_sp, 0, 280, 25);
    sol_spring_init(&g->btn_menu_sp, 0, 280, 25);
    sol_spring_init(&g->btn_review_sp, 0, 280, 25);
    sol_spring_init(&g->btn_newbot_sp, 0, 280, 25);
    sol_spring_init(&g->btn_rematch_sp, 0, 280, 25);

    if (g->human_side == FAO_BLACK) {
        fao_start_bot_turn(g);
    }
}

static bool fao_try_execute_premove(fao_game_t *g) {
    int i;
    int from_sq = g->premove_from;
    int to_sq = g->premove_to;
    uint8_t promo = g->premove_promo;
    fao_move_t match = {0};
    bool found = false;

    if (!g->has_premove) {
        return false;
    }
    fao_clear_premove(g);

    for (i = 0; i < g->legal_count; ++i) {
        fao_move_t m = g->legal_moves[i];
        if (m.from == (uint8_t)from_sq && m.to == (uint8_t)to_sq) {
            if ((m.flags & FAO_FLAG_PROMO) == 0u) {
                match = m;
                found = true;
                break;
            }
            if (m.promo == promo) {
                match = m;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        return false;
    }
    {
        sol_rect_t dummy = {0, 0, 0, 0};
        fao_commit_move(g, match, dummy, false);
    }
    return true;
}

static bool fao_try_human_move(fao_game_t *g, int from_sq, int to_sq,
                               sol_rect_t drag_px, bool from_drag,
                               bool auto_queen) {
    int i;
    int matches = 0;
    fao_move_t found = {0};
    fao_move_t queen_move = {0};

    for (i = 0; i < g->legal_count; ++i) {
        if (g->legal_moves[i].from == (uint8_t)from_sq &&
            g->legal_moves[i].to == (uint8_t)to_sq) {
            found = g->legal_moves[i];
            if (found.promo == FAO_QUEEN) {
                queen_move = found;
            }
            matches++;
        }
    }
    if (matches == 0) {
        return false;
    }
    if (matches > 1 || (found.flags & FAO_FLAG_PROMO) != 0u) {
        if (auto_queen && queen_move.to == (uint8_t)to_sq) {
            fao_commit_move(g, queen_move, drag_px, from_drag);
            return true;
        }
        g->promo_pending = true;
        g->promo_from = from_sq;
        g->promo_to = to_sq;
        return true;
    }
    fao_commit_move(g, found, drag_px, from_drag);
    return true;
}

bool fao_game_update(fao_game_t *g, fao_app_t *app) {
    int32_t mx = app->mouse_x;
    int32_t my = app->mouse_y;
    bool hov_new, hov_flip, hov_resign, hov_menu;
    if (!g->initialized) {
        fao_game_start(g, &app->bot_cfg);
    }
    g->use_animations = app->cfg.animations;
    g->cfg_threads = app->cfg.sf_threads;
    g->cfg_review_depth = app->cfg.review_depth;
    if (!g->use_animations) {
        g->anim_active = false;
    }
    if (!app->cfg.allow_premove) {
        fao_clear_premove(g);
    }

    fao_game_layout(g, app->win_w, app->win_h);

    /* Step piece spring */
    if (g->anim_active) {
        sol_spring_step(&g->anim_x, app->dt_ms);
        sol_spring_step(&g->anim_y, app->dt_ms);
        if (sol_spring_is_settled(&g->anim_x) &&
            sol_spring_is_settled(&g->anim_y)) {
            g->anim_active = false;
        }
    }

    /* Clocks */
    if (g->timed && !fao_game_is_over(g) && g->history_count > 0) {
        g->clock_ms[g->board.side] -= (int64_t)app->dt_ms;
        if (g->clock_ms[g->board.side] <= 0) {
            g->clock_ms[g->board.side] = 0;
            g->time_out = true;
            g->time_loser = (fao_color_t)g->board.side;
            g->bot_thinking = false;
        }
    }

    /* Bot turn (runs asynchronously on worker thread) */
    if (g->bot_thinking && !fao_game_is_over(g) && g->bot_job != NULL &&
        fao_bot_job_is_done(g->bot_job) && app->now_ms >= g->bot_move_at_ms) {
        bool ok = g->bot_job->ok;
        fao_move_t bm = g->bot_job->move;
        fao_bot_job_join_free(g, false);
        g->bot_thinking = false;
        if (ok) {
            sol_rect_t dummy = {0, 0, 0, 0};
            fao_commit_move(g, bm, dummy, false);
            if (!fao_game_is_over(g) &&
                (fao_color_t)g->board.side == g->human_side && g->has_premove) {
                fao_try_execute_premove(g);
            }
        }
    }

    /* Auto-save completed game to local archive & start post-game review */
    if (fao_game_is_over(g)) {
        if (!g->archive_saved && g->history_count > 0) {
            char bot_name[32];
            char uci_buf[FAO_MAX_UCI_STR];
            const char *res_str = "Draw";
            g->archive_saved = true;
            fao_build_moves_uci(g, uci_buf);
            if (g->bot_elo >= 4000) {
                snprintf(bot_name, sizeof(bot_name), "FaOBot MAX");
            } else {
                snprintf(bot_name, sizeof(bot_name), "FaOBot %d", g->bot_elo);
            }
            if (g->resigned) {
                res_str = "Loss";
            } else if (g->time_out) {
                res_str = (g->time_loser == g->human_side) ? "Loss" : "Win";
            } else if (g->status == FAO_STATUS_CHECKMATE) {
                res_str = ((fao_color_t)g->board.side == g->human_side) ? "Loss"
                                                                        : "Win";
            }
            fao_archive_append(app, bot_name,
                               (g->human_side == FAO_WHITE) ? 'W' : 'B',
                               res_str, (g->history_count + 1) / 2, uci_buf);
        }
        if (!g->review_started && g->history_count > 0) {
            fao_start_review_job(g);
        }
        if (g->review_job != NULL) {
            int done;
#ifdef _WIN32
            done = (int)InterlockedCompareExchange(
                (volatile LONG *)&g->review_job->done, 0L, 0L);
#else
            done = __atomic_load_n(&g->review_job->done, __ATOMIC_ACQUIRE);
#endif
            if (done) {
                memcpy(g->review_counts, g->review_job->counts,
                       sizeof(g->review_counts));
                fao_review_job_join_free(g, false);
                g->review_done = true;
            }
        }
    }

    /* Sidebar buttons */
    hov_new = sol_rect_contains_point(g->btn_new_rect, mx, my);
    hov_flip = sol_rect_contains_point(g->btn_flip_rect, mx, my);
    hov_resign = sol_rect_contains_point(g->btn_resign_rect, mx, my);
    hov_menu = sol_rect_contains_point(g->btn_menu_rect, mx, my);

    sol_spring_retarget(&g->btn_new_sp, hov_new ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&g->btn_flip_sp, hov_flip ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&g->btn_resign_sp, hov_resign ? SOL_ANIM_FX16_ONE : 0);
    sol_spring_retarget(&g->btn_menu_sp, hov_menu ? SOL_ANIM_FX16_ONE : 0);

    sol_spring_step(&g->btn_new_sp, app->dt_ms);
    sol_spring_step(&g->btn_flip_sp, app->dt_ms);
    sol_spring_step(&g->btn_resign_sp, app->dt_ms);
    sol_spring_step(&g->btn_menu_sp, app->dt_ms);

    if (app->mouse_released) {
        if (hov_menu) {
            fao_game_shutdown(g);
            return false;
        }
        if (hov_new) {
            fao_bot_cfg_t tmp_cfg;
            tmp_cfg.side = g->side_choice;
            tmp_cfg.elo = g->bot_elo;
            tmp_cfg.time_idx = 0;
            if (g->timed) {
                if (g->inc_ms == 2000)
                    tmp_cfg.time_idx = 2;
                else if (g->clock_ms[0] <= 70000)
                    tmp_cfg.time_idx = 1;
                else if (g->clock_ms[0] <= 310000)
                    tmp_cfg.time_idx = 3;
                else
                    tmp_cfg.time_idx = 4;
            }
            fao_game_start(g, &tmp_cfg);
            return true;
        }
        if (hov_flip) {
            g->flipped = !g->flipped;
            return true;
        }
        if (hov_resign && !fao_game_is_over(g)) {
            g->resigned = true;
            g->bot_thinking = false;
            fao_bot_job_join_free(g, true);
            fao_clear_premove(g);
            return true;
        }
        if (sol_rect_contains_point(g->btn_friends_rect, mx, my)) {
            fao_show_toast(app, "Play with friends - soon");
            return true;
        }
        if (sol_rect_contains_point(g->btn_online_rect, mx, my)) {
            fao_show_toast(app, "Online match - soon");
            return true;
        }
        if (sol_rect_contains_point(g->btn_analysis_rect, mx, my)) {
            fao_build_moves_uci(g, app->analysis_uci);
            snprintf(app->analysis_title, sizeof(app->analysis_title),
                     (g->bot_elo >= 4000) ? "vs FaOBot MAX" : "vs FaOBot %d",
                     g->bot_elo);
            app->analysis_side = (g->human_side == FAO_WHITE) ? 'W' : 'B';
            fao_game_shutdown(g);
            app->screen = FAO_SCREEN_ANALYSIS;
            return false;
        }
    }

    /* Game-over modal buttons */
    if (fao_game_is_over(g)) {
        bool hov_rev = sol_rect_contains_point(g->btn_review_rect, mx, my);
        bool hov_nb = sol_rect_contains_point(g->btn_newbot_rect, mx, my);
        bool hov_rem = sol_rect_contains_point(g->btn_rematch_rect, mx, my);
        sol_spring_retarget(&g->btn_review_sp, hov_rev ? SOL_ANIM_FX16_ONE : 0);
        sol_spring_retarget(&g->btn_newbot_sp, hov_nb ? SOL_ANIM_FX16_ONE : 0);
        sol_spring_retarget(&g->btn_rematch_sp,
                            hov_rem ? SOL_ANIM_FX16_ONE : 0);
        sol_spring_step(&g->btn_review_sp, app->dt_ms);
        sol_spring_step(&g->btn_newbot_sp, app->dt_ms);
        sol_spring_step(&g->btn_rematch_sp, app->dt_ms);

        if (app->mouse_released) {
            if (hov_rev) {
                fao_build_moves_uci(g, app->analysis_uci);
                snprintf(app->analysis_title, sizeof(app->analysis_title),
                         (g->bot_elo >= 4000) ? "vs FaOBot MAX"
                                              : "vs FaOBot %d",
                         g->bot_elo);
                app->analysis_side = (g->human_side == FAO_WHITE) ? 'W' : 'B';
                fao_game_shutdown(g);
                app->screen = FAO_SCREEN_ANALYSIS;
                return false;
            }
            if (hov_nb) {
                fao_game_shutdown(g);
                app->screen = FAO_SCREEN_BOT_SETUP;
                sol_spring_snap(&app->modal_sp, 0);
                sol_spring_retarget(&app->modal_sp, SOL_ANIM_FX16_ONE);
                return false;
            }
            if (hov_rem) {
                fao_bot_cfg_t tmp_cfg;
                tmp_cfg.side = g->side_choice;
                tmp_cfg.elo = g->bot_elo;
                tmp_cfg.time_idx = 0;
                if (g->timed) {
                    if (g->inc_ms == 2000)
                        tmp_cfg.time_idx = 2;
                    else if (g->clock_ms[0] <= 70000)
                        tmp_cfg.time_idx = 1;
                    else if (g->clock_ms[0] <= 310000)
                        tmp_cfg.time_idx = 3;
                    else
                        tmp_cfg.time_idx = 4;
                }
                fao_game_start(g, &tmp_cfg);
                return true;
            }
        }
    }

    /* Right-click square highlight & arrows */
    if (app->rmouse_pressed) {
        int sq = fao_point_to_sq(g, mx, my);
        if (sq >= 0) {
            g->rdrag_active = true;
            g->rdrag_from = sq;
            g->selected_sq = -1;
            g->dragging = false;
            fao_clear_premove(g);
        }
    }
    if (app->rmouse_released && g->rdrag_active) {
        int drop_sq = fao_point_to_sq(g, mx, my);
        g->rdrag_active = false;
        if (drop_sq >= 0) {
            if (drop_sq == g->rdrag_from) {
                g->sq_marked[drop_sq] = !g->sq_marked[drop_sq];
            } else {
                fao_toggle_arrow(g, g->rdrag_from, drop_sq);
            }
        }
        g->rdrag_from = -1;
    }

    if (fao_game_is_over(g)) {
        g->dragging = false;
        fao_clear_premove(g);
        return true;
    }

    /* Promotion modal input */
    if (g->promo_pending) {
        static const fao_piece_t k_pr[4] = {FAO_QUEEN, FAO_ROOK, FAO_BISHOP,
                                            FAO_KNIGHT};
        if (app->mouse_released) {
            int i;
            bool picked = false;
            for (i = 0; i < 4; ++i) {
                if (sol_rect_contains_point(g->promo_rects[i], mx, my)) {
                    int k;
                    for (k = 0; k < g->legal_count; ++k) {
                        fao_move_t m = g->legal_moves[k];
                        if (m.from == (uint8_t)g->promo_from &&
                            m.to == (uint8_t)g->promo_to &&
                            m.promo == (uint8_t)k_pr[i]) {
                            sol_rect_t dummy = {0, 0, 0, 0};
                            fao_commit_move(g, m, dummy, false);
                            picked = true;
                            break;
                        }
                    }
                    break;
                }
            }
            g->promo_pending = false;
            if (!picked) {
                g->selected_sq = -1;
            }
        }
        return true;
    }

    /* Board click & drag (works for both normal moves and premoves) */
    {
        bool human_turn = ((fao_color_t)g->board.side == g->human_side);

        if (app->mouse_pressed) {
            int sq = fao_point_to_sq(g, mx, my);
            if (sq >= 0) {
                fao_color_t col;
                fao_piece_t pt = FAO_PIECE_NONE;
                fao_clear_annotations(g);
                fao_board_piece_at(&g->board, sq, &col, &pt);

                if (pt != FAO_PIECE_NONE && col == g->human_side) {
                    sol_rect_t sr;
                    fao_sq_to_rect(g, sq, &sr);
                    g->selected_sq = sq;
                    g->dragging = true;
                    g->drag_sq = sq;
                    g->drag_off_x = mx - sr.x;
                    g->drag_off_y = my - sr.y;
                } else if (g->selected_sq >= 0) {
                    if (human_turn) {
                        sol_rect_t dummy = {0, 0, 0, 0};
                        if (!fao_try_human_move(g, g->selected_sq, sq, dummy,
                                                false, app->cfg.auto_queen)) {
                            g->selected_sq = -1;
                        }
                    } else if (app->cfg.allow_premove) {
                        fao_set_premove(g, g->selected_sq, sq);
                        g->selected_sq = -1;
                    } else {
                        g->selected_sq = -1;
                    }
                } else if (!human_turn) {
                    fao_clear_premove(g);
                }
            } else {
                g->selected_sq = -1;
                if (!human_turn) {
                    fao_clear_premove(g);
                }
            }
        }

        if (app->mouse_released && g->dragging) {
            int drop_sq = fao_point_to_sq(g, mx, my);
            sol_rect_t drag_px = SOL_RECT(
                mx - g->drag_off_x, my - g->drag_off_y, g->sq_px, g->sq_px);
            g->dragging = false;
            if (drop_sq >= 0 && drop_sq != g->drag_sq) {
                if (human_turn) {
                    fao_try_human_move(g, g->drag_sq, drop_sq, drag_px, true,
                                       app->cfg.auto_queen);
                } else if (app->cfg.allow_premove) {
                    fao_set_premove(g, g->drag_sq, drop_sq);
                    g->selected_sq = -1;
                } else {
                    g->selected_sq = -1;
                }
            }
            g->drag_sq = -1;
        }
    }

    return true;
}

static void fao_format_clock(int64_t ms, char out[16]) {
    int64_t sec;
    if (ms < 0) {
        ms = 0;
    }
    sec = (ms + 999) / 1000;
    snprintf(out, 16, "%02d:%02d", (int)(sec / 60), (int)(sec % 60));
}

static void fao_render_profile_bar(const fao_game_t *g, fao_app_t *app,
                                   const fao_piece_atlas_t *pa,
                                   sol_cmd_list_t *cmds, sol_rect_t r,
                                   fao_color_t side, const char *name,
                                   bool active_turn) {
    static const int k_start_cnt[5] = {8, 2, 2, 2, 1};
    static const int k_mat_val[5] = {1, 3, 3, 5, 9};
    static const fao_piece_t k_disp_order[5] = {FAO_QUEEN, FAO_ROOK, FAO_BISHOP,
                                                FAO_KNIGHT, FAO_PAWN};
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    sol_color_t bg =
        active_turn ? SOL_ARGB(232, 30, 38, 56) : SOL_ARGB(200, 20, 24, 36);
    sol_color_t brd = active_turn ? FAO_ACCENT : FAO_BORDER;
    fao_color_t enemy = (fao_color_t)(side ^ 1);
    int my_mat = 0;
    int opp_mat = 0;
    int p;
    int32_t cap_x;
    int32_t cap_y;
    int32_t icon_sz = 18;
    sol_rect_t avatar_r = SOL_RECT(r.x + 8, r.y + 8, r.h - 16, r.h - 16);

    sol_cmd_fill_rounded_rect_ex(cmds, r, SOL_CORNERS(12, 12, 12, 12), bg);
    sol_cmd_draw_rounded_rect(cmds, r, 12, active_turn ? 2 : 1, brd);

    /* Avatar badge showing player's king piece */
    sol_cmd_fill_rounded_rect_ex(cmds, avatar_r, SOL_CORNERS(8, 8, 8, 8),
                                 (side == FAO_WHITE)
                                     ? SOL_ARGB(46, 230, 235, 245)
                                     : SOL_ARGB(140, 12, 15, 24));
    fao_pieces_draw(pa, cmds,
                    SOL_RECT(avatar_r.x + 3, avatar_r.y + 3, avatar_r.w - 6,
                             avatar_r.h - 6),
                    side, FAO_KING);

    /* Player name */
    fao_draw_text(
        cmds, f_bold,
        SOL_RECT(avatar_r.x + avatar_r.w + 10, r.y + 5, r.w - 165, 22), name,
        15, active_turn ? SOL_COLOR_WHITE : FAO_TEXT, SOL_ALIGN_LEFT,
        SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

    /* Compute material score */
    for (p = 0; p < 5; ++p) {
        my_mat += fao_popcnt64(g->board.pieces[side][p]) * k_mat_val[p];
        opp_mat += fao_popcnt64(g->board.pieces[enemy][p]) * k_mat_val[p];
    }

    /* Draw miniature captured pieces (enemy pieces captured by this side) */
    cap_x = avatar_r.x + avatar_r.w + 8;
    cap_y = r.y + 27;
    for (p = 0; p < 5; ++p) {
        fao_piece_t pt = k_disp_order[p];
        int remaining = fao_popcnt64(g->board.pieces[enemy][pt]);
        int captured = k_start_cnt[pt] - remaining;
        int k;
        if (captured <= 0) {
            continue;
        }
        for (k = 0; k < captured; ++k) {
            if (cap_x + icon_sz > r.x + r.w - 118) {
                break;
            }
            fao_pieces_draw(pa, cmds, SOL_RECT(cap_x, cap_y, icon_sz, icon_sz),
                            enemy, pt);
            cap_x += 11;
        }
        cap_x += 4;
    }

    if (my_mat > opp_mat) {
        char mbuf[16];
        snprintf(mbuf, sizeof(mbuf), "+%d", my_mat - opp_mat);
        fao_draw_text(cmds, f_mono, SOL_RECT(cap_x + 2, cap_y, 44, icon_sz),
                      mbuf, 12, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }

    if (g->timed) {
        char cstr[16];
        int64_t clk_ms = g->clock_ms[side];
        sol_rect_t cr = SOL_RECT(r.x + r.w - 92, r.y + 9, 82, r.h - 18);
        fao_format_clock(clk_ms, cstr);
        sol_cmd_fill_rounded_rect_ex(cmds, cr, SOL_CORNERS(8, 8, 8, 8),
                                     (active_turn && clk_ms < 15000)
                                         ? SOL_RGB(165, 48, 56)
                                         : SOL_RGB(14, 18, 28));
        fao_draw_text(cmds, f_mono, cr, cstr, 15,
                      active_turn ? SOL_COLOR_WHITE : FAO_TEXT_MUTED,
                      SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
    }
}

static void fao_draw_arrow_head(sol_cmd_list_t *cmds, float tx, float ty,
                                float ux, float uy, int32_t sq_px,
                                sol_color_t col) {
    float head_len = (float)sq_px * 0.36f;
    float head_hw = (float)sq_px * 0.22f;
    float px = -uy;
    float py = ux;
    float bx = tx - ux * head_len;
    float by = ty - uy * head_len;
    int steps = 10;
    int s;
    for (s = 0; s <= steps; ++s) {
        float t = (float)s / (float)steps;
        float lx = bx + px * head_hw * t;
        float ly = by + py * head_hw * t;
        float rx = bx - px * head_hw * t;
        float ry = by - py * head_hw * t;
        sol_cmd_draw_line_aa(cmds, (int32_t)(tx + (lx - tx) * 0.99f),
                             (int32_t)(ty + (ly - ty) * 0.99f),
                             (int32_t)(tx + (rx - tx) * 0.99f),
                             (int32_t)(ty + (ry - ty) * 0.99f), 3, col);
    }
    /* Solid center spine & edges */
    sol_cmd_draw_line_aa(cmds, (int32_t)bx, (int32_t)by, (int32_t)tx,
                         (int32_t)ty, fao_clamp_i32(sq_px / 10, 4, 9), col);
    sol_cmd_draw_line_aa(cmds, (int32_t)(bx + px * head_hw),
                         (int32_t)(by + py * head_hw), (int32_t)tx, (int32_t)ty,
                         3, col);
    sol_cmd_draw_line_aa(cmds, (int32_t)(bx - px * head_hw),
                         (int32_t)(by - py * head_hw), (int32_t)tx, (int32_t)ty,
                         3, col);
    sol_cmd_draw_line_aa(
        cmds, (int32_t)(bx + px * head_hw), (int32_t)(by + py * head_hw),
        (int32_t)(bx - px * head_hw), (int32_t)(by - py * head_hw), 3, col);
}

static void fao_draw_board_arrow(const fao_game_t *g, sol_cmd_list_t *cmds,
                                 int from_sq, int to_sq, sol_color_t col) {
    sol_rect_t r0;
    sol_rect_t r1;
    float x0, y0, x1, y1;
    int df, dr, adf, adr;
    int32_t shaft_w = fao_clamp_i32(g->sq_px / 7, 6, 13);

    if (from_sq < 0 || from_sq >= 64 || to_sq < 0 || to_sq >= 64 ||
        from_sq == to_sq) {
        return;
    }

    fao_sq_to_rect(g, from_sq, &r0);
    fao_sq_to_rect(g, to_sq, &r1);
    x0 = (float)(r0.x + g->sq_px / 2);
    y0 = (float)(r0.y + g->sq_px / 2);
    x1 = (float)(r1.x + g->sq_px / 2);
    y1 = (float)(r1.y + g->sq_px / 2);

    df = (to_sq & 7) - (from_sq & 7);
    dr = (to_sq >> 3) - (from_sq >> 3);
    adf = (df < 0) ? -df : df;
    adr = (dr < 0) ? -dr : dr;

    if ((adf == 1 && adr == 2) || (adf == 2 && adr == 1)) {
        /* L-shaped path for knight jumps */
        float mx_c = (adr == 2) ? x0 : x1;
        float my_c = (adr == 2) ? y1 : y0;
        float dx1 = mx_c - x0;
        float dy1 = my_c - y0;
        float len1 = sqrtf(dx1 * dx1 + dy1 * dy1);
        float dx2 = x1 - mx_c;
        float dy2 = y1 - my_c;
        float len2 = sqrtf(dx2 * dx2 + dy2 * dy2);
        float ux1 = (len1 > 0.1f) ? dx1 / len1 : 0.0f;
        float uy1 = (len1 > 0.1f) ? dy1 / len1 : 0.0f;
        float ux2 = (len2 > 0.1f) ? dx2 / len2 : 0.0f;
        float uy2 = (len2 > 0.1f) ? dy2 / len2 : 0.0f;
        float sx = x0 + ux1 * ((float)g->sq_px * 0.18f);
        float sy = y0 + uy1 * ((float)g->sq_px * 0.18f);
        float tx = x1 - ux2 * ((float)g->sq_px * 0.06f);
        float ty = y1 - uy2 * ((float)g->sq_px * 0.06f);
        float ex = tx - ux2 * ((float)g->sq_px * 0.28f);
        float ey = ty - uy2 * ((float)g->sq_px * 0.28f);

        sol_cmd_draw_line_aa(cmds, (int32_t)sx, (int32_t)sy, (int32_t)mx_c,
                             (int32_t)my_c, shaft_w, col);
        sol_cmd_draw_line_aa(cmds, (int32_t)mx_c, (int32_t)my_c, (int32_t)ex,
                             (int32_t)ey, shaft_w, col);
        sol_cmd_fill_circle(cmds, (int32_t)mx_c, (int32_t)my_c, shaft_w / 2,
                            col);
        fao_draw_arrow_head(cmds, tx, ty, ux2, uy2, g->sq_px, col);
    } else {
        float dx = x1 - x0;
        float dy = y1 - y0;
        float len = sqrtf(dx * dx + dy * dy);
        float ux, uy, sx, sy, tx, ty, ex, ey;
        if (len < 1.0f) {
            return;
        }
        ux = dx / len;
        uy = dy / len;
        sx = x0 + ux * ((float)g->sq_px * 0.18f);
        sy = y0 + uy * ((float)g->sq_px * 0.18f);
        tx = x1 - ux * ((float)g->sq_px * 0.06f);
        ty = y1 - uy * ((float)g->sq_px * 0.06f);
        ex = tx - ux * ((float)g->sq_px * 0.28f);
        ey = ty - uy * ((float)g->sq_px * 0.28f);

        sol_cmd_draw_line_aa(cmds, (int32_t)sx, (int32_t)sy, (int32_t)ex,
                             (int32_t)ey, shaft_w, col);
        fao_draw_arrow_head(cmds, tx, ty, ux, uy, g->sq_px, col);
    }
}

void fao_game_render(const fao_game_t *g, fao_app_t *app,
                     const fao_piece_atlas_t *pa, const fao_grade_atlas_t *ga,
                     sol_cmd_list_t *cmds) {
    sol_font_t *f_bold = fao_bold_font(app);
    sol_font_t *f_ui = fao_ui_font(app);
    sol_font_t *f_mono = fao_mono_font(app);
    sol_rect_t br = g->board_rect;
    int32_t sq = g->sq_px;
    int row;
    int col;
    int i;
    int king_check_sq = -1;

    if (g->status == FAO_STATUS_CHECK || g->status == FAO_STATUS_CHECKMATE) {
        uint64_t kbb = g->board.pieces[g->board.side][FAO_KING];
        if (kbb != 0ull) {
            int s = 0;
            while (((kbb >> s) & 1ull) == 0ull)
                s++;
            king_check_sq = s;
        }
    }

    /* Board frame & shadow */
    sol_cmd_box_shadow(cmds, SOL_RECT(br.x - 6, br.y - 6, br.w + 12, br.h + 12),
                       14, 0, 12, 28, 0, SOL_ARGB(180, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(
        cmds, SOL_RECT(br.x - 6, br.y - 6, br.w + 12, br.h + 12),
        SOL_CORNERS(14, 14, 14, 14), SOL_RGB(24, 28, 40));

    /* Squares */

    fao_board_colors_t bc = fao_get_board_colors(app->cfg.board_theme);
    for (row = 0; row < 8; ++row) {
        for (col = 0; col < 8; ++col) {
            int f = g->flipped ? (7 - col) : col;
            int r = g->flipped ? row : (7 - row);
            int s_idx = r * 8 + f;
            bool light = ((r + f) & 1) != 0;
            bool is_last = g->has_last_move &&
                           (s_idx == g->last_from || s_idx == g->last_to);
            sol_rect_t sr = SOL_RECT(br.x + col * sq, br.y + row * sq, sq, sq);
            sol_color_t sc = light ? (is_last ? bc.last_light : bc.light)
                                   : (is_last ? bc.last_dark : bc.dark);

            sol_cmd_fill_rect(cmds, sr, sc);
            if (g->has_premove &&
                (s_idx == g->premove_from || s_idx == g->premove_to)) {
                sol_cmd_fill_rect(cmds, sr, FAO_SQ_PREMOVE);
            }
            if (s_idx == g->selected_sq) {
                sol_cmd_fill_rect(cmds, sr, FAO_SQ_SEL);
            }
            if (s_idx == king_check_sq) {
                sol_cmd_fill_rect(cmds, sr, FAO_SQ_CHECK);
            }
            if (g->sq_marked[s_idx]) {
                sol_cmd_fill_rect(cmds, sr, FAO_SQ_MARK);
            }
        }
    }

    /* Coordinates */
    if (app->cfg.show_coords) {
        for (i = 0; i < 8; ++i) {
            char lbl[2] = {0, 0};
            int f = g->flipped ? (7 - i) : i;
            int r = g->flipped ? i : (7 - i);
            lbl[0] = (char)('a' + f);
            fao_draw_text(
                cmds, f_mono,
                SOL_RECT(br.x + i * sq + sq - 14, br.y + br.h - 16, 12, 14),
                lbl, 11, ((i + (g->flipped ? 0 : 7)) & 1) ? bc.dark : bc.light,
                SOL_ALIGN_RIGHT, SOL_VALIGN_BOTTOM, SOL_WRAP_NONE);
            lbl[0] = (char)('1' + r);
            fao_draw_text(
                cmds, f_mono, SOL_RECT(br.x + 3, br.y + i * sq + 2, 12, 14),
                lbl, 11, ((r + (g->flipped ? 7 : 0)) & 1) ? bc.dark : bc.light,
                SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
        }
    }

    /* Legal move hints (only on human turn) */
    if (app->cfg.show_hints && g->selected_sq >= 0 && !g->promo_pending &&
        (fao_color_t)g->board.side == g->human_side) {
        for (i = 0; i < g->legal_count; ++i) {
            if (g->legal_moves[i].from == (uint8_t)g->selected_sq) {
                sol_rect_t tr;
                fao_sq_to_rect(g, g->legal_moves[i].to, &tr);
                if ((g->legal_moves[i].flags & FAO_FLAG_CAPTURE) != 0u) {
                    sol_cmd_draw_circle(cmds, tr.x + sq / 2, tr.y + sq / 2,
                                        (sq * 2) / 5, 4, FAO_RING_CAP);
                } else {
                    sol_cmd_fill_circle(cmds, tr.x + sq / 2, tr.y + sq / 2,
                                        sq / 6, FAO_DOT_MOVE);
                }
            }
        }
    }

    /* Pieces on board */
    {
        int s_idx;
        for (s_idx = 0; s_idx < 64; ++s_idx) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            sol_rect_t pr;

            if (g->dragging && s_idx == g->drag_sq) {
                continue;
            }
            if (g->anim_active && g->has_last_move && s_idx == g->last_to) {
                continue;
            }
            fao_board_piece_at(&g->board, s_idx, &col, &pt);
            if (pt == FAO_PIECE_NONE) {
                continue;
            }
            fao_sq_to_rect(g, s_idx, &pr);
            fao_pieces_draw(pa, cmds,
                            SOL_RECT(pr.x + 3, pr.y + 3, sq - 6, sq - 6), col,
                            pt);
        }

        /* Springing moved piece */
        if (g->anim_active && g->has_last_move &&
            !(g->dragging && g->drag_sq == g->last_to)) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            fao_board_piece_at(&g->board, g->last_to, &col, &pt);
            if (pt != FAO_PIECE_NONE) {
                int32_t ax = g->anim_x.value_fp16 / SOL_ANIM_FX16_ONE;
                int32_t ay = g->anim_y.value_fp16 / SOL_ANIM_FX16_ONE;
                fao_pieces_draw(pa, cmds,
                                SOL_RECT(ax + 3, ay + 3, sq - 6, sq - 6), col,
                                pt);
            }
        }

        /* Dragged piece on top with lift shadow */
        if (g->dragging && g->drag_sq >= 0) {
            fao_color_t col;
            fao_piece_t pt = FAO_PIECE_NONE;
            fao_board_piece_at(&g->board, g->drag_sq, &col, &pt);
            if (pt != FAO_PIECE_NONE) {
                int32_t dx = app->mouse_x - g->drag_off_x;
                int32_t dy = app->mouse_y - g->drag_off_y;
                int32_t lift = sq / 10;
                sol_cmd_fill_circle(cmds, dx + sq / 2, dy + sq / 2 + 8, sq / 3,
                                    SOL_ARGB(85, 0, 0, 0));
                fao_pieces_draw(pa, cmds,
                                SOL_RECT(dx - lift / 2, dy - lift / 2,
                                         sq + lift, sq + lift),
                                col, pt);
            }
        }
    }

    /* Arrows on top of pieces */
    for (i = 0; i < g->arrow_count; ++i) {
        fao_draw_board_arrow(g, cmds, g->arrows[i].from, g->arrows[i].to,
                             FAO_ARROW_COL);
    }
    if (g->rdrag_active && g->rdrag_from >= 0) {
        int hov_sq = fao_point_to_sq(g, app->mouse_x, app->mouse_y);
        if (hov_sq >= 0 && hov_sq != g->rdrag_from) {
            fao_draw_board_arrow(g, cmds, g->rdrag_from, hov_sq,
                                 sol_color_with_alpha(FAO_ARROW_COL, 145u));
        }
    }

    /* Left sidebar menu */
    {
        sol_rect_t sb = g->sidebar_rect;
        sol_cmd_fill_rounded_rect_ex(cmds, sb, SOL_CORNERS(16, 16, 16, 16),
                                     SOL_ARGB(200, 18, 22, 34));
        sol_cmd_draw_rounded_rect(cmds, sb, 16, 1, FAO_BORDER);
        fao_draw_text(cmds, f_bold,
                      SOL_RECT(sb.x + 16, sb.y + 18, sb.w - 32, 30), "FaOChess",
                      20, SOL_COLOR_WHITE, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE,
                      SOL_WRAP_NONE);

        fao_render_small_btn(cmds, f_ui, g->btn_new_rect, "New Game",
                             g->btn_new_sp.value_fp16, true, false);
        fao_render_small_btn(cmds, f_ui, g->btn_flip_rect, "Flip Board",
                             g->btn_flip_sp.value_fp16, false, false);
        fao_render_small_btn(cmds, f_ui, g->btn_resign_rect, "Resign",
                             g->btn_resign_sp.value_fp16, false,
                             fao_game_is_over(g));

        sol_cmd_fill_rect(
            cmds, SOL_RECT(sb.x + 16, g->btn_resign_rect.y + 56, sb.w - 32, 1),
            SOL_ARGB(40, 255, 255, 255));

        fao_render_small_btn(cmds, f_ui, g->btn_friends_rect, "Friends (Soon)",
                             0, false, true);
        fao_render_small_btn(cmds, f_ui, g->btn_online_rect, "Online (Soon)", 0,
                             false, true);
        fao_render_small_btn(cmds, f_ui, g->btn_analysis_rect, "Analysis", 0,
                             false, false);

        fao_render_small_btn(cmds, f_ui, g->btn_menu_rect, "Main Menu",
                             g->btn_menu_sp.value_fp16, false, false);
    }

    /* Top (opponent) & bottom (player) profile bars */
    {
        fao_color_t top_col = g->flipped ? FAO_WHITE : FAO_BLACK;
        fao_color_t bot_col = (fao_color_t)(top_col ^ 1);
        char top_name[48];
        char bot_name[48];

        if (top_col == g->human_side) {
            snprintf(top_name, sizeof(top_name), "You");
            if (g->bot_elo >= 4000) {
                snprintf(bot_name, sizeof(bot_name), "FaOBot MAX");
            } else {
                snprintf(bot_name, sizeof(bot_name), "FaOBot %d", g->bot_elo);
            }
        } else {
            if (g->bot_elo >= 4000) {
                snprintf(top_name, sizeof(top_name), "FaOBot MAX");
            } else {
                snprintf(top_name, sizeof(top_name), "FaOBot %d", g->bot_elo);
            }
            snprintf(bot_name, sizeof(bot_name), "You");
        }

        fao_render_profile_bar(
            g, app, pa, cmds, g->top_profile_rect, top_col, top_name,
            !fao_game_is_over(g) && (fao_color_t)g->board.side == top_col);
        fao_render_profile_bar(
            g, app, pa, cmds, g->bot_profile_rect, bot_col, bot_name,
            !fao_game_is_over(g) && (fao_color_t)g->board.side == bot_col);
    }

    /* Right side panel (status + move list) */
    {
        int32_t px = g->panel_rect.x;
        int32_t pw = g->panel_rect.w;
        int32_t py = g->panel_rect.y;
        int32_t ph = g->panel_rect.h;
        const char *status_msg = "Your move";
        sol_color_t status_col = FAO_TEXT;
        sol_rect_t list_r = SOL_RECT(px, py + 48, pw, ph - 48);

        /* Status bar */
        if (g->resigned) {
            status_msg = "Resigned - Bot wins";
            status_col = FAO_GOLD;
        } else if (g->time_out) {
            status_msg = (g->time_loser == FAO_WHITE) ? "Time out - Black wins"
                                                      : "Time out - White wins";
            status_col = FAO_GOLD;
        } else if (g->status == FAO_STATUS_CHECKMATE) {
            status_msg = (g->board.side == FAO_WHITE)
                             ? "Checkmate - Black wins"
                             : "Checkmate - White wins";
            status_col = FAO_GOLD;
        } else if (g->status == FAO_STATUS_STALEMATE) {
            status_msg = "Stalemate - Draw";
            status_col = FAO_TEXT_MUTED;
        } else if (g->status == FAO_STATUS_DRAW_50 ||
                   g->status == FAO_STATUS_DRAW_REP ||
                   g->status == FAO_STATUS_DRAW_MATERIAL) {
            status_msg = "Draw";
            status_col = FAO_TEXT_MUTED;
        } else if (g->bot_thinking) {
            status_msg = "Bot thinking...";
            status_col = FAO_VIOLET;
        } else if (g->status == FAO_STATUS_CHECK) {
            status_msg = "Check!";
            status_col = SOL_RGB(245, 110, 115);
        } else if ((fao_color_t)g->board.side != g->human_side) {
            status_msg = "Opponent turn";
        }

        sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(px, py, pw, 38),
                                     SOL_CORNERS(10, 10, 10, 10),
                                     SOL_ARGB(190, 20, 24, 36));
        sol_cmd_draw_rounded_rect(cmds, SOL_RECT(px, py, pw, 38), 10, 1,
                                  FAO_BORDER);
        fao_draw_text(cmds, f_bold, SOL_RECT(px + 12, py, pw - 24, 38),
                      status_msg, 14, status_col, SOL_ALIGN_LEFT,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

        /* Move list */
        sol_cmd_fill_rounded_rect_ex(cmds, list_r, SOL_CORNERS(12, 12, 12, 12),
                                     SOL_ARGB(185, 18, 22, 32));
        sol_cmd_draw_rounded_rect(cmds, list_r, 12, 1, FAO_BORDER);
        sol_cmd_set_clip(cmds, list_r);
        if (list_r.h > 60) {
            int max_rows = (list_r.h - 20) / 22;
            int total_rows = (g->history_count + 1) / 2;
            int start_row =
                (total_rows > max_rows) ? (total_rows - max_rows) : 0;
            int r_i;
            for (r_i = start_row; r_i < total_rows; ++r_i) {
                int32_t ry = list_r.y + 10 + (r_i - start_row) * 22;
                char row_num[16];
                int w_idx = r_i * 2;
                int b_idx = r_i * 2 + 1;
                snprintf(row_num, sizeof(row_num), "%d.", r_i + 1);
                fao_draw_text(cmds, f_mono, SOL_RECT(list_r.x + 12, ry, 36, 20),
                              row_num, 13, FAO_TEXT_MUTED, SOL_ALIGN_LEFT,
                              SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                fao_draw_text(cmds, f_mono, SOL_RECT(list_r.x + 52, ry, 76, 20),
                              g->history[w_idx].san, 13, FAO_TEXT,
                              SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                if (b_idx < g->history_count) {
                    fao_draw_text(
                        cmds, f_mono, SOL_RECT(list_r.x + 132, ry, 76, 20),
                        g->history[b_idx].san, 13, FAO_TEXT, SOL_ALIGN_LEFT,
                        SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                }
            }
        }
        sol_cmd_set_clip(cmds, SOL_RECT(0, 0, app->win_w, app->win_h));
    }

    /* Promotion picker overlay */
    if (g->promo_pending) {
        static const fao_piece_t k_pr[4] = {FAO_QUEEN, FAO_ROOK, FAO_BISHOP,
                                            FAO_KNIGHT};
        sol_rect_t box =
            SOL_RECT(g->promo_rects[0].x - 12, g->promo_rects[0].y - 12,
                     sq * 4 + 24, sq + 24);
        sol_cmd_fill_rect(cmds, br, SOL_ARGB(140, 8, 10, 18));
        sol_cmd_blur_rounded(cmds, box, 16, 12);
        sol_cmd_box_shadow(cmds, box, 16, 0, 10, 26, 0, SOL_ARGB(190, 0, 0, 0));
        sol_cmd_fill_rounded_rect_ex(cmds, box, SOL_CORNERS(16, 16, 16, 16),
                                     FAO_PANEL_BG);
        sol_cmd_draw_rounded_rect(cmds, box, 16, 1, FAO_BORDER_HI);

        for (i = 0; i < 4; ++i) {
            sol_rect_t pr = g->promo_rects[i];
            bool hov = sol_rect_contains_point(pr, app->mouse_x, app->mouse_y);
            if (hov) {
                sol_cmd_fill_rounded_rect_ex(cmds, pr,
                                             SOL_CORNERS(10, 10, 10, 10),
                                             SOL_ARGB(110, 98, 148, 255));
            }
            fao_pieces_draw(pa, cmds,
                            SOL_RECT(pr.x + 4, pr.y + 4, sq - 8, sq - 8),
                            g->human_side, k_pr[i]);
        }
    }

    /* Game-over compact modal with live move evaluation summary */
    if (fao_game_is_over(g)) {
        static const char *const k_grade_names[FAO_GRADE_COUNT] = {
            "Brilliant",  "Great",   "Best",    "Good", "Book",  "Tricky",
            "Inaccuracy", "Mistake", "Blunder", "Miss", "Forced"};
        static const sol_color_t k_grade_cols[FAO_GRADE_COUNT] = {
            SOL_RGB(38, 218, 224),  /* Brilliant */
            SOL_RGB(78, 148, 255),  /* Great */
            SOL_RGB(86, 214, 108),  /* Best */
            SOL_RGB(122, 198, 128), /* Good */
            SOL_RGB(224, 198, 72),  /* Book */
            SOL_RGB(168, 92, 255),  /* Tricky */
            SOL_RGB(236, 198, 78),  /* Inaccuracy */
            SOL_RGB(240, 142, 62),  /* Mistake */
            SOL_RGB(235, 76, 82),   /* Blunder */
            SOL_RGB(228, 72, 118),  /* Miss */
            SOL_RGB(182, 188, 198)  /* Forced */
        };
        static const int k_win_grades[9] = {
            FAO_GRADE_BRILLIANT,  FAO_GRADE_GREAT,   FAO_GRADE_BEST,
            FAO_GRADE_GOOD,       FAO_GRADE_BOOK,    FAO_GRADE_TRICKY,
            FAO_GRADE_INACCURACY, FAO_GRADE_MISTAKE, FAO_GRADE_MISS};
        static const int k_draw_grades[9] = {
            FAO_GRADE_BRILLIANT, FAO_GRADE_GREAT,   FAO_GRADE_BEST,
            FAO_GRADE_GOOD,      FAO_GRADE_TRICKY,  FAO_GRADE_INACCURACY,
            FAO_GRADE_MISTAKE,   FAO_GRADE_BLUNDER, FAO_GRADE_MISS};
        static const int k_loss_grades[8] = {
            FAO_GRADE_BRILLIANT, FAO_GRADE_GREAT,      FAO_GRADE_BEST,
            FAO_GRADE_TRICKY,    FAO_GRADE_INACCURACY, FAO_GRADE_MISTAKE,
            FAO_GRADE_BLUNDER,   FAO_GRADE_MISS};

        sol_rect_t mr = g->over_modal_rect;
        const char *title = "Draw";
        const char *reason = "Draw";
        sol_color_t title_col = FAO_TEXT;
        const int *grades = k_draw_grades;
        int grade_n = 7;
        int is_win = 0;
        int is_loss = 0;

        if (g->resigned) {
            is_loss = 1;
            reason = "Resigned";
        } else if (g->time_out) {
            if (g->time_loser == g->human_side) {
                is_loss = 1;
            } else {
                is_win = 1;
            }
            reason = "Time out";
        } else if (g->status == FAO_STATUS_CHECKMATE) {
            if ((fao_color_t)g->board.side == g->human_side) {
                is_loss = 1;
            } else {
                is_win = 1;
            }
            reason = "Checkmate";
        } else if (g->status == FAO_STATUS_STALEMATE) {
            reason = "Stalemate";
        } else if (g->status == FAO_STATUS_DRAW_50) {
            reason = "50-move rule";
        } else if (g->status == FAO_STATUS_DRAW_REP) {
            reason = "Repetition";
        } else if (g->status == FAO_STATUS_DRAW_MATERIAL) {
            reason = "Insufficient material";
        }

        if (is_win) {
            title = "You won!";
            title_col = SOL_RGB(118, 214, 148);
            grades = k_win_grades;
            grade_n = 9;
        } else if (is_loss) {
            title = "Lose";
            title_col = SOL_RGB(235, 108, 114);
            grades = k_loss_grades;
            grade_n = 8;
        } else {
            grade_n = 9;
        }

        sol_cmd_fill_rect(cmds, br, SOL_ARGB(145, 8, 10, 18));
        sol_cmd_box_shadow(cmds, mr, 16, 0, 14, 30, 0, SOL_ARGB(200, 0, 0, 0));
        sol_cmd_fill_rounded_rect_ex(cmds, mr, SOL_CORNERS(16, 16, 16, 16),
                                     SOL_ARGB(242, 22, 27, 40));
        sol_cmd_draw_rounded_rect(cmds, mr, 16, 1, FAO_BORDER_HI);

        fao_draw_text(
            cmds, f_bold, SOL_RECT(mr.x + 18, mr.y + 16, mr.w - 36, 30), title,
            24, title_col, SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        fao_draw_text(cmds, f_ui, SOL_RECT(mr.x + 18, mr.y + 46, mr.w - 36, 20),
                      reason, 13, FAO_TEXT_MUTED, SOL_ALIGN_CENTER,
                      SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);

        sol_cmd_fill_rect(cmds, SOL_RECT(mr.x + 18, mr.y + 74, mr.w - 36, 1),
                          SOL_ARGB(42, 255, 255, 255));

        /* Evaluation summary area */
        if (!g->review_done) {
            fao_draw_text(cmds, f_mono,
                          SOL_RECT(mr.x + 18, mr.y + 84, mr.w - 36, 102),
                          "Evaluating moves...", 13, FAO_TEXT_MUTED,
                          SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        } else {
            int col_w = (mr.w - 44) / 2;
            int gi;
            for (gi = 0; gi < grade_n; ++gi) {
                int id = grades[gi];
                int cx = mr.x + 18 + (gi % 2) * (col_w + 8);
                int cy = mr.y + 86 + (gi / 2) * 24;
                char cnt_s[16];
                snprintf(cnt_s, sizeof(cnt_s), "%d", g->review_counts[id]);
                if (ga != NULL && ga->loaded[id]) {
                    fao_grade_icons_draw(ga, cmds, SOL_RECT(cx, cy + 1, 18, 18),
                                         (fao_grade_t)id);
                } else {
                    sol_cmd_fill_circle(cmds, cx + 8, cy + 10, 5,
                                        k_grade_cols[id]);
                }
                fao_draw_text(cmds, f_ui, SOL_RECT(cx + 22, cy, col_w - 52, 20),
                              k_grade_names[id], 12, FAO_TEXT, SOL_ALIGN_LEFT,
                              SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                fao_draw_text(cmds, f_mono,
                              SOL_RECT(cx + col_w - 28, cy, 24, 20), cnt_s, 12,
                              k_grade_cols[id], SOL_ALIGN_RIGHT,
                              SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
            }
        }

        fao_render_small_btn(cmds, f_bold, g->btn_review_rect, "Match review",
                             g->btn_review_sp.value_fp16, true, false);
        fao_render_small_btn(cmds, f_ui, g->btn_newbot_rect, "New bot",
                             g->btn_newbot_sp.value_fp16, false, false);
        fao_render_small_btn(cmds, f_ui, g->btn_rematch_rect, "Rematch",
                             g->btn_rematch_sp.value_fp16, false, false);
    }
}
