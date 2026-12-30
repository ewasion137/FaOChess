/*
 * FaOChess — UI palette, typography & animation helpers
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_THEME_H
#define FAO_THEME_H

#include "fao_app.h"

#define FAO_BG_TOP      SOL_RGB(11, 14, 22)
#define FAO_PANEL_BG    SOL_ARGB(212, 22, 27, 40)
#define FAO_CARD_BG     SOL_ARGB(225, 28, 34, 50)
#define FAO_CARD_HOV    SOL_ARGB(240, 36, 44, 65)
#define FAO_CARD_PRI    SOL_ARGB(240, 44, 78, 152)
#define FAO_CARD_PRI_HV SOL_ARGB(250, 56, 98, 188)
#define FAO_CARD_LOCK   SOL_ARGB(170, 22, 26, 37)
#define FAO_BORDER      SOL_ARGB(60, 255, 255, 255)
#define FAO_BORDER_HI   SOL_ARGB(155, 130, 180, 255)
#define FAO_BORDER_LOCK SOL_ARGB(36, 255, 255, 255)
#define FAO_TEXT        SOL_RGB(242, 245, 252)
#define FAO_TEXT_MUTED  SOL_RGB(148, 160, 188)
#define FAO_TEXT_LOCK   SOL_RGB(108, 118, 142)
#define FAO_ACCENT      SOL_RGB(98, 148, 255)
#define FAO_ACCENT_SOFT SOL_ARGB(65, 98, 148, 255)
#define FAO_VIOLET      SOL_RGB(168, 118, 255)
#define FAO_SHADOW      SOL_ARGB(145, 0, 0, 0)
#define FAO_GOLD        SOL_RGB(242, 198, 92)

static inline int32_t fao_clamp_i32(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static inline int32_t fao_sp_lerp(int32_t a, int32_t b, int32_t sp_fp16) {
    return sol_anim_lerp_i32(a, b, sp_fp16);
}

static inline uint8_t fao_sp_u8(int32_t sp_fp16) {
    int32_t v = (sp_fp16 * 255) / SOL_ANIM_FX16_ONE;
    return (uint8_t)fao_clamp_i32(v, 0, 255);
}

static inline sol_font_t *fao_ui_font(fao_app_t *app) {
    if (app->has_ui) {
        return &app->font_ui;
    }
    if (app->has_ui_bold) {
        return &app->font_ui_bold;
    }
    return NULL;
}

static inline sol_font_t *fao_bold_font(fao_app_t *app) {
    if (app->has_ui_bold) {
        return &app->font_ui_bold;
    }
    if (app->has_ui) {
        return &app->font_ui;
    }
    return NULL;
}

static inline sol_font_t *fao_mono_font(fao_app_t *app) {
    if (app->has_mono_bold) {
        return &app->font_mono_bold;
    }
    return fao_bold_font(app);
}

static inline void fao_draw_text(sol_cmd_list_t *cmds, sol_font_t *font, sol_rect_t box,
                                 const char *text, int32_t px, sol_color_t col,
                                 sol_text_align_t align, sol_text_valign_t valign,
                                 sol_text_wrap_t wrap) {
    sol_text_style_t st;
    if (font == NULL || text == NULL) {
        return;
    }
    st = sol_text_style_default(col);
    st.px_height = px;
    sol_text_record_box(cmds, font, box, text, (size_t)-1, &st, align, valign, wrap);
}

typedef struct fao_board_colors {
    const char *name;
    sol_color_t light;
    sol_color_t dark;
    sol_color_t last_light;
    sol_color_t last_dark;
} fao_board_colors_t;

static inline fao_board_colors_t fao_get_board_colors(int32_t theme_idx) {
    static const fao_board_colors_t k_themes[5] = {
        {"Slate",
         SOL_RGB(224, 229, 238), SOL_RGB(88, 108, 138),
         SOL_RGB(198, 214, 152), SOL_RGB(118, 148, 104)},
        {"Walnut",
         SOL_RGB(236, 214, 184), SOL_RGB(158, 110, 70),
         SOL_RGB(222, 206, 122), SOL_RGB(172, 138, 68)},
        {"Green",
         SOL_RGB(238, 238, 210), SOL_RGB(118, 150, 86),
         SOL_RGB(246, 246, 128), SOL_RGB(186, 202, 68)},
        {"Graphite",
         SOL_RGB(200, 204, 212), SOL_RGB(78, 86, 100),
         SOL_RGB(174, 194, 152), SOL_RGB(102, 124, 96)},
        {"Midnight",
         SOL_RGB(154, 166, 188), SOL_RGB(50, 60, 80),
         SOL_RGB(134, 164, 146), SOL_RGB(74, 104, 102)}
    };
    if (theme_idx < 0 || theme_idx >= 5) {
        theme_idx = 0;
    }
    return k_themes[theme_idx];
}

#endif /* FAO_THEME_H */
