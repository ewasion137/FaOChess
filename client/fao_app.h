/*
 * FaOChess — Application state & screen definitions
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAO_APP_H
#define FAO_APP_H

#include <stdbool.h>
#include <stdint.h>
#include "solsticesfg.h"

typedef enum fao_screen {
    FAO_SCREEN_MENU = 0,
    FAO_SCREEN_BOT_SETUP,
    FAO_SCREEN_GAME_PLACEHOLDER,
    FAO_SCREEN_ANALYSIS,
    FAO_SCREEN_SETTINGS
} fao_screen_t;

typedef struct fao_settings_cfg {
    char piece_set[64];
    int32_t board_theme;  /* 0=Slate, 1=Walnut, 2=Green, 3=Graphite, 4=Midnight */
    int32_t font_idx;     /* 0=Inter, 1=Roboto, 2=Noto Sans, 3=JB Mono, 4=Lora */
    bool animations;
    bool show_coords;
    bool show_hints;
    bool allow_premove;
    bool auto_queen;
    int32_t sf_threads;   /* 1, 2, 4, 8 */
    int32_t review_depth; /* 10, 12, 14, 16 */
} fao_settings_cfg_t;

typedef enum fao_side_choice {
    FAO_SIDE_WHITE = 0,
    FAO_SIDE_RANDOM = 1,
    FAO_SIDE_BLACK = 2
} fao_side_choice_t;

typedef struct fao_anim_card {
    const char *title;
    const char *subtitle;
    const char *lock_reason;
    bool locked;
    bool primary;
    bool hovered;
    bool pressed;
    sol_rect_t rect;
    sol_spring_t hover_sp; /* 0..65536 */
    sol_spring_t press_sp; /* 0..65536 */
    sol_spring_t shake_sp; /* px * 65536 horizontal recoil when locked */
} fao_anim_card_t;

typedef struct fao_bot_cfg {
    fao_side_choice_t side;
    int32_t elo;      /* 100..4000 */
    int32_t time_idx; /* 0..4 */
} fao_bot_cfg_t;

#define FAO_MAX_ARCHIVE 64
#define FAO_MAX_UCI_STR 2048

typedef struct fao_archive_entry {
    char date[20];
    char opponent[32];
    char side;
    char result[16];
    int32_t moves;
    char moves_uci[FAO_MAX_UCI_STR];
} fao_archive_entry_t;

typedef struct fao_app {
    fao_screen_t screen;
    bool running;

    int32_t win_w;
    int32_t win_h;
    int32_t mouse_x;
    int32_t mouse_y;
    bool mouse_down;
    bool mouse_pressed;
    bool mouse_released;
    bool rmouse_down;
    bool rmouse_pressed;
    bool rmouse_released;
    bool key_left;
    bool key_right;
    bool key_home;
    bool key_end;

    uint64_t start_ms;
    uint64_t now_ms;
    uint32_t dt_ms;

    /* Loaded fonts (with fallback if missing) */
    sol_font_t font_ui;
    sol_font_t font_ui_bold;
    sol_font_t font_mono_bold;
    bool has_ui;
    bool has_ui_bold;
    bool has_mono_bold;

    /* Menu cards: 0=Bot, 1=Friend(locked), 2=Online(locked), 3=Analysis(locked) */
    fao_anim_card_t cards[4];
    sol_spring_t btn_settings_sp;
    sol_spring_t btn_quit_sp;
    sol_rect_t btn_settings_rect;
    sol_rect_t btn_quit_rect;

    /* Bot Setup overlay state & springs */
    fao_bot_cfg_t bot_cfg;
    sol_spring_t modal_sp; /* 0..65536 open animation */
    sol_rect_t side_rects[3];
    sol_rect_t elo_slider_rect;
    bool elo_dragging;
    sol_rect_t time_rects[5];
    sol_rect_t btn_back_rect;
    sol_rect_t btn_start_rect;
    sol_spring_t btn_back_sp;
    sol_spring_t btn_start_sp;

    /* Placeholder game back button */
    sol_rect_t game_back_rect;
    sol_spring_t game_back_sp;

    /* Toast notification */
    char toast_text[128];
    uint64_t toast_until_ms;
    sol_spring_t toast_sp; /* 0..65536 */

    /* Match archive (local file; server later) */
    fao_archive_entry_t archive[FAO_MAX_ARCHIVE];
    int archive_count;
    sol_rect_t archive_rect;

    /* Pending game handoff for Analysis mode */
    char analysis_uci[FAO_MAX_UCI_STR];
    char analysis_title[64];
    char analysis_side;

    /* User settings & live reload flags */
    fao_settings_cfg_t cfg;
    bool pieces_dirty;
    bool font_dirty;

    /* Backend info */
    char backend_label[96];
} fao_app_t;

#endif /* FAO_APP_H */
