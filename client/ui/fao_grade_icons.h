/*
 * FaOChess - Move grade SVG icon atlas (assets/move)
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_GRADE_ICONS_H
#define FAO_GRADE_ICONS_H

#include "core/fao_review.h"
#include "solsticesfg.h"

#define FAO_GRADE_ICON_PX 64

typedef struct fao_grade_atlas {
    sol_image_t atlas;
    bool loaded[FAO_GRADE_COUNT];
    bool any_loaded;
} fao_grade_atlas_t;

bool fao_grade_icons_load(fao_grade_atlas_t *ga);
void fao_grade_icons_destroy(fao_grade_atlas_t *ga);
void fao_grade_icons_draw(const fao_grade_atlas_t *ga, sol_cmd_list_t *cmds,
                          sol_rect_t dst, fao_grade_t grade);

#endif /* FAO_GRADE_ICONS_H */
