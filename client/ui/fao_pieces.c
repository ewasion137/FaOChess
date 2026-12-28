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

static bool fao_file_exists(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (fp != NULL) {
        fclose(fp);
        return true;
    }
    return false;
}

static bool fao_find_piece_dir(char *out_dir, size_t cap, char *out_name,
                               size_t name_cap) {
    static const char *const k_roots[2] = {"assets/pieces", "../assets/pieces"};
    static const char *const k_preferred[6] = {"cburnett", "chessnut", "merida",
                                               "rhosgfx",  "spatial",  "kosal"};
    char probe[512];
    int ri;
    int pi;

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

#ifdef _WIN32
    for (ri = 0; ri < 2; ++ri) {
        WIN32_FIND_DATAA fd;
        HANDLE h;
        snprintf(probe, sizeof(probe), "%s/*", k_roots[ri]);
        h = FindFirstFileA(probe, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u &&
                    fd.cFileName[0] != '.') {
                    snprintf(probe, sizeof(probe), "%s/%s/wK.svg", k_roots[ri],
                             fd.cFileName);
                    if (fao_file_exists(probe)) {
                        snprintf(out_dir, cap, "%s/%s", k_roots[ri],
                                 fd.cFileName);
                        snprintf(out_name, name_cap, "%s", fd.cFileName);
                        FindClose(h);
                        return true;
                    }
                }
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    }
#else
    for (ri = 0; ri < 2; ++ri) {
        DIR *d = opendir(k_roots[ri]);
        if (d != NULL) {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL) {
                if (ent->d_name[0] == '.') {
                    continue;
                }
                snprintf(probe, sizeof(probe), "%s/%s/wK.svg", k_roots[ri],
                         ent->d_name);
                if (fao_file_exists(probe)) {
                    snprintf(out_dir, cap, "%s/%s", k_roots[ri], ent->d_name);
                    snprintf(out_name, name_cap, "%s", ent->d_name);
                    closedir(d);
                    return true;
                }
            }
            closedir(d);
        }
    }
#endif
    return false;
}

bool fao_pieces_load(fao_piece_atlas_t *pa) {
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

    if (!fao_find_piece_dir(dir, sizeof(dir), pa->set_name,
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
            const int32_t hi =
                FAO_PIECE_SPRITE_PX * ss; /* 480x480 -> 160x160 */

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
                        uint32_t a_sum = 0u;
                        uint32_t r_sum = 0u;
                        uint32_t g_sum = 0u;
                        uint32_t b_sum = 0u;
                        int32_t sy;
                        int32_t sx;

                        /* Average in premultiplied space to eliminate dark
                         * halos and aliasing */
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
                            uint32_t a_out = (a_sum + (n >> 1)) / n;
                            uint32_t r_out = (r_sum + (a_sum >> 1)) / a_sum;
                            uint32_t g_out = (g_sum + (a_sum >> 1)) / a_sum;
                            uint32_t b_out = (b_sum + (a_sum >> 1)) / a_sum;
                            dst_row[x] = SOL_ARGB(a_out, r_out, g_out, b_out);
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
    {
        int32_t min_x = FAO_PIECE_SPRITE_PX, min_y = FAO_PIECE_SPRITE_PX;
        int32_t max_x = -1, max_y = -1;
        int32_t yy, xx;
        for (yy = 0; yy < FAO_PIECE_SPRITE_PX; ++yy) {
            for (xx = 0; xx < FAO_PIECE_SPRITE_PX; ++xx) {
                uint32_t pcol = px[(size_t)yy * (size_t)aw + (size_t)xx];
                if (SOL_COLOR_A(pcol) > 0u) {
                    if (xx < min_x)
                        min_x = xx;
                    if (xx > max_x)
                        max_x = xx;
                    if (yy < min_y)
                        min_y = yy;
                    if (yy > max_y)
                        max_y = yy;
                }
            }
        }
        fprintf(stderr, "[Pieces] set='%s' wP bbox=(%d,%d)-(%d,%d)\n",
                pa->set_name, min_x, min_y, max_x, max_y);
    }
    return any;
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
                     SOL_BLEND_SRC_OVER, 0xFA010001ull);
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
