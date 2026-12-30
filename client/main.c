/*
 * FaOChess - Desktop entry point & main loop
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "fao_app.h"
#include "sol_backend.h"
#include "sol_gpu.h"
#include "ui/fao_analysis.h"
#include "ui/fao_game.h"
#include "ui/fao_grade_icons.h"
#include "ui/fao_menu.h"
#include "ui/fao_pieces.h"
#include "ui/fao_settings.h"
#include "ui/fao_widgets.h"

static bool fao_try_load_font(sol_font_t *font, const char *rel_a,
                              const char *rel_b, int32_t px) {
    if (sol_font_load_ttf_file(font, rel_a, px, NULL) == SOL_OK) {
        return true;
    }
    return sol_font_load_ttf_file(font, rel_b, px, NULL) == SOL_OK;
}

static void fao_app_destroy(fao_app_t *app) {
    if (app->has_ui)
        sol_font_destroy(&app->font_ui);
    if (app->has_ui_bold)
        sol_font_destroy(&app->font_ui_bold);
    if (app->has_mono_bold)
        sol_font_destroy(&app->font_mono_bold);
    app->has_ui = false;
    app->has_ui_bold = false;
    app->has_mono_bold = false;
}

static void fao_app_load_fonts(fao_app_t *app) {
    static const char *const k_reg[5][2] = {
        {"assets/fonts/Inter_24pt-Regular.ttf",    "../assets/fonts/Inter_24pt-Regular.ttf"},
        {"assets/fonts/Roboto-Regular.ttf",        "../assets/fonts/Roboto-Regular.ttf"},
        {"assets/fonts/NotoSans-Regular.ttf",      "../assets/fonts/NotoSans-Regular.ttf"},
        {"assets/fonts/JetBrainsMono-Regular.ttf", "../assets/fonts/JetBrainsMono-Regular.ttf"},
        {"assets/fonts/Lora-Regular.ttf",          "../assets/fonts/Lora-Regular.ttf"}
    };
    static const char *const k_bold[5][2] = {
        {"assets/fonts/Inter_24pt-Bold.ttf",       "../assets/fonts/Inter_24pt-Bold.ttf"},
        {"assets/fonts/Roboto-Bold.ttf",           "../assets/fonts/Roboto-Bold.ttf"},
        {"assets/fonts/NotoSans-Bold.ttf",         "../assets/fonts/NotoSans-Bold.ttf"},
        {"assets/fonts/JetBrainsMono-Bold.ttf",    "../assets/fonts/JetBrainsMono-Bold.ttf"},
        {"assets/fonts/Lora-Bold.ttf",             "../assets/fonts/Lora-Bold.ttf"}
    };
    int idx = (app->cfg.font_idx >= 0 && app->cfg.font_idx < 5) ? app->cfg.font_idx : 0;

    fao_app_destroy(app);
    app->has_ui = fao_try_load_font(&app->font_ui, k_reg[idx][0], k_reg[idx][1], 18);
    app->has_ui_bold =
        fao_try_load_font(&app->font_ui_bold, k_bold[idx][0], k_bold[idx][1], 24);
    app->has_mono_bold = fao_try_load_font(
        &app->font_mono_bold, "assets/fonts/JetBrainsMono-Bold.ttf",
        "../assets/fonts/JetBrainsMono-Bold.ttf", 14);
}

static void fao_app_init(fao_app_t *app, int32_t w, int32_t h,
                         const sol_gpu_t *gpu) {
    memset(app, 0, sizeof(*app));
    app->screen = FAO_SCREEN_MENU;
    app->running = true;
    app->win_w = w;
    app->win_h = h;
    app->start_ms = sol_time_ms();
    app->now_ms = app->start_ms;
    app->dt_ms = 16u;

    fao_settings_load(&app->cfg);
    fao_app_load_fonts(app);
    fao_menu_init(app);

    if (gpu != NULL) {
        snprintf(app->backend_label, sizeof(app->backend_label), "GPU: %s",
                 sol_gpu_adapter_name(gpu));
    } else {
        snprintf(app->backend_label, sizeof(app->backend_label), "SW: %s",
                 sol_simd_backend_name());
    }
}

int main(void) {
    sol_window_desc_t desc;
    sol_window_t *win;
    sol_gpu_t *gpu;
    sol_cmd_list_t cmds;
    fao_app_t app;
    fao_piece_atlas_t pieces;
    fao_grade_atlas_t grade_icons;
    fao_game_t game;
    fao_analysis_t analysis;
    fao_settings_ui_t settings_ui;
    fao_screen_t prev_screen = FAO_SCREEN_MENU;
    uint64_t last_ms;

    sol_mt_init(0);
    fao_chess_init();

    memset(&desc, 0, sizeof(desc));
    desc.title = "FaOChess";
    desc.x = SOL_WINDOW_POS_CENTERED;
    desc.y = SOL_WINDOW_POS_CENTERED;
    desc.width = 1280;
    desc.height = 800;
    desc.flags = SOL_WIN_RESIZABLE;

    win = sol_window_create_ex(&desc);
    if (win == NULL) {
        sol_mt_shutdown();
        return 1;
    }

    gpu = sol_gpu_create(win);
    if (sol_cmd_list_init(&cmds, 2048u) != SOL_OK) {
        sol_gpu_destroy(gpu);
        sol_window_destroy(win);
        sol_mt_shutdown();
        return 1;
    }

    {
        int32_t w = 1280;
        int32_t h = 800;
        sol_window_get_size(win, &w, &h);
        fao_app_init(&app, w, h, gpu);
    }
    fao_pieces_load_set(&pieces, app.cfg.piece_set);
    fao_grade_icons_load(&grade_icons);
    memset(&game, 0, sizeof(game));
    memset(&analysis, 0, sizeof(analysis));
    memset(&settings_ui, 0, sizeof(settings_ui));

    last_ms = sol_time_ms();

    while (app.running) {
        sol_event_t ev;
        uint64_t now;

        while (sol_window_poll_event(win, &ev)) {
            switch (ev.type) {
            case SOL_EVENT_QUIT:
                app.running = false;
                break;
            case SOL_EVENT_RESIZE:
                app.win_w = ev.width;
                app.win_h = ev.height;
                break;
            case SOL_EVENT_MOUSE_MOVE:
                app.mouse_x = ev.x;
                app.mouse_y = ev.y;
                break;
            case SOL_EVENT_MOUSE_DOWN:
                app.mouse_x = ev.x;
                app.mouse_y = ev.y;
                if (ev.button == SOL_MOUSE_LEFT) {
                    app.mouse_down = true;
                    app.mouse_pressed = true;
                } else if (ev.button == SOL_MOUSE_RIGHT) {
                    app.rmouse_down = true;
                    app.rmouse_pressed = true;
                }
                break;
            case SOL_EVENT_MOUSE_UP:
                app.mouse_x = ev.x;
                app.mouse_y = ev.y;
                if (ev.button == SOL_MOUSE_LEFT) {
                    app.mouse_down = false;
                    app.mouse_released = true;
                } else if (ev.button == SOL_MOUSE_RIGHT) {
                    app.rmouse_down = false;
                    app.rmouse_released = true;
                }
                break;
            case SOL_EVENT_KEY_DOWN:
                if (ev.key == SOL_KEY_ESCAPE) {
                    if (app.screen == FAO_SCREEN_BOT_SETUP ||
                        app.screen == FAO_SCREEN_GAME_PLACEHOLDER ||
                        app.screen == FAO_SCREEN_ANALYSIS ||
                        app.screen == FAO_SCREEN_SETTINGS) {
                        if (app.screen == FAO_SCREEN_SETTINGS) {
                            fao_settings_save(&app.cfg);
                        }
                        app.screen = FAO_SCREEN_MENU;
                    } else {
                        app.running = false;
                    }
                } else if (ev.key == SOL_KEY_LEFT) {
                    app.key_left = true;
                } else if (ev.key == SOL_KEY_RIGHT) {
                    app.key_right = true;
                } else if (ev.key == SOL_KEY_HOME) {
                    app.key_home = true;
                } else if (ev.key == SOL_KEY_END) {
                    app.key_end = true;
                }
                break;
            default:
                break;
            }
        }

        if (!app.running) {
            break;
        }
        if (app.win_w <= 0 || app.win_h <= 0) {
            sol_sleep_ms(16u);
            continue;
        }

        now = sol_time_ms();
        app.dt_ms = (uint32_t)((now > last_ms) ? (now - last_ms) : 1ull);
        if (app.dt_ms > 100u) {
            app.dt_ms = 100u;
        }
        last_ms = now;
        app.now_ms = now;

        if (app.screen == FAO_SCREEN_GAME_PLACEHOLDER) {
            if (analysis.initialized) {
                fao_analysis_shutdown(&analysis);
            }
            if (prev_screen != FAO_SCREEN_GAME_PLACEHOLDER) {
                fao_game_start(&game, &app.bot_cfg);
            }
            if (!fao_game_update(&game, &app)) {
                if (app.screen == FAO_SCREEN_GAME_PLACEHOLDER) {
                    app.screen = FAO_SCREEN_MENU;
                }
            }
        } else if (app.screen == FAO_SCREEN_ANALYSIS) {
            if (game.initialized) {
                fao_game_shutdown(&game);
            }
            if (prev_screen != FAO_SCREEN_ANALYSIS) {
                fao_analysis_start(&analysis, app.analysis_title,
                                   app.analysis_uci,
                                   app.analysis_side == 'B');
            }
            if (!fao_analysis_update(&analysis, &app)) {
                app.screen = FAO_SCREEN_MENU;
            }
        } else if (app.screen == FAO_SCREEN_SETTINGS) {
            if (prev_screen != FAO_SCREEN_SETTINGS) {
                fao_settings_init(&settings_ui, &app);
            }
            if (!fao_settings_update(&settings_ui, &app)) {
                app.screen = FAO_SCREEN_MENU;
            }
        } else {
            if (game.initialized) {
                fao_game_shutdown(&game);
            }
            if (analysis.initialized) {
                fao_analysis_shutdown(&analysis);
            }
            fao_menu_update(&app);
        }
        prev_screen = app.screen;

        if (app.pieces_dirty) {
            fao_pieces_destroy(&pieces);
            fao_pieces_load_set(&pieces, app.cfg.piece_set);
            app.pieces_dirty = false;
        }
        if (app.font_dirty) {
            fao_app_load_fonts(&app);
            app.font_dirty = false;
        }

        app.mouse_pressed = false;
        app.mouse_released = false;
        app.rmouse_pressed = false;
        app.rmouse_released = false;
        app.key_left = false;
        app.key_right = false;
        app.key_home = false;
        app.key_end = false;

        sol_cmd_list_reset(&cmds);
        fao_render_background(&app, &cmds);
        if (app.screen == FAO_SCREEN_GAME_PLACEHOLDER) {
            fao_game_render(&game, &app, &pieces, &grade_icons, &cmds);
        } else if (app.screen == FAO_SCREEN_ANALYSIS) {
            fao_analysis_render(&analysis, &app, &pieces, &grade_icons, &cmds);
        } else if (app.screen == FAO_SCREEN_SETTINGS) {
            fao_settings_render(&settings_ui, &app, &pieces, &cmds);
        } else {
            fao_menu_render(&app, &cmds);
        }

        fao_render_toast(&app, &cmds);

        if (gpu != NULL && sol_gpu_exec(gpu, &cmds, app.win_w, app.win_h)) {
            sol_gpu_present(gpu, true);
        } else {
            sol_surface_t *surf = sol_window_surface(win);
            if (surf != NULL) {
                sol_cmd_exec_software(&cmds, surf);
                sol_window_present(win);
            }
            sol_sleep_ms(8u);
        }
    }

    fao_analysis_shutdown(&analysis);
    fao_game_shutdown(&game);
    fao_grade_icons_destroy(&grade_icons);
    fao_pieces_destroy(&pieces);
    fao_app_destroy(&app);
    sol_cmd_list_destroy(&cmds);
    sol_gpu_destroy(gpu);
    sol_window_destroy(win);
    sol_mt_shutdown();
    return 0;
}
