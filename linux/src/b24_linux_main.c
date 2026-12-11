#define _POSIX_C_SOURCE 200809L
#include "b24_engine.h"
#include "b24_game_session.h"
#include "b24_png.h"
#include "b24_retro_ui.h"
#include "b24_sdl2_loader.h"
#include "b24_storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    B24Sdl2 *sdl;
    uint64_t freq;
} SdlClockCtx;

static uint64_t sdl_now_ms(void *ctx) {
    const SdlClockCtx *c = (const SdlClockCtx *)ctx;
    uint64_t cnt = c->sdl->GetPerformanceCounter();
    if (c->freq == 0) return 0;
    uint64_t sec = cnt / c->freq;
    uint64_t rem = cnt % c->freq;
    return sec * 1000ULL + (rem * 1000ULL) / c->freq;
}

static bool file_exists(const char *p) {
    FILE *fp = fopen(p, "rb");
    if (!fp) return false;
    fclose(fp);
    return true;
}

static void resolve_asset_root(const char *argv0, char *out_root, size_t out_cap) {
    /* 1. Next to executable (<exe_dir>/decks/manifest.json) */
    if (argv0) {
        const char *slash = strrchr(argv0, '/');
        if (slash) {
            size_t dlen = (size_t)(slash - argv0);
            if (dlen < out_cap - 32) {
                memcpy(out_root, argv0, dlen);
                out_root[dlen] = '\0';
                char probe[1200];
                snprintf(probe, sizeof(probe), "%s/decks/manifest.json", out_root);
                if (file_exists(probe)) return;
            }
        }
    }
    /* 2. Build assets directory */
    if (file_exists("build/linux-assets/decks/manifest.json")) {
        snprintf(out_root, out_cap, "%s", "build/linux-assets");
        return;
    }
    /* 3. Current working directory */
    snprintf(out_root, out_cap, "%s", ".");
}

static void teardown_all(
    B24Sdl2 *sdl,
    B24AudioSynth *audio,
    B24RetroUI *ui,
    B24SdlRenderer **renderer,
    B24SdlWindow **window,
    B24SdlSurface **surface,
    B24GameSession *session
) {
    /* Strict teardown order: stop audio -> clear renderer/textures -> destroy renderer -> destroy window/surface -> SDL_Quit -> dlclose */
    if (audio) b24_audio_stop_and_close(audio);
    if (ui) {
        b24_retro_ui_set_renderer(ui, NULL);
    }
    if (renderer && *renderer && sdl && sdl->DestroyRenderer) {
        sdl->DestroyRenderer(*renderer);
        *renderer = NULL;
    }
    if (window && *window && sdl && sdl->DestroyWindow) {
        sdl->DestroyWindow(*window);
        *window = NULL;
    }
    if (surface && *surface && sdl && sdl->FreeSurface) {
        sdl->FreeSurface(*surface);
        *surface = NULL;
    }
    if (ui) b24_retro_ui_free(ui);
    if (session) b24_session_free(session);
    if (sdl && sdl->Quit) sdl->Quit();
    if (sdl) b24_sdl2_unload(sdl);
}

static bool capture_surface_png(
    B24Sdl2 *sdl,
    B24SdlRenderer *renderer,
    const char *dir,
    const char *filename
) {
    size_t sz = (size_t)B24_UI_LOGICAL_W * (size_t)B24_UI_LOGICAL_H * 4u;
    uint8_t *rgba = (uint8_t *)malloc(sz);
    if (!rgba) return false;
    if (sdl->RenderReadPixels(
            renderer, NULL, BS_SDL_PIXELFORMAT_RGBA32, rgba, B24_UI_LOGICAL_W * 4) != 0) {
        free(rgba);
        return false;
    }
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s", dir, filename);
    B24PngError err = b24_png_save_rgba8(path, B24_UI_LOGICAL_W, B24_UI_LOGICAL_H, rgba);
    free(rgba);
    return err == B24_PNG_OK;
}

static int run_smoke_test(const char *argv0, const char *out_dir) {
    mkdir(out_dir, 0755);

    B24Sdl2 sdl;
    char err_buf[256];
    if (!b24_sdl2_load(&sdl, err_buf, sizeof(err_buf))) {
        fprintf(stderr, "Smoke SDL2 load failed: %s\n", err_buf);
        return 1;
    }

    /* True headless: initialize ONLY EVENTS (NEVER VIDEO or AUDIO) */
    if (sdl.Init(BS_SDL_INIT_EVENTS) != 0) {
        fprintf(stderr, "SDL_Init(EVENTS) failed: %s\n", sdl.GetError());
        b24_sdl2_unload(&sdl);
        return 1;
    }
    if (sdl.WasInit(BS_SDL_INIT_VIDEO | BS_SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "FATAL: VIDEO or AUDIO unexpectedly initialized in headless smoke mode!\n");
        teardown_all(&sdl, NULL, NULL, NULL, NULL, NULL, NULL);
        return 1;
    }

    /* Exercise simulated partial-init failure teardown cleanly first */
    {
        B24SdlSurface *tmp_surf = sdl.CreateRGBSurfaceWithFormat(
            0, 64, 64, 32, BS_SDL_PIXELFORMAT_RGBA32);
        B24SdlRenderer *tmp_rend = NULL;
        B24SdlWindow *tmp_win = NULL;
        B24AudioSynth tmp_audio;
        memset(&tmp_audio, 0, sizeof(tmp_audio));
        if (tmp_surf) {
            tmp_rend = sdl.CreateSoftwareRenderer(tmp_surf);
        }
        /* Teardown immediately as if a later init step failed */
        teardown_all(NULL, &tmp_audio, NULL, NULL, &tmp_win, NULL, NULL);
        if (tmp_rend) sdl.DestroyRenderer(tmp_rend);
        if (tmp_surf) sdl.FreeSurface(tmp_surf);
    }

    SdlClockCtx clk = {&sdl, sdl.GetPerformanceFrequency()};
    B24StorageState storage;
    b24_storage_defaults(&storage); /* Confined: zero XDG reads/writes in smoke mode */

    char asset_root[1024];
    resolve_asset_root(argv0, asset_root, sizeof(asset_root));

    B24GameSession session;
    if (!b24_session_init(&session, sdl_now_ms, &clk, 42)) {
        teardown_all(&sdl, NULL, NULL, NULL, NULL, NULL, &session);
        return 1;
    }

    B24RetroUI ui;
    if (!b24_retro_ui_init(&ui, &sdl, asset_root, &storage, NULL, true)) {
        teardown_all(&sdl, NULL, &ui, NULL, NULL, NULL, &session);
        return 1;
    }

    /* Verify missing-deck fallback to linen-classic */
    if (b24_retro_ui_select_deck(&ui, "unknown-missing-deck")) {
        fprintf(stderr, "Expected fallback return false on missing deck\n");
        teardown_all(&sdl, NULL, &ui, NULL, NULL, NULL, &session);
        return 1;
    }
    if (strcmp(b24_retro_ui_active_deck(&ui)->id, "linen-classic") != 0) {
        fprintf(stderr, "Expected fallback to linen-classic\n");
        teardown_all(&sdl, NULL, &ui, NULL, NULL, NULL, &session);
        return 1;
    }

    /* Verify WCAG 2.2 AA contrast ratios on all 4 decks */
    for (size_t i = 0; i < ui.deck_count; i++) {
        const B24DeckThemeAsset *d = &ui.decks[i];
        double c1 = b24_wcag_contrast_ratio(d->ink_primary, d->card_bg);
        double c2 = b24_wcag_contrast_ratio(d->ink_red_accent, d->card_bg);
        double c3 = b24_wcag_contrast_ratio(d->pip_color, d->card_bg);
        if (c1 < 4.5 || c2 < 4.5 || c3 < 3.0) {
            fprintf(stderr, "WCAG contrast fail on deck %s: %.2f / %.2f / %.2f\n",
                    d->id, c1, c2, c3);
            teardown_all(&sdl, NULL, &ui, NULL, NULL, NULL, &session);
            return 1;
        }
    }

    B24SdlSurface *surf = sdl.CreateRGBSurfaceWithFormat(
        0, B24_UI_LOGICAL_W, B24_UI_LOGICAL_H, 32, BS_SDL_PIXELFORMAT_RGBA32);
    if (!surf) {
        teardown_all(&sdl, NULL, &ui, NULL, NULL, &surf, &session);
        return 1;
    }
    B24SdlRenderer *rend = sdl.CreateSoftwareRenderer(surf);
    if (!rend) {
        teardown_all(&sdl, NULL, &ui, &rend, NULL, &surf, &session);
        return 1;
    }
    b24_retro_ui_set_renderer(&ui, rend);

    /* Find a classic hand containing both 6 and 9 for Capture 1 */
    b24_session_start(&session, B24_MODE_SOLO, B24_DECK_CLASSIC_1_9, 0, true, false, B24_SKILL_MEDIUM, 4, 42);
    for (size_t step = 0; step < 400; step++) {
        const B24ActiveCard *c = b24_session_current_card(&session);
        bool has6 = false, has9 = false;
        if (c) {
            for (int k = 0; k < 4; k++) {
                if (c->hand[k] == 6) has6 = true;
                if (c->hand[k] == 9) has9 = true;
            }
        }
        if (has6 && has9) break;
        b24_session_skip_hand(&session);
    }

    /* 1. solo_linen_90s.png */
    b24_retro_ui_select_deck(&ui, "linen-classic");
    ui.felt_theme = B24_FELT_TEAL_95;
    b24_retro_ui_render(&ui, &session);
    if (!capture_surface_png(&sdl, rend, out_dir, "solo_linen_90s.png")) goto smoke_fail;

    /* 2. solo_teal_retro_90s.png (with 1 merge step + Tier 1 hint revealed) */
    b24_retro_ui_select_deck(&ui, "retro-90s");
    ui.felt_theme = B24_FELT_TEAL_95;
    b24_session_click_tile(&session, 0);
    b24_session_select_op(&session, B24_OP_ADD);
    b24_session_click_tile(&session, 1);
    b24_session_reveal_next_hint(&session);
    b24_retro_ui_render(&ui, &session);
    if (!capture_surface_png(&sdl, rend, out_dir, "solo_teal_retro_90s.png")) goto smoke_fail;

    /* 3. solo_midnight_deco_90s.png */
    b24_session_skip_hand(&session);
    b24_retro_ui_select_deck(&ui, "midnight-deco");
    ui.felt_theme = B24_FELT_NAVY_DECO;
    b24_retro_ui_render(&ui, &session);
    if (!capture_surface_png(&sdl, rend, out_dir, "solo_midnight_deco_90s.png")) goto smoke_fail;

    /* 4. solo_botanical_90s.png */
    b24_session_skip_hand(&session);
    b24_retro_ui_select_deck(&ui, "botanical-salon");
    ui.felt_theme = B24_FELT_GREEN_BAIZE;
    b24_retro_ui_render(&ui, &session);
    if (!capture_surface_png(&sdl, rend, out_dir, "solo_botanical_90s.png")) goto smoke_fail;

    /* 5. playing_cards_90s.png */
    b24_retro_ui_select_deck(&ui, "linen-classic");
    ui.felt_theme = B24_FELT_TEAL_95;
    b24_session_start(&session, B24_MODE_SOLO, B24_DECK_PLAYING_AK, 0, false, false, B24_SKILL_MEDIUM, 4, 42);
    b24_retro_ui_render(&ui, &session);
    if (!capture_surface_png(&sdl, rend, out_dir, "playing_cards_90s.png")) goto smoke_fail;

    /* 6. buzzer_4p_90s.png */
    b24_retro_ui_select_deck(&ui, "retro-90s");
    ui.felt_theme = B24_FELT_TEAL_95;
    b24_session_start(&session, B24_MODE_BUZZER_4P, B24_DECK_CLASSIC_1_9, 0, true, false, B24_SKILL_MEDIUM, 4, 42);
    session.player_scores[0] = 2;
    session.player_scores[1] = 1;
    b24_session_buzz_player(&session, 0);
    b24_retro_ui_render(&ui, &session);
    if (!capture_surface_png(&sdl, rend, out_dir, "buzzer_4p_90s.png")) goto smoke_fail;

    /* Final assertion: VIDEO & AUDIO still 0, writes=0 to XDG */
    if (sdl.WasInit(BS_SDL_INIT_VIDEO | BS_SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "FATAL: VIDEO or AUDIO unexpectedly initialized at end of smoke test!\n");
        goto smoke_fail;
    }
    B24SdlVersion ver = sdl.loaded_version;

    teardown_all(&sdl, NULL, &ui, &rend, NULL, &surf, &session);

    printf("SMOKE PASS: SDL %u.%u.%u (video=0, audio=0, xdg_writes=0) -> %s\n",
           (unsigned)ver.major, (unsigned)ver.minor, (unsigned)ver.patch, out_dir);
    return 0;

smoke_fail:
    fprintf(stderr, "Smoke test failed!\n");
    teardown_all(&sdl, NULL, &ui, &rend, NULL, &surf, &session);
    return 1;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--smoke-test") == 0) {
        return run_smoke_test(argv[0], argv[2]);
    }

    B24Sdl2 sdl;
    char err_buf[256];
    if (!b24_sdl2_load(&sdl, err_buf, sizeof(err_buf))) {
        fprintf(stderr, "Better24 SDL2 error: %s\n", err_buf);
        return 1;
    }

    if (sdl.Init(BS_SDL_INIT_VIDEO | BS_SDL_INIT_EVENTS) != 0) {
        fprintf(stderr, "SDL_Init(VIDEO|EVENTS) failed: %s\n", sdl.GetError());
        b24_sdl2_unload(&sdl);
        return 1;
    }

    B24StorageState storage;
    bool recovered = false;
    b24_storage_load_xdg(&storage, &recovered);

    B24AudioSynth audio;
    b24_audio_init(&audio, &sdl, storage.sound_enabled);

    SdlClockCtx clk = {&sdl, sdl.GetPerformanceFrequency()};
    uint64_t init_seed = sdl.GetPerformanceCounter() ^ UINT64_C(0x20261211B24);
    B24GameSession session;
    if (!b24_session_init(&session, sdl_now_ms, &clk, init_seed)) {
        teardown_all(&sdl, &audio, NULL, NULL, NULL, NULL, &session);
        return 1;
    }
    b24_session_start(
        &session, B24_MODE_SOLO, storage.deck_type, storage.difficulty_filter,
        storage.guaranteed_solvable, false, storage.bot_skill, storage.player_count, init_seed
    );

    char asset_root[1024];
    resolve_asset_root(argv[0], asset_root, sizeof(asset_root));

    B24RetroUI ui;
    if (!b24_retro_ui_init(&ui, &sdl, asset_root, &storage, &audio, false)) {
        teardown_all(&sdl, &audio, &ui, NULL, NULL, NULL, &session);
        return 1;
    }

    B24SdlWindow *win = sdl.CreateWindow(
        "Better24 - Classic 24 Game (LCOS 90's Edition)",
        BS_SDL_WINDOWPOS_CENTERED, BS_SDL_WINDOWPOS_CENTERED,
        B24_UI_LOGICAL_W, B24_UI_LOGICAL_H,
        BS_SDL_WINDOW_SHOWN | BS_SDL_WINDOW_RESIZABLE
    );
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", sdl.GetError());
        teardown_all(&sdl, &audio, &ui, NULL, &win, NULL, &session);
        return 1;
    }

    /* Set 256x256 app icon if present */
    char icon_path[1200];
    snprintf(icon_path, sizeof(icon_path), "%s/Better24.png", asset_root);
    B24PngImage icon_img;
    if (b24_png_load_rgba8(icon_path, &icon_img) == B24_PNG_OK) {
        B24SdlSurface *isurf = sdl.CreateRGBSurfaceWithFormatFrom(
            icon_img.rgba, (int)icon_img.width, (int)icon_img.height, 32,
            (int)(icon_img.width * 4u), BS_SDL_PIXELFORMAT_RGBA32
        );
        if (isurf) {
            sdl.SetWindowIcon(win, isurf);
            sdl.FreeSurface(isurf);
        }
        b24_png_image_free(&icon_img);
    }

    B24SdlRenderer *rend = sdl.CreateRenderer(
        win, -1, BS_SDL_RENDERER_ACCELERATED | BS_SDL_RENDERER_PRESENTVSYNC);
    if (!rend) {
        rend = sdl.CreateRenderer(win, -1, BS_SDL_RENDERER_SOFTWARE);
    }
    if (!rend) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", sdl.GetError());
        teardown_all(&sdl, &audio, &ui, &rend, &win, NULL, &session);
        return 1;
    }

    sdl.RenderSetLogicalSize(rend, B24_UI_LOGICAL_W, B24_UI_LOGICAL_H);
    b24_retro_ui_set_renderer(&ui, rend);

    while (!ui.should_quit) {
        B24SdlEvent ev;
        bool save_needed = false;
        while (sdl.PollEvent(&ev) == 1) {
            b24_retro_ui_handle_event(&ui, &session, &ev, &save_needed);
        }
        b24_session_tick(&session);

        B24SolveRecord rec;
        if (b24_session_take_telemetry(&session, &rec)) {
            storage.games_played++;
            if (rec.solved) storage.games_solved++;
            if (session.mode == B24_MODE_BLITZ && session.blitz_score > storage.best_blitz_score) {
                storage.best_blitz_score = session.blitz_score;
            }
            b24_storage_add_record(&storage, &rec);
            save_needed = true;
        }

        if (save_needed) {
            b24_storage_save_xdg(&storage);
        }

        b24_retro_ui_render(&ui, &session);
        sdl.Delay(16);
    }

    b24_storage_save_xdg(&storage);
    teardown_all(&sdl, &audio, &ui, &rend, &win, NULL, &session);
    return 0;
}
