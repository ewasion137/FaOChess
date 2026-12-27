/*
 * FaOChess - Minimal SVG path/shape rasterizer built on SolsticeSFG
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_SVG_H
#define FAO_SVG_H

#include <stddef.h>
#include <stdint.h>
#include "solsticesfg.h"

sol_status_t fao_svg_render_mem(const char *svg_xml, size_t xml_len, sol_surface_t *dst_surf,
                                sol_arena_t *scratch);

sol_status_t fao_svg_load_file(sol_image_t *out_img, const char *path, int32_t width,
                               int32_t height);

#endif /* FAO_SVG_H */
