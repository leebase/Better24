#ifndef B24_RETRO_UI_H
#define B24_RETRO_UI_H

#include "b24_game_session.h"
#include "b24_png.h"
#include "b24_sdl2_loader.h"
#include "b24_storage.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define B24_UI_LOGICAL_W 960
#define B24_UI_LOGICAL_H 680
#define B24_MAX_DECK_THEMES 4

typedef struct {
    char id[32];
    char name[48];
    char tagline[96];
    bool dark_surface;

    B24SdlColor card_bg;
    B24SdlColor card_border;
    B24SdlColor ink_primary;
    B24SdlColor ink_red_accent;
    B24SdlColor ink_muted;
    B24SdlColor pip_color;
    B24SdlColor tile_bg;
    B24SdlColor tile_selected_bg;
    B24SdlColor tile_derived_bg;

    B24PngImage face_img;
    B24PngImage back_img;
    B24SdlTexture *face_tex;
    B24SdlTexture *back_tex;
    bool loaded_images;
} B24DeckThemeAsset;

typedef enum {
    B24_MODAL_NONE = 0,
    B24_MODAL_DECK = 1,
    B24_MODAL_EXPR = 2,
    B24_MODAL_SEED = 3,
    B24_MODAL_STATS = 4,
    B24_MODAL_ABOUT = 5,
    B24_MODAL_NOTICE = 6
} B24ModalKind;

typedef enum {
    B24_MENU_NONE = -1,
    B24_MENU_GAME = 0,
    B24_MENU_ACTION = 1,
    B24_MENU_DECK = 2,
    B24_MENU_VIEW = 3,
    B24_MENU_HELP = 4
} B24MenuKind;

typedef enum {
    B24_SFX_CLICK = 0,
    B24_SFX_MERGE = 1,
    B24_SFX_SOLVE = 2,
    B24_SFX_ERROR = 3,
    B24_SFX_BUZZ = 4
} B24SfxKind;

typedef struct {
    B24Sdl2 *sdl;
    B24SdlAudioDeviceID dev;
    bool available;
    bool enabled;
    uint32_t sample_pos;
    uint32_t sample_len;
    float freq_hz;
    float freq_hz2;
} B24AudioSynth;

typedef struct {
    B24Sdl2 *sdl;
    B24SdlRenderer *renderer;
    B24SdlTexture *glyph_tex; /* 103 glyphs packed vertically or horizontally (8*103 x 16) */

    B24DeckThemeAsset decks[B24_MAX_DECK_THEMES];
    size_t deck_count;
    size_t active_deck_idx;

    B24FeltTheme felt_theme;
    B24MenuKind open_menu;
    B24ModalKind open_modal;

    /* Modal input buffers */
    char expr_input[132];
    size_t expr_len;
    char seed_input[32];
    size_t seed_len;
    int32_t stats_scroll;

    /* Deck/Mode modal temporary selections or instant apply */
    bool should_quit;
    bool smoke_mode;
    B24AudioSynth *audio;
    B24StorageState *storage;
} B24RetroUI;

bool b24_retro_ui_init(
    B24RetroUI *ui,
    B24Sdl2 *sdl,
    const char *asset_root,
    B24StorageState *storage,
    B24AudioSynth *audio,
    bool smoke_mode
);
void b24_retro_ui_free(B24RetroUI *ui);

void b24_retro_ui_set_renderer(B24RetroUI *ui, B24SdlRenderer *renderer);
bool b24_retro_ui_select_deck(B24RetroUI *ui, const char *deck_id);
const B24DeckThemeAsset *b24_retro_ui_active_deck(const B24RetroUI *ui);

void b24_retro_ui_render(B24RetroUI *ui, const B24GameSession *session);
void b24_retro_ui_handle_event(
    B24RetroUI *ui,
    B24GameSession *session,
    const B24SdlEvent *ev,
    bool *out_save_needed
);

/* Audio helpers */
void b24_audio_init(B24AudioSynth *audio, B24Sdl2 *sdl, bool enabled);
void b24_audio_play(B24AudioSynth *audio, B24SfxKind kind);
void b24_audio_stop_and_close(B24AudioSynth *audio);

/* Contrast verification helper (WCAG 2.2 AA relative luminance ratio) */
double b24_wcag_contrast_ratio(B24SdlColor a, B24SdlColor b);

#ifdef __cplusplus
}
#endif

#endif /* B24_RETRO_UI_H */
