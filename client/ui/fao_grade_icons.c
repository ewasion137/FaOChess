/*
 * FaOChess - Move grade SVG icon atlas (3x3 supersampled)
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "svg/svg.h"
#include "ui/fao_grade_icons.h"

static const char *const k_icon_files[FAO_GRADE_COUNT] = {
    "Brilliant.svg", "Great.svg",  "Best.svg",       "Good.svg",
    "Book.svg",      "Tricky.svg", "Inaccuracy.svg", "Mistake.svg",
    "Blunder.svg",   "Miss.svg",   "Forced.svg"};

bool fao_grade_icons_load(fao_grade_atlas_t *ga) {
    static const char *const k_roots[2] = {"assets/move", "../assets/move"};
    int32_t aw = FAO_GRADE_ICON_PX * FAO_GRADE_COUNT;
    int32_t ah = FAO_GRADE_ICON_PX;
    uint32_t *px;
    int i;

    if (ga == NULL) {
        return false;
    }
    memset(ga, 0, sizeof(*ga));

    px = (uint32_t *)calloc((size_t)aw * (size_t)ah, sizeof(uint32_t));
    if (px == NULL) {
        return false;
    }
    ga->atlas.pixels = px;
    ga->atlas.owns_memory = true;
    sol_surface_init(&ga->atlas.surface, px, aw, ah, aw);

    for (i = 0; i < FAO_GRADE_COUNT; ++i) {
        const int32_t ss = 3;
        const int32_t hi = FAO_GRADE_ICON_PX * ss;
        sol_image_t tile;
        bool ok = false;
        int ri;

        for (ri = 0; ri < 2; ++ri) {
            char path[256];
            snprintf(path, sizeof(path), "%s/%s", k_roots[ri], k_icon_files[i]);
            if (fao_svg_load_file(&tile, path, hi, hi) == SOL_OK) {
                ok = true;
                break;
            }
        }
        if (!ok) {
            continue;
        }

        {
            int32_t y, x;
            for (y = 0; y < FAO_GRADE_ICON_PX; ++y) {
                uint32_t *drow = px + (size_t)y * (size_t)aw +
                                 (size_t)(i * FAO_GRADE_ICON_PX);
                for (x = 0; x < FAO_GRADE_ICON_PX; ++x) {
                    uint32_t a_sum = 0u, r_sum = 0u, g_sum = 0u, b_sum = 0u;
                    int32_t sy, sx;
                    for (sy = 0; sy < ss; ++sy) {
                        const uint32_t *srow =
                            tile.pixels + (size_t)(y * ss + sy) * (size_t)hi +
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
                        drow[x] = 0u;
                    } else {
                        uint32_t n = (uint32_t)(ss * ss);
                        drow[x] = SOL_ARGB((a_sum + (n >> 1)) / n,
                                           (r_sum + (a_sum >> 1)) / a_sum,
                                           (g_sum + (a_sum >> 1)) / a_sum,
                                           (b_sum + (a_sum >> 1)) / a_sum);
                    }
                }
            }
        }
        sol_image_destroy(&tile);
        ga->loaded[i] = true;
        ga->any_loaded = true;
    }

    if (!ga->any_loaded) {
        sol_image_destroy(&ga->atlas);
    }
    return ga->any_loaded;
}

void fao_grade_icons_destroy(fao_grade_atlas_t *ga) {
    if (ga == NULL) {
        return;
    }
    if (ga->any_loaded) {
        sol_image_destroy(&ga->atlas);
    }
    memset(ga, 0, sizeof(*ga));
}

void fao_grade_icons_draw(const fao_grade_atlas_t *ga, sol_cmd_list_t *cmds,
                          sol_rect_t dst, fao_grade_t grade) {
    if (ga == NULL || !ga->any_loaded || (int)grade < 0 ||
        grade >= FAO_GRADE_COUNT || !ga->loaded[grade]) {
        return;
    }
    sol_cmd_blit(cmds, dst, &ga->atlas.surface,
                 SOL_RECT((int32_t)grade * FAO_GRADE_ICON_PX, 0,
                          FAO_GRADE_ICON_PX, FAO_GRADE_ICON_PX),
                 SOL_COLOR_WHITE, true, SOL_BLEND_SRC_OVER, 0xFA020001ull);
}
