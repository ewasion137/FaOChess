# FaOChess Roadmap

Cross-platform chess client and server written in pure C99 with SolsticeSFG,
custom SVG rasterizer, miniaudio, and local Stockfish 19 integration.
License: GPL-3.0-or-later.

---

## Completed Foundation
- [x] Project layout (`core/`, `client/`, `server/`, `assets/`, `third_party/`) and `THIRD_PARTY_NOTICES.md`
- [x] SolsticeSFG GPU rendering (D3D11 / WGL / Metal / GLX / GLES3) with software SIMD fallback
- [x] Custom pure-C99 SVG rasterizer (`client/svg/svg.c`) with path commands, arcs, `xlink:href`, linear/radial gradients, and 3x3 supersampling
- [x] 64-bit bitboard chess core (`core/fao_board.c`): legal moves, castling, en passant, promotions, Zobrist repetition, 50-move, insufficient material
- [x] Built-in alpha-beta bot (`core/fao_bot.c`) for low Elo (`100..1300`)
- [x] Stockfish 19 UCI wrapper (`client/engine/fao_uci.c`) for high Elo (`1320..4000 MAX`) and MultiPV-2 move review
- [x] Main menu, Bot Setup modal with Elo slider (`100..4000`), and time controls
- [x] Interactive board with drag-and-drop, click-to-move, spring animations, premoves, promotion picker, clocks, captured pieces, material diff, right-click arrows/highlights
- [x] Local match archive (`faochess_archive.txt`) with click-to-review
- [x] Infinite analysis screen with vertical eval bar, best-move arrow, and move stepping
- [x] 11 custom move-grade SVG badges (`assets/move/`)

---

## Phase 1: Engine, Review & Analysis Polish
- [ ] Replace embedded base64 JPEG in `assets/move/Brilliant.svg` with a clean vector circle + gradient
- [ ] Keep a single persistent Stockfish 19 process per match instead of spawning per move
- [ ] Switch live infinite analysis (`fao_ana_run_search` in `fao_analysis.c`) to real streaming Stockfish 19 output (`info depth / score / pv`)
- [ ] Switch game-over modal summary (`fao_game.c`) from built-in `depth 2` to Stockfish 19 so counts match Analysis 1:1
- [ ] Calibrate `Brilliant`, `Great`, `Tricky`, and `Miss` thresholds against famous tactical games (e.g. Kasparov vs Topalov 1999)
- [ ] Ignore trivial recaptures for `Great` and raise `Great` Win% gap threshold
- [ ] Support `Tricky` detection under Stockfish MultiPV-2 (`opp_best_win - opp_second_win`)
- [ ] Display full principal variation (PV) line (3-5 moves) in Analysis with click-to-preview
- [ ] Add MultiPV selector (1 / 2 / 3 lines) in Analysis
- [ ] Compute per-side Accuracy % from Win% loss
- [ ] Estimate performance Elo per finished game
- [ ] Add clickable Evaluation Graph under the move list in Analysis
- [ ] Add compact built-in opening book (ECO names + true `Book` detection)
- [ ] Add short rule-based move explanations (`Hangs piece`, `Allows fork`, `Misses mate in N`)
- [ ] Store `time_idx` directly in `fao_game_t` so `New Game` / `Rematch` preserves time control
- [ ] Add proper SAN disambiguation in `fao_move_to_san_simple()` (`Nbd2`, `R1e1`, etc.)
- [ ] Add promotion piece selector for premoves (instead of hardcoding Queen)

---

## Phase 2: Audio & Game Feel (`miniaudio.h`)
- [ ] Add `client/audio/fao_audio.h` and `client/audio/fao_audio.c` wrapping `third_party/miniaudio.h`
- [ ] Support sound packs from `assets/sounds/` (`move`, `capture`, `castle`, `check`, `promote`, `game_start`, `game_end`, `low_time`, `premove`)
- [ ] Apply subtle random pitch variation (`+-3-5%`) on standard moves
- [ ] Add volume sliders (Master / SFX) and quick Mute toggle
- [ ] Create an original FaOChess sound pack
- [ ] Add spring screen shake on checkmate and queen captures
- [ ] Add subtle capture / check / mate visual effects on board squares
- [ ] Add low-time clock warning pulse (`< 10 sec`)
- [ ] Animate rook smoothly alongside king during castling
- [ ] Animate captured piece fade/scale-out
- [ ] Add spring piece animation when stepping `<` / `>` in Analysis

---

## Phase 3: Settings, Themes & Localization (i18n)
- [ ] Build full Settings screen and unlock the menu button
- [ ] Piece set switcher (auto-scan all folders inside `assets/pieces/`)
- [ ] Board color themes (Slate Blue, Walnut, Classic Green, Graphite, High Contrast)
- [ ] Font family switcher using bundled OFL-1.1 TTF fonts (`Inter`, `Roboto`, `Noto Sans`, `JetBrains Mono`, `Oswald`, `Lora`)
- [ ] Sound pack switcher
- [ ] Localization system (`assets/lang/en.lang`, `assets/lang/ru.lang`) with simple `key=value` loader
- [ ] Move all remaining hardcoded UI strings (and clean non-ASCII punctuation in `fao_menu.c`) into language files
- [ ] Persist user preferences in `faochess.cfg`
- [ ] Toggles for animations, coordinates, legal move hints, auto-queen, premoves, sound
- [ ] Stockfish configuration sliders (Threads, Hash MB, Review depth)

---

## Phase 4: Archive, PGN/FEN & Local Utilities
- [ ] Full PGN import/export via clipboard (`sol_window_get_clipboard` / `sol_window_set_clipboard`)
- [ ] FEN import/export for Analysis and custom Bot games
- [ ] Delete / search / filter controls in Match archive
- [ ] Mouse-wheel scrolling for Match archive and move lists
- [ ] Optional local cache for finished review grades (instant reopen without re-analyzing)
- [ ] Takeback / Undo button in bot games
- [ ] Hint button (shows engine best move arrow in bot games)
- [ ] Bot vs Bot spectator mode (e.g. `600` vs `4000` or `2500` vs `2500`)
- [ ] Save and resume unfinished local game on exit

---

## Phase 5: Graphics, `svg.c` & SolsticeSFG Improvements
- [ ] Support `<style>` CSS class rules in `client/svg/svg.c`
- [ ] Support proper `objectBoundingBox` gradients, `spreadMethod`, and `stroke-dasharray` in `client/svg/svg.c`
- [ ] Avoid per-frame full texture cache reset in `sol_gpu_gl.c` for static atlases (better battery on Android/Linux)
- [ ] Add `SOL_BLEND_ADD` / `MULTIPLY` parity across D3D11, WGL, and Metal backends
- [ ] Add draggable scrollbar widget for long move lists (100+ moves)
- [ ] Re-rasterize piece atlas dynamically for high-DPI / 4K window scales
- [ ] Add in-app "About & Licenses" dialog listing GPL-3.0, SolsticeSFG, Stockfish, fonts, and asset credits

---

## Phase 6: Networking, Friends & Custom Elo (`server/`)
- [ ] Shared wire protocol in `core/fao_proto.h` / `core/fao_proto.c` (`HELLO`, `CREATE_ROOM`, `JOIN_ROOM`, `MOVE`, `RESIGN`, `OFFER_DRAW`, `CLOCK_SYNC`, `GAME_OVER`, `ELO_UPDATE`)
- [ ] Authoritative C server (`server/`, or separate private repo if closing anti-cheat heuristics)
  - [ ] Server-side legal move validation using shared `core/fao_board.c`
  - [ ] Authoritative server clocks
  - [ ] Room codes for Play with Friends
  - [ ] Custom Elo rating system (`core/fao_elo.h` / `core/fao_elo.c`) with per-time-control ratings and K-factor
  - [ ] SQLite persistence for accounts, ratings, and game history
  - [ ] Simple Elo-based matchmaking queue for Online Match
  - [ ] Spectator mode
  - [ ] Reconnect support on temporary disconnect
  - [ ] TLS termination (Caddy / Nginx / Cloudflare Tunnel or native TLS)
- [ ] Unlock `Play with friends` and `Online match` cards in main menu
- [ ] Add local Hotseat mode (2 players on one device, offline)
- [ ] Player profile view (username, custom Elo history graph, W/D/L stats)

---

## Phase 7: Android NDK Port
- [ ] Configure Gradle + CMake build for `arm64-v8a` with `sol_backend_android.c` and `sol_gpu_egl.c`
- [ ] Package `stockfish-android-arm64-universal` as `jniLibs/arm64-v8a/libstockfish.so`
- [ ] Load/extract `assets/` (fonts, pieces, icons, sounds, lang) via `AAssetManager`
- [ ] Responsive portrait layout (opponent bar top, full-width board center, player bar + actions bottom)
- [ ] Fix multi-touch pointer ID handling in `sol_backend_android.c`
- [ ] Haptic feedback (vibration) on moves, captures, checks, and checkmate
- [ ] Clean suspend/resume handling (preserve clocks/network state, recreate EGL surface)
- [ ] Screen wake lock during active matches
- [ ] Soft keyboard integration for room codes, usernames, and FEN input

---

## Phase 8: Extra Modes & Release Automation
- [ ] Personal Puzzles mode generated automatically from your own `Blunder` / `Miss` positions in `faochess_archive.txt`
- [ ] Opening trainer against Stockfish
- [ ] Endgame trainer (K+Q vs K, K+R vs K, pawn opposition)
- [ ] Chess960 (Fischer Random) support in `core/fao_board.c`
- [ ] Fun custom variants (Crazyhouse, Three-Check, Fog of War)
- [ ] GitHub Actions CI for tagged releases (Windows, Linux, macOS, Android APK)
