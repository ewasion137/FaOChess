/*
 * FaOChess - SVG chess piece atlas loader
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "svg/svg.h"
#include "ui/fao_pieces.h"

static uint32_t g_piece_atlas_seq = 1u;

static bool fao_file_exists(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (fp != NULL) {
        fclose(fp);
        return true;
    }
    return false;
}

static bool fao_name_exists(char list[][64], int count, const char *name) {
    int i;
    for (i = 0; i < count; ++i) {
        if (strcmp(list[i], name) == 0) {
            return true;
        }
    }
    return false;
}

int fao_pieces_list_sets(char out_names[][64], int max_sets) {
    static const char *const k_roots[2] = {"assets/pieces", "../assets/pieces"};
    char probe[512];
    int count = 0;
    int ri;

    if (out_names == NULL || max_sets <= 0) {
        return 0;
    }

    for (ri = 0; ri < 2; ++ri) {
#ifdef _WIN32
        WIN32_FIND_DATAA fd;
        HANDLE h;
        snprintf(probe, sizeof(probe), "%s/*", k_roots[ri]);
        h = FindFirstFileA(probe, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u &&
                    fd.cFileName[0] != '.' &&
                    !fao_name_exists(out_names, count, fd.cFileName)) {
                    snprintf(probe, sizeof(probe), "%s/%s/wK.svg", k_roots[ri],
                             fd.cFileName);
                    if (fao_file_exists(probe) && count < max_sets) {
                        snprintf(out_names[count], 64, "%s", fd.cFileName);
                        count++;
                    }
                }
            } while (FindNextFileA(h, &fd) && count < max_sets);
            FindClose(h);
        }
#else
        DIR *d = opendir(k_roots[ri]);
        if (d != NULL) {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL && count < max_sets) {
                if (ent->d_name[0] == '.' ||
                    fao_name_exists(out_names, count, ent->d_name)) {
                    continue;
                }
                snprintf(probe, sizeof(probe), "%s/%s/wK.svg", k_roots[ri],
                         ent->d_name);
                if (fao_file_exists(probe)) {
                    snprintf(out_names[count], 64, "%s", ent->d_name);
                    count++;
                }
            }
            closedir(d);
        }
#endif
    }
    return count;
}

static bool fao_find_piece_dir(const char *preferred_set, char *out_dir,
                               size_t cap, char *out_name, size_t name_cap) {
    static const char *const k_roots[2] = {"assets/pieces", "../assets/pieces"};
    static const char *const k_preferred[6] = {"cburnett", "chessnut", "merida",
                                               "rhosgfx",  "spatial",  "kosal"};
    char probe[512];
    char avail[FAO_MAX_PIECE_SETS][64];
    int n_avail;
    int ri;
    int pi;

    if (preferred_set != NULL && preferred_set[0] != '\0') {
        for (ri = 0; ri < 2; ++ri) {
            snprintf(probe, sizeof(probe), "%s/%s/wK.svg", k_roots[ri],
                     preferred_set);
            if (fao_file_exists(probe)) {
                snprintf(out_dir, cap, "%s/%s", k_roots[ri], preferred_set);
                snprintf(out_name, name_cap, "%s", preferred_set);
                return true;
            }
        }
    }

    for (ri = 0; ri < 2; ++ri) {
        for (pi = 0; pi < 6; ++pi) {
            snprintf(probe, sizeof(probe), "%s/%s/wK.svg", k_roots[ri],
                     k_preferred[pi]);
            if (fao_file_exists(probe)) {
                snprintf(out_dir, cap, "%s/%s", k_roots[ri], k_preferred[pi]);
                snprintf(out_name, name_cap, "%s", k_preferred[pi]);
                return true;
            }
        }
    }

    n_avail = fao_pieces_list_sets(avail, FAO_MAX_PIECE_SETS);
    if (n_avail > 0) {
        for (ri = 0; ri < 2; ++ri) {
            snprintf(probe, sizeof(probe), "%s/%s/wK.svg", k_roots[ri],
                     avail[0]);
            if (fao_file_exists(probe)) {
                snprintf(out_dir, cap, "%s/%s", k_roots[ri], avail[0]);
                snprintf(out_name, name_cap, "%s", avail[0]);
                return true;
            }
        }
    }
    return false;
}

bool fao_pieces_load_set(fao_piece_atlas_t *pa, const char *preferred_set) {
    static const char k_col_ch[2] = {'w', 'b'};
    static const char k_pt_ch[6] = {'P', 'N', 'B', 'R', 'Q', 'K'};
    char dir[256];
    int32_t aw = FAO_PIECE_SPRITE_PX * 6;
    int32_t ah = FAO_PIECE_SPRITE_PX * 2;
    uint32_t *px;
    int c;
    int p;
    bool any = false;

    if (pa == NULL) {
        return false;
    }
    memset(pa, 0, sizeof(*pa));
    pa->version = g_piece_atlas_seq++;

    if (!fao_find_piece_dir(preferred_set, dir, sizeof(dir), pa->set_name,
                            sizeof(pa->set_name))) {
        snprintf(pa->set_name, sizeof(pa->set_name), "fallback");
        return false;
    }

    px = (uint32_t *)calloc((size_t)aw * (size_t)ah, sizeof(uint32_t));
    if (px == NULL) {
        return false;
    }
    pa->atlas.pixels = px;
    pa->atlas.owns_memory = true;
    sol_surface_init(&pa->atlas.surface, px, aw, ah, aw);

    for (c = 0; c < 2; ++c) {
        for (p = 0; p < 6; ++p) {
            char fpath[320];
            sol_image_t tile;
            const int32_t ss = 3;
            const int32_t hi = FAO_PIECE_SPRITE_PX * ss;

            snprintf(fpath, sizeof(fpath), "%s/%c%c.svg", dir, k_col_ch[c],
                     k_pt_ch[p]);
            if (fao_svg_load_file(&tile, fpath, hi, hi) == SOL_OK) {
                int32_t y;
                int32_t x;
                for (y = 0; y < FAO_PIECE_SPRITE_PX; ++y) {
                    uint32_t *dst_row =
                        px +
                        (size_t)(c * FAO_PIECE_SPRITE_PX + y) * (size_t)aw +
                        (size_t)(p * FAO_PIECE_SPRITE_PX);
                    for (x = 0; x < FAO_PIECE_SPRITE_PX; ++x) {
                        uint32_t a_sum = 0u, r_sum = 0u, g_sum = 0u, b_sum = 0u;
                        int32_t sy, sx;
                        for (sy = 0; sy < ss; ++sy) {
                            const uint32_t *srow =
                                tile.pixels +
                                (size_t)(y * ss + sy) * (size_t)hi +
                                (size_t)(x * ss);
                            for (sx = 0; sx < ss; ++sx) {
                                uint32_t sp = srow[sx];
                                uint32_t sa = SOL_COLOR_A(sp);
                                a_sum += sa;
                                r_sum += (uint32_t)SOL_COLOR_R(sp) * sa;
                                g_sum += (uint32_t)SOL_COLOR_G(sp) * sa;
                                b_sum += (uint32_t)SOL_COLOR_B(sp) * sa;
                            }
                        }
                        if (a_sum == 0u) {
                            dst_row[x] = 0u;
                        } else {
                            uint32_t n = (uint32_t)(ss * ss);
                            dst_row[x] = SOL_ARGB(
                                (a_sum + (n >> 1)) / n,
                                (r_sum + (a_sum >> 1)) / a_sum,
                                (g_sum + (a_sum >> 1)) / a_sum,
                                (b_sum + (a_sum >> 1)) / a_sum);
                        }
                    }
                }
                sol_image_destroy(&tile);
                any = true;
            }
        }
    }

    pa->loaded = any;
    if (!any) {
        sol_image_destroy(&pa->atlas);
    }
    return any;
}

bool fao_pieces_load(fao_piece_atlas_t *pa) {
    return fao_pieces_load_set(pa, NULL);
}

void fao_pieces_destroy(fao_piece_atlas_t *pa) {
    if (pa == NULL) {
        return;
    }
    if (pa->loaded) {
        sol_image_destroy(&pa->atlas);
    }
    memset(pa, 0, sizeof(*pa));
}

void fao_pieces_draw(const fao_piece_atlas_t *pa, sol_cmd_list_t *cmds,
                     sol_rect_t dst, fao_color_t col, fao_piece_t piece) {
    if (piece >= FAO_PIECE_NONE || dst.w <= 0 || dst.h <= 0) {
        return;
    }
    if (pa != NULL && pa->loaded) {
        sol_rect_t sr = SOL_RECT((int32_t)piece * FAO_PIECE_SPRITE_PX,
                                 (int32_t)col * FAO_PIECE_SPRITE_PX,
                                 FAO_PIECE_SPRITE_PX, FAO_PIECE_SPRITE_PX);
        sol_cmd_blit(cmds, dst, &pa->atlas.surface, sr, SOL_COLOR_WHITE, true,
                     SOL_BLEND_SRC_OVER, 0xFA010000ull + (uint64_t)pa->version);
    } else {
        sol_color_t fill =
            (col == FAO_WHITE) ? SOL_RGB(240, 240, 245) : SOL_RGB(35, 38, 48);
        sol_color_t brd =
            (col == FAO_WHITE) ? SOL_RGB(40, 45, 58) : SOL_RGB(195, 200, 215);
        int32_t r = (dst.w < dst.h ? dst.w : dst.h) / 3;
        sol_cmd_fill_circle(cmds, dst.x + dst.w / 2, dst.y + dst.h / 2, r,
                            fill);
        sol_cmd_draw_circle(cmds, dst.x + dst.w / 2, dst.y + dst.h / 2, r, 2,
                            brd);
    }
}
