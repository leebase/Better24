#include "b24_retro_ui.h"
#include "b24_font8x16.h"

#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Color & WCAG 2.2 AA Contrast Helpers
 * ------------------------------------------------------------------------- */

static bool parse_hex_color(const char *hex, B24SdlColor *out) {
    if (!hex) return false;
    if (hex[0] == '#') hex++;
    if (strlen(hex) != 6) return false;
    unsigned int r = 0, g = 0, b = 0;
    if (sscanf(hex, "%02x%02x%02x", &r, &g, &b) != 3) return false;
    out->r = (uint8_t)r;
    out->g = (uint8_t)g;
    out->b = (uint8_t)b;
    out->a = 255u;
    return true;
}

static double srgb_lin(uint8_t c) {
    double s = (double)c / 255.0;
    return (s <= 0.04045) ? (s / 12.92) : pow((s + 0.055) / 1.055, 2.4);
}

double b24_wcag_contrast_ratio(B24SdlColor a, B24SdlColor b) {
    double la = 0.2126 * srgb_lin(a.r) + 0.7152 * srgb_lin(a.g) + 0.0722 * srgb_lin(a.b);
    double lb = 0.2126 * srgb_lin(b.r) + 0.7152 * srgb_lin(b.g) + 0.0722 * srgb_lin(b.b);
    double hi = la >= lb ? la : lb;
    double lo = la >= lb ? lb : la;
    return (hi + 0.05) / (lo + 0.05);
}

static B24SdlColor felt_color(B24FeltTheme ft) {
    switch (ft) {
        case B24_FELT_TEAL_95:     return (B24SdlColor){0x00, 0x80, 0x80, 0xFF};
        case B24_FELT_GREEN_BAIZE: return (B24SdlColor){0x16, 0x4A, 0x37, 0xFF};
        case B24_FELT_NAVY_DECO:   return (B24SdlColor){0x0B, 0x11, 0x20, 0xFF};
        case B24_FELT_SLATE_90S:   return (B24SdlColor){0x2C, 0x3E, 0x50, 0xFF};
    }
    return (B24SdlColor){0x00, 0x80, 0x80, 0xFF};
}

static const B24SdlColor COL_CHROME       = {0xC0, 0xC0, 0xC0, 0xFF};
static const B24SdlColor COL_CHROME_LIGHT = {0xFF, 0xFF, 0xFF, 0xFF};
static const B24SdlColor COL_CHROME_SHAD  = {0x80, 0x80, 0x80, 0xFF};
static const B24SdlColor COL_NAVY         = {0x00, 0x00, 0x80, 0xFF};
static const B24SdlColor COL_NAVY_TEXT    = {0xFF, 0xFF, 0xFF, 0xFF};
static const B24SdlColor COL_BLACK        = {0x00, 0x00, 0x00, 0xFF};
static const B24SdlColor COL_PAPER        = {0xFC, 0xFA, 0xF2, 0xFF};
static const B24SdlColor COL_GREEN_OK     = {0x00, 0x70, 0x20, 0xFF};
static const B24SdlColor COL_RED_WARN     = {0xB8, 0x1D, 0x24, 0xFF};

/* -------------------------------------------------------------------------
 * Audio Synth (SDL2 Callback, Silent Fallback)
 * ------------------------------------------------------------------------- */

static void audio_callback(void *userdata, uint8_t *stream, int len) {
    B24AudioSynth *a = (B24AudioSynth *)userdata;
    int16_t *out = (int16_t *)stream;
    int count = len / (int)sizeof(int16_t);
    if (!a || !a->enabled || a->sample_pos >= a->sample_len) {
        memset(stream, 0, (size_t)len);
        return;
    }
    for (int i = 0; i < count; i++) {
        if (a->sample_pos >= a->sample_len) {
            out[i] = 0;
            continue;
        }
        float t = (float)a->sample_pos / 22050.0f;
        float freq = (a->sample_pos < a->sample_len / 2u) ? a->freq_hz : a->freq_hz2;
        float env = 1.0f - ((float)a->sample_pos / (float)a->sample_len);
        float phase = fmodf(t * freq, 1.0f);
        float sq = (phase < 0.5f) ? 1.0f : -1.0f;
        out[i] = (int16_t)(sq * env * 2800.0f);
        a->sample_pos++;
    }
}

void b24_audio_init(B24AudioSynth *audio, B24Sdl2 *sdl, bool enabled) {
    if (!audio) return;
    memset(audio, 0, sizeof(*audio));
    audio->sdl = sdl;
    audio->enabled = enabled;
    if (!sdl || !sdl->InitSubSystem || !sdl->OpenAudioDevice) return;

    if (sdl->InitSubSystem(BS_SDL_INIT_AUDIO) != 0) {
        audio->available = false;
        return;
    }
    B24SdlAudioSpec want, have;
    memset(&want, 0, sizeof(want));
    memset(&have, 0, sizeof(have));
    want.freq = 22050;
    want.format = BS_SDL_AUDIO_S16LSB;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;
    want.userdata = audio;

    B24SdlAudioDeviceID dev = sdl->OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (dev == 0) {
        sdl->QuitSubSystem(BS_SDL_INIT_AUDIO);
        audio->available = false;
        return;
    }
    audio->dev = dev;
    audio->available = true;
    sdl->PauseAudioDevice(dev, 0);
}

void b24_audio_play(B24AudioSynth *audio, B24SfxKind kind) {
    if (!audio || !audio->available || !audio->enabled || !audio->sdl) return;
    audio->sdl->LockAudioDevice(audio->dev);
    audio->sample_pos = 0;
    switch (kind) {
        case B24_SFX_CLICK:
            audio->freq_hz = 660.0f; audio->freq_hz2 = 660.0f; audio->sample_len = 800; break;
        case B24_SFX_MERGE:
            audio->freq_hz = 523.25f; audio->freq_hz2 = 783.99f; audio->sample_len = 2000; break;
        case B24_SFX_SOLVE:
            audio->freq_hz = 523.25f; audio->freq_hz2 = 1046.50f; audio->sample_len = 5500; break;
        case B24_SFX_ERROR:
            audio->freq_hz = 220.0f; audio->freq_hz2 = 165.0f; audio->sample_len = 3000; break;
        case B24_SFX_BUZZ:
            audio->freq_hz = 880.0f; audio->freq_hz2 = 1174.66f; audio->sample_len = 2500; break;
    }
    audio->sdl->UnlockAudioDevice(audio->dev);
}

void b24_audio_stop_and_close(B24AudioSynth *audio) {
    if (!audio || !audio->sdl) return;
    if (audio->available && audio->dev != 0) {
        audio->sdl->LockAudioDevice(audio->dev);
        audio->sample_pos = audio->sample_len;
        audio->sdl->UnlockAudioDevice(audio->dev);
        audio->sdl->PauseAudioDevice(audio->dev, 1);
        audio->sdl->CloseAudioDevice(audio->dev);
        audio->dev = 0;
        audio->available = false;
        if (audio->sdl->WasInit(BS_SDL_INIT_AUDIO) & BS_SDL_INIT_AUDIO) {
            audio->sdl->QuitSubSystem(BS_SDL_INIT_AUDIO);
        }
    }
}

/* -------------------------------------------------------------------------
 * Deck Theme Defaults & Manifest Loading
 * ------------------------------------------------------------------------- */

static void populate_builtin_deck_defaults(B24RetroUI *ui) {
    ui->deck_count = 4;

    /* 0: linen-classic */
    B24DeckThemeAsset *d0 = &ui->decks[0];
    snprintf(d0->id, sizeof(d0->id), "linen-classic");
    snprintf(d0->name, sizeof(d0->name), "Classic Linen");
    snprintf(d0->tagline, sizeof(d0->tagline), "Warm cotton linen with antique brass filigree");
    d0->dark_surface = false;
    parse_hex_color("#F6F1E3", &d0->card_bg);
    parse_hex_color("#B89A5B", &d0->card_border);
    parse_hex_color("#1A2538", &d0->ink_primary);
    parse_hex_color("#B81D24", &d0->ink_red_accent);
    parse_hex_color("#5B6472", &d0->ink_muted);
    parse_hex_color("#8A6826", &d0->pip_color);
    parse_hex_color("#FAF6EB", &d0->tile_bg);
    parse_hex_color("#EFE3C2", &d0->tile_selected_bg);
    parse_hex_color("#E3ECF7", &d0->tile_derived_bg);

    /* 1: midnight-deco */
    B24DeckThemeAsset *d1 = &ui->decks[1];
    snprintf(d1->id, sizeof(d1->id), "midnight-deco");
    snprintf(d1->name, sizeof(d1->name), "Midnight Art Deco");
    snprintf(d1->tagline, sizeof(d1->tagline), "Obsidian navy matte with 1920s champagne gold");
    d1->dark_surface = true;
    parse_hex_color("#101829", &d1->card_bg);
    parse_hex_color("#D4AF6A", &d1->card_border);
    parse_hex_color("#F5EAD2", &d1->ink_primary);
    parse_hex_color("#FF6B70", &d1->ink_red_accent);
    parse_hex_color("#A7B3C7", &d1->ink_muted);
    parse_hex_color("#E5C178", &d1->pip_color);
    parse_hex_color("#162138", &d1->tile_bg);
    parse_hex_color("#273759", &d1->tile_selected_bg);
    parse_hex_color("#23324D", &d1->tile_derived_bg);

    /* 2: retro-90s */
    B24DeckThemeAsset *d2 = &ui->decks[2];
    snprintf(d2->id, sizeof(d2->id), "retro-90s");
    snprintf(d2->name, sizeof(d2->name), "Retro 90's Desktop");
    snprintf(d2->tagline, sizeof(d2->tagline), "Crisp 1995 beveled frame and desktop teal");
    d2->dark_surface = false;
    parse_hex_color("#FAFAFA", &d2->card_bg);
    parse_hex_color("#000080", &d2->card_border);
    parse_hex_color("#000040", &d2->ink_primary);
    parse_hex_color("#C40018", &d2->ink_red_accent);
    parse_hex_color("#4A5568", &d2->ink_muted);
    parse_hex_color("#006666", &d2->pip_color);
    parse_hex_color("#F4F4F4", &d2->tile_bg);
    parse_hex_color("#D0E6FF", &d2->tile_selected_bg);
    parse_hex_color("#DFF5F5", &d2->tile_derived_bg);

    /* 3: botanical-salon */
    B24DeckThemeAsset *d3 = &ui->decks[3];
    snprintf(d3->id, sizeof(d3->id), "botanical-salon");
    snprintf(d3->name, sizeof(d3->name), "Botanical Salon");
    snprintf(d3->tagline, sizeof(d3->tagline), "Archival cream paper with engraved olive and terracotta");
    d3->dark_surface = false;
    parse_hex_color("#F7F2E7", &d3->card_bg);
    parse_hex_color("#6C8261", &d3->card_border);
    parse_hex_color("#1F3527", &d3->ink_primary);
    parse_hex_color("#B63A2B", &d3->ink_red_accent);
    parse_hex_color("#5C6C5E", &d3->ink_muted);
    parse_hex_color("#A85638", &d3->pip_color);
    parse_hex_color("#FBF8F0", &d3->tile_bg);
    parse_hex_color("#E6EFE0", &d3->tile_selected_bg);
    parse_hex_color("#F3E5DB", &d3->tile_derived_bg);
}

static bool file_exists(const char *p) {
    FILE *fp = fopen(p, "rb");
    if (!fp) return false;
    fclose(fp);
    return true;
}

static void load_deck_pngs(B24RetroUI *ui, const char *asset_root) {
    if (!asset_root) return;
    char mpath[1024];
    snprintf(mpath, sizeof(mpath), "%s/decks/manifest.json", asset_root);
    if (!file_exists(mpath)) return;

    for (size_t i = 0; i < ui->deck_count; i++) {
        B24DeckThemeAsset *d = &ui->decks[i];
        char fpath[1024], bpath[1024];
        snprintf(fpath, sizeof(fpath), "%s/decks/%s/face.png", asset_root, d->id);
        snprintf(bpath, sizeof(bpath), "%s/decks/%s/back.png", asset_root, d->id);
        if (b24_png_load_rgba8(fpath, &d->face_img) == B24_PNG_OK &&
            b24_png_load_rgba8(bpath, &d->back_img) == B24_PNG_OK) {
            d->loaded_images = true;
        } else {
            b24_png_image_free(&d->face_img);
            b24_png_image_free(&d->back_img);
            d->loaded_images = false;
        }
    }
}

bool b24_retro_ui_init(
    B24RetroUI *ui,
    B24Sdl2 *sdl,
    const char *asset_root,
    B24StorageState *storage,
    B24AudioSynth *audio,
    bool smoke_mode
) {
    if (!ui || !sdl || !storage) return false;
    memset(ui, 0, sizeof(*ui));
    ui->sdl = sdl;
    ui->storage = storage;
    ui->audio = audio;
    ui->smoke_mode = smoke_mode;
    ui->open_menu = B24_MENU_NONE;
    ui->open_modal = B24_MODAL_NONE;
    ui->felt_theme = storage->felt_theme;

    populate_builtin_deck_defaults(ui);
    load_deck_pngs(ui, asset_root);
    b24_retro_ui_select_deck(ui, storage->deck_theme);
    return true;
}

void b24_retro_ui_set_renderer(B24RetroUI *ui, B24SdlRenderer *renderer) {
    if (!ui || !ui->sdl) return;
    /* Destroy existing GPU textures BEFORE releasing or swapping renderer */
    if (ui->glyph_tex) {
        ui->sdl->DestroyTexture(ui->glyph_tex);
        ui->glyph_tex = NULL;
    }
    for (size_t i = 0; i < ui->deck_count; i++) {
        if (ui->decks[i].face_tex) {
            ui->sdl->DestroyTexture(ui->decks[i].face_tex);
            ui->decks[i].face_tex = NULL;
        }
        if (ui->decks[i].back_tex) {
            ui->sdl->DestroyTexture(ui->decks[i].back_tex);
            ui->decks[i].back_tex = NULL;
        }
    }

    ui->renderer = renderer;
    if (!renderer) return;

    /* Build crisp 8*103 x 16 RGBA32 bitmap font atlas */
    const int atlas_w = 8 * B24_FONT_GLYPH_COUNT;
    const int atlas_h = 16;
    uint8_t *atlas = (uint8_t *)calloc((size_t)atlas_w * (size_t)atlas_h * 4u, 1);
    if (atlas) {
        for (int g = 0; g < B24_FONT_GLYPH_COUNT; g++) {
            for (int y = 0; y < 16; y++) {
                uint8_t bits = B24_FONT8X16[g][y];
                for (int x = 0; x < 8; x++) {
                    if (bits & (1u << (7 - x))) {
                        size_t off = ((size_t)y * (size_t)atlas_w + (size_t)(g * 8 + x)) * 4u;
                        atlas[off + 0] = 255;
                        atlas[off + 1] = 255;
                        atlas[off + 2] = 255;
                        atlas[off + 3] = 255;
                    }
                }
            }
        }
        ui->glyph_tex = ui->sdl->CreateTexture(
            renderer, BS_SDL_PIXELFORMAT_RGBA32, BS_SDL_TEXTUREACCESS_STATIC, atlas_w, atlas_h
        );
        if (ui->glyph_tex) {
            ui->sdl->UpdateTexture(ui->glyph_tex, NULL, atlas, atlas_w * 4);
            ui->sdl->SetTextureBlendMode(ui->glyph_tex, BS_SDL_BLENDMODE_BLEND);
        }
        free(atlas);
    }

    /* Upload deck PNGs into SDL textures */
    for (size_t i = 0; i < ui->deck_count; i++) {
        B24DeckThemeAsset *d = &ui->decks[i];
        if (!d->loaded_images) continue;
        d->face_tex = ui->sdl->CreateTexture(
            renderer, BS_SDL_PIXELFORMAT_RGBA32, BS_SDL_TEXTUREACCESS_STATIC,
            (int)d->face_img.width, (int)d->face_img.height
        );
        if (d->face_tex) {
            ui->sdl->UpdateTexture(d->face_tex, NULL, d->face_img.rgba, (int)(d->face_img.width * 4u));
        }
        d->back_tex = ui->sdl->CreateTexture(
            renderer, BS_SDL_PIXELFORMAT_RGBA32, BS_SDL_TEXTUREACCESS_STATIC,
            (int)d->back_img.width, (int)d->back_img.height
        );
        if (d->back_tex) {
            ui->sdl->UpdateTexture(d->back_tex, NULL, d->back_img.rgba, (int)(d->back_img.width * 4u));
        }
    }
}

void b24_retro_ui_free(B24RetroUI *ui) {
    if (!ui) return;
    b24_retro_ui_set_renderer(ui, NULL);
    for (size_t i = 0; i < ui->deck_count; i++) {
        b24_png_image_free(&ui->decks[i].face_img);
        b24_png_image_free(&ui->decks[i].back_img);
    }
}

bool b24_retro_ui_select_deck(B24RetroUI *ui, const char *deck_id) {
    if (!ui || ui->deck_count == 0) return false;
    if (deck_id) {
        for (size_t i = 0; i < ui->deck_count; i++) {
            if (strcmp(ui->decks[i].id, deck_id) == 0) {
                /* If images failed to load for non-linen deck, fall back to linen-classic */
                if (!ui->decks[i].loaded_images && i != 0 && ui->decks[0].loaded_images) {
                    ui->active_deck_idx = 0;
                    return false;
                }
                ui->active_deck_idx = i;
                return true;
            }
        }
    }
    /* Missing-deck fallback to linen-classic (index 0) */
    ui->active_deck_idx = 0;
    return false;
}

const B24DeckThemeAsset *b24_retro_ui_active_deck(const B24RetroUI *ui) {
    return &ui->decks[ui->active_deck_idx];
}

/* -------------------------------------------------------------------------
 * Drawing Primitives (3D Chrome, Bitmap Text, Diamond Pips, Cards)
 * ------------------------------------------------------------------------- */

static void set_color(B24Sdl2 *sdl, B24SdlRenderer *r, B24SdlColor c) {
    sdl->SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
}

static void fill_rect(B24Sdl2 *sdl, B24SdlRenderer *r, int x, int y, int w, int h, B24SdlColor c) {
    B24SdlRect rc = {x, y, w, h};
    set_color(sdl, r, c);
    sdl->RenderFillRect(r, &rc);
}

static void draw_rect(B24Sdl2 *sdl, B24SdlRenderer *r, int x, int y, int w, int h, B24SdlColor c) {
    B24SdlRect rc = {x, y, w, h};
    set_color(sdl, r, c);
    sdl->RenderDrawRect(r, &rc);
}

static void draw_bevel_rect(
    B24Sdl2 *sdl,
    B24SdlRenderer *r,
    int x,
    int y,
    int w,
    int h,
    bool raised,
    B24SdlColor fill
) {
    fill_rect(sdl, r, x, y, w, h, fill);
    B24SdlColor tl_outer = raised ? COL_CHROME_LIGHT : COL_CHROME_SHAD;
    B24SdlColor tl_inner = raised ? COL_CHROME : COL_BLACK;
    B24SdlColor br_outer = raised ? COL_BLACK : COL_CHROME_LIGHT;
    B24SdlColor br_inner = raised ? COL_CHROME_SHAD : COL_CHROME;

    set_color(sdl, r, tl_outer);
    sdl->RenderDrawLine(r, x, y, x + w - 2, y);
    sdl->RenderDrawLine(r, x, y, x, y + h - 2);

    set_color(sdl, r, tl_inner);
    sdl->RenderDrawLine(r, x + 1, y + 1, x + w - 3, y + 1);
    sdl->RenderDrawLine(r, x + 1, y + 1, x + 1, y + h - 3);

    set_color(sdl, r, br_outer);
    sdl->RenderDrawLine(r, x, y + h - 1, x + w - 1, y + h - 1);
    sdl->RenderDrawLine(r, x + w - 1, y, x + w - 1, y + h - 1);

    set_color(sdl, r, br_inner);
    sdl->RenderDrawLine(r, x + 1, y + h - 2, x + w - 2, y + h - 2);
    sdl->RenderDrawLine(r, x + w - 2, y + 1, x + w - 2, y + h - 2);
}

static int utf8_text_cols(const char *s) {
    if (!s) return 0;
    int cols = 0;
    while (*s) {
        int adv = 0;
        (void)b24_font_glyph_index_utf8(s, &adv);
        if (adv <= 0) break;
        s += adv;
        cols++;
    }
    return cols;
}

static void draw_text_ex(
    B24RetroUI *ui,
    const char *s,
    int x,
    int y,
    int scale,
    B24SdlColor c,
    bool bold,
    double angle_deg
) {
    if (!s || !ui->glyph_tex) return;
    B24Sdl2 *sdl = ui->sdl;
    sdl->SetTextureColorMod(ui->glyph_tex, c.r, c.g, c.b);
    sdl->SetTextureAlphaMod(ui->glyph_tex, c.a);

    int cw = 8 * scale;
    int ch = 16 * scale;
    if (angle_deg == 0.0) {
        int cx = x;
        while (*s) {
            int adv = 0;
            int gi = b24_font_glyph_index_utf8(s, &adv);
            if (adv <= 0) break;
            s += adv;
            B24SdlRect src = {gi * 8, 0, 8, 16};
            B24SdlRect dst = {cx, y, cw, ch};
            sdl->RenderCopy(ui->renderer, ui->glyph_tex, &src, &dst);
            if (bold) {
                B24SdlRect dst2 = {cx + 1, y, cw, ch};
                sdl->RenderCopy(ui->renderer, ui->glyph_tex, &src, &dst2);
            }
            cx += cw;
        }
        return;
    }

    /* Rotated string around total string bounding center */
    int cols = utf8_text_cols(s);
    int total_w = cols * cw;
    int cx = 0;
    int center_x = x;
    int center_y = y;
    double rad = angle_deg * 3.14159265358979323846 / 180.0;
    double cos_a = cos(rad);
    double sin_a = sin(rad);

    while (*s) {
        int adv = 0;
        int gi = b24_font_glyph_index_utf8(s, &adv);
        if (adv <= 0) break;
        s += adv;
        double local_x = (double)(cx + cw / 2) - (double)total_w / 2.0;
        double local_y = 0.0;
        double rx = local_x * cos_a - local_y * sin_a;
        double ry = local_x * sin_a + local_y * cos_a;

        B24SdlRect src = {gi * 8, 0, 8, 16};
        B24SdlRect dst = {
            (int)llround((double)center_x + rx - (double)cw / 2.0),
            (int)llround((double)center_y + ry - (double)ch / 2.0),
            cw,
            ch
        };
        sdl->RenderCopyEx(ui->renderer, ui->glyph_tex, &src, &dst, angle_deg, NULL, 0);
        if (bold) {
            B24SdlRect dst2 = {dst.x + 1, dst.y, cw, ch};
            sdl->RenderCopyEx(ui->renderer, ui->glyph_tex, &src, &dst2, angle_deg, NULL, 0);
        }
        cx += cw;
    }
}

static void draw_text_centered(
    B24RetroUI *ui,
    const char *s,
    int rx,
    int ry,
    int rw,
    int rh,
    int scale,
    B24SdlColor c,
    bool bold
) {
    int cols = utf8_text_cols(s);
    int tw = cols * 8 * scale;
    int th = 16 * scale;
    draw_text_ex(ui, s, rx + (rw - tw) / 2, ry + (rh - th) / 2, scale, c, bold, 0.0);
}

static void draw_diamond(B24Sdl2 *sdl, B24SdlRenderer *r, int cx, int cy, int rad, B24SdlColor c) {
    set_color(sdl, r, c);
    for (int dy = -rad; dy <= rad; dy++) {
        int half_w = rad - abs(dy);
        sdl->RenderDrawLine(r, cx - half_w, cy + dy, cx + half_w, cy + dy);
    }
}

static void draw_button(
    B24RetroUI *ui,
    int x,
    int y,
    int w,
    int h,
    const char *label,
    bool pressed,
    bool enabled,
    B24SdlColor bg
) {
    draw_bevel_rect(ui->sdl, ui->renderer, x, y, w, h, !pressed, bg);
    B24SdlColor tc = enabled ? COL_BLACK : COL_CHROME_SHAD;
    int off = pressed ? 1 : 0;
    draw_text_centered(ui, label, x + off, y + off, w, h, 1, tc, false);
}

static bool pt_in(int px, int py, int x, int y, int w, int h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}

/* -------------------------------------------------------------------------
 * Layout Coordinates (Deterministic for Render + Hit-Test Parity)
 * ------------------------------------------------------------------------- */

#define MENU_H     24
#define TOOLBAR_H  34
#define STATUS_H   24
#define STAGE_X    18
#define STAGE_Y    (MENU_H + TOOLBAR_H + 14)
#define STAGE_W    452
#define STAGE_H    564
#define CARD_BOX_X (STAGE_X + 46)
#define CARD_BOX_Y (STAGE_Y + 96)
#define CARD_BOX_S 360

#define RIGHT_X    488
#define RIGHT_Y    STAGE_Y
#define RIGHT_W    454

typedef struct {
    int x, y, w, h;
} RectHit;

static RectHit menu_tab_rect(int idx) {
    static const int xs[5] = {6, 58, 124, 178, 232};
    static const int ws[5] = {50, 64, 52, 52, 52};
    return (RectHit){xs[idx], 2, ws[idx], MENU_H - 4};
}

static RectHit toolbar_btn_rect(int idx) {
    static const int xs[8] = {8, 96, 174, 260, 344, 412, 480, 574};
    static const int ws[8] = {82, 72, 80, 78, 62, 62, 88, 108};
    return (RectHit){xs[idx], MENU_H + 5, ws[idx], 24};
}

static RectHit tile_btn_rect(size_t idx, size_t count) {
    int gap = 10;
    int cols = (count <= 2) ? (int)count : 2;
    int w = (RIGHT_W - 24 - (cols - 1) * gap) / cols;
    int h = 64;
    int row = (int)(idx / 2);
    int col = (int)(idx % 2);
    return (RectHit){RIGHT_X + 12 + col * (w + gap), RIGHT_Y + 92 + row * (h + 10), w, h};
}

static RectHit op_btn_rect(int op_idx) {
    int w = 52;
    int gap = 8;
    return (RectHit){RIGHT_X + 12 + op_idx * (w + gap), RIGHT_Y + 242, w, 38};
}

static RectHit act_btn_rect(int act_idx) {
    /* 0:Undo, 1:Reset, 2:Hint, 3:NoSol, 4:TypeExpr, 5:Skip/Next */
    int row = act_idx / 3;
    int col = act_idx % 3;
    int w = 60;
    int gap = 5;
    return (RectHit){RIGHT_X + 252 + col * (w + gap), RIGHT_Y + 236 + row * 24, w, 21};
}

static bool can_advance_next(const B24GameSession *session) {
    if (!session || !session->card_completed) return false;
    if (session->mode == B24_MODE_BLITZ && session->blitz_finished) return false;
    if (session->mode == B24_MODE_BUZZER_4P && session->match_over) return false;
    return true;
}

static RectHit next_well_btn_rect(const B24GameSession *session) {
    int well_h = (session && session->mode == B24_MODE_BUZZER_4P) ? 214 : 262;
    return (RectHit){RIGHT_X + RIGHT_W - 22 - 122, RIGHT_Y + 292 + well_h - 34, 122, 26};
}

static RectHit buzzer_btn_rect(int seat) {
    int w = (RIGHT_W - 24 - 18) / 4;
    return (RectHit){RIGHT_X + 12 + seat * (w + 6), RIGHT_Y + 516, w, 40};
}

/* -------------------------------------------------------------------------
 * Card & Table Rendering
 * ------------------------------------------------------------------------- */

static void draw_underline_rotated(
    B24RetroUI *ui,
    int cx,
    int cy,
    int scale,
    B24SdlColor c,
    double angle_deg
) {
    int uw = 7 * scale;
    int uh = 4;
    double rad = angle_deg * 3.14159265358979323846 / 180.0;
    /* Digit bitmap occupies rows 2..9 out of 16 -> baseline sits at +2*scale below center */
    double local_y = (double)(4 * scale) + 4.0;
    double rx = -local_y * sin(rad);
    double ry = local_y * cos(rad);
    int bx = (int)llround((double)cx + rx);
    int by = (int)llround((double)cy + ry);

    if (angle_deg == 0.0 || angle_deg == 180.0) {
        fill_rect(ui->sdl, ui->renderer, bx - uw / 2, by - uh / 2, uw, uh, c);
    } else {
        fill_rect(ui->sdl, ui->renderer, bx - uh / 2, by - uw / 2, uh, uw, c);
    }
}

static void render_classic_card(
    B24RetroUI *ui,
    const B24ActiveCard *card,
    const B24DeckThemeAsset *deck
) {
    B24Sdl2 *sdl = ui->sdl;
    B24SdlRenderer *r = ui->renderer;

    draw_bevel_rect(sdl, r, CARD_BOX_X - 4, CARD_BOX_Y - 4, CARD_BOX_S + 8, CARD_BOX_S + 8, true, COL_CHROME);
    if (deck->face_tex) {
        B24SdlRect dst = {CARD_BOX_X, CARD_BOX_Y, CARD_BOX_S, CARD_BOX_S};
        sdl->RenderCopy(r, deck->face_tex, NULL, &dst);
    } else {
        fill_rect(sdl, r, CARD_BOX_X, CARD_BOX_Y, CARD_BOX_S, CARD_BOX_S, deck->card_bg);
    }

    /* Subtle high-contrast backing plate preserving NanoBanana 3 outer border */
    int inset = 34;
    int px = CARD_BOX_X + inset;
    int py = CARD_BOX_Y + inset;
    int ps = CARD_BOX_S - inset * 2;
    sdl->SetRenderDrawBlendMode(r, BS_SDL_BLENDMODE_BLEND);
    fill_rect(sdl, r, px, py, ps, ps,
              (B24SdlColor){deck->card_bg.r, deck->card_bg.g, deck->card_bg.b, 236});
    draw_rect(sdl, r, px, py, ps, ps, deck->card_border);
    draw_rect(sdl, r, px + 3, py + 3, ps - 6, ps - 6, deck->card_border);
    sdl->SetRenderDrawBlendMode(r, BS_SDL_BLENDMODE_NONE);

    /* Center difficulty diamond medallion */
    int mid_x = CARD_BOX_X + CARD_BOX_S / 2;
    int mid_y = CARD_BOX_Y + CARD_BOX_S / 2;
    int med_s = 76;
    fill_rect(sdl, r, mid_x - med_s / 2, mid_y - med_s / 2, med_s, med_s, deck->card_bg);
    draw_rect(sdl, r, mid_x - med_s / 2, mid_y - med_s / 2, med_s, med_s, deck->card_border);

    if (card->analysis.has_difficulty_dots) {
        int dots = card->analysis.difficulty_dots;
        int spacing = 18;
        int start_x = mid_x - ((dots - 1) * spacing) / 2;
        for (int i = 0; i < dots; i++) {
            draw_diamond(sdl, r, start_x + i * spacing, mid_y, 7, deck->pip_color);
        }
    } else {
        draw_text_centered(ui, "NO-SOL?", mid_x - 32, mid_y - 8, 64, 16, 1, deck->ink_red_accent, true);
    }

    /* 4 quadrant numerals (0, 90, 180, 270 deg) + red & bottom underline on 6/9 */
    static const int off_x[4] = {0, 102, 0, -102};
    static const int off_y[4] = {-102, 0, 102, 0};
    for (int i = 0; i < 4; i++) {
        const B24ClassicSlot *sl = &card->classic_slots[i];
        char num_str[8];
        snprintf(num_str, sizeof(num_str), "%d", sl->value);
        B24SdlColor col = sl->red_highlight ? deck->ink_red_accent : deck->ink_primary;
        double ang = (double)sl->rotation_deg;
        int qx = mid_x + off_x[i];
        int qy = mid_y + off_y[i];
        if (ang == 0.0) {
            int cols = utf8_text_cols(num_str);
            draw_text_ex(ui, num_str, qx - (cols * 8 * 4) / 2, qy - (16 * 4) / 2, 4, col, true, 0.0);
        } else {
            draw_text_ex(ui, num_str, qx, qy, 4, col, true, ang);
        }
        if (sl->red_highlight) {
            draw_underline_rotated(ui, qx, qy, 4, col, ang);
        }
    }
}

static const char *rank_label(int32_t rank, char buf[8]) {
    switch (rank) {
        case 1:  return "A";
        case 11: return "J";
        case 12: return "Q";
        case 13: return "K";
        default:
            snprintf(buf, 8, "%d", rank);
            return buf;
    }
}

static const char *suit_glyph(B24Suit suit) {
    switch (suit) {
        case B24_SUIT_SPADES:   return "\xE2\x99\xA0";
        case B24_SUIT_HEARTS:   return "\xE2\x99\xA5";
        case B24_SUIT_DIAMONDS: return "\xE2\x99\xA6";
        case B24_SUIT_CLUBS:    return "\xE2\x99\xA3";
    }
    return "\xE2\x99\xA0";
}

static void render_playing_cards(
    B24RetroUI *ui,
    const B24ActiveCard *card,
    const B24DeckThemeAsset *deck
) {
    B24Sdl2 *sdl = ui->sdl;
    B24SdlRenderer *r = ui->renderer;
    int gap = 14;
    int cw = (CARD_BOX_S - gap) / 2;
    int ch = cw;

    for (int i = 0; i < 4; i++) {
        int col = i % 2;
        int row = i / 2;
        int x = CARD_BOX_X + col * (cw + gap);
        int y = CARD_BOX_Y + row * (ch + gap);

        draw_bevel_rect(sdl, r, x - 3, y - 3, cw + 6, ch + 6, true, COL_CHROME);
        if (deck->face_tex) {
            B24SdlRect dst = {x, y, cw, ch};
            sdl->RenderCopy(r, deck->face_tex, NULL, &dst);
        } else {
            fill_rect(sdl, r, x, y, cw, ch, deck->card_bg);
        }

        int inset = 14;
        sdl->SetRenderDrawBlendMode(r, BS_SDL_BLENDMODE_BLEND);
        fill_rect(sdl, r, x + inset, y + inset, cw - inset * 2, ch - inset * 2,
                  (B24SdlColor){deck->card_bg.r, deck->card_bg.g, deck->card_bg.b, 238});
        draw_rect(sdl, r, x + inset, y + inset, cw - inset * 2, ch - inset * 2, deck->card_border);
        sdl->SetRenderDrawBlendMode(r, BS_SDL_BLENDMODE_NONE);

        const B24PlayingCard *pc = &card->playing_cards[i];
        char rbuf[8];
        const char *rl = rank_label(pc->rank, rbuf);
        const char *sg = suit_glyph(pc->suit);
        bool is_red_suit = (pc->suit == B24_SUIT_HEARTS || pc->suit == B24_SUIT_DIAMONDS);
        B24SdlColor ink = is_red_suit ? deck->ink_red_accent : deck->ink_primary;

        /* Corner rank + suit */
        char corner[16];
        snprintf(corner, sizeof(corner), "%s%s", rl, sg);
        draw_text_ex(ui, corner, x + inset + 6, y + inset + 4, 1, ink, true, 0.0);

        /* Center rank + suit emblem */
        int rcols = utf8_text_cols(rl);
        int rx_pos = x + (cw - rcols * 24) / 2;
        int ry_pos = y + ch / 2 - 34;
        draw_text_ex(ui, rl, rx_pos, ry_pos, 3, ink, true, 0.0);
        if (pc->rank == 6 || pc->rank == 9) {
            fill_rect(sdl, r, rx_pos, ry_pos + 46, rcols * 24, 3, ink);
        }
        draw_text_centered(ui, sg, x, y + ch / 2 + 10, cw, 34, 2, ink, false);
    }

    /* Difficulty or No-Solution badge below playing cards */
    int bx = CARD_BOX_X + CARD_BOX_S / 2 - 70;
    int by = CARD_BOX_Y + CARD_BOX_S + 10;
    draw_bevel_rect(sdl, r, bx, by, 140, 26, true, deck->card_bg);
    if (card->analysis.has_difficulty_dots) {
        int dots = card->analysis.difficulty_dots;
        int sx = bx + 70 - ((dots - 1) * 16) / 2;
        for (int i = 0; i < dots; i++) {
            draw_diamond(sdl, r, sx + i * 16, by + 13, 5, deck->pip_color);
        }
    } else {
        draw_text_centered(ui, "NO SOLUTION?", bx, by, 140, 26, 1, deck->ink_red_accent, true);
    }
}

/* -------------------------------------------------------------------------
 * Modals & Dropdown Menus
 * ------------------------------------------------------------------------- */

static void render_modal(B24RetroUI *ui, const B24GameSession *session) {
    if (ui->open_modal == B24_MODAL_NONE) return;
    B24Sdl2 *sdl = ui->sdl;
    B24SdlRenderer *r = ui->renderer;

    sdl->SetRenderDrawBlendMode(r, BS_SDL_BLENDMODE_BLEND);
    fill_rect(sdl, r, 0, 0, B24_UI_LOGICAL_W, B24_UI_LOGICAL_H, (B24SdlColor){0, 0, 0, 110});
    sdl->SetRenderDrawBlendMode(r, BS_SDL_BLENDMODE_NONE);

    int mw = 560, mh = 420;
    int mx = (B24_UI_LOGICAL_W - mw) / 2;
    int my = (B24_UI_LOGICAL_H - mh) / 2;
    draw_bevel_rect(sdl, r, mx, my, mw, mh, true, COL_CHROME);
    fill_rect(sdl, r, mx + 4, my + 4, mw - 8, 24, COL_NAVY);

    const char *title = "Dialog";
    if (ui->open_modal == B24_MODAL_DECK) title = "Select Deck & Felt Theme";
    else if (ui->open_modal == B24_MODAL_EXPR) title = "Type Mathematical Expression (Ctrl+E)";
    else if (ui->open_modal == B24_MODAL_SEED) title = "New Seeded Deal";
    else if (ui->open_modal == B24_MODAL_STATS) title = "Statistics & Empirical Drift (Ctrl+I)";
    else if (ui->open_modal == B24_MODAL_ABOUT) title = "About Better24 (LCOS 90's Edition)";
    else if (ui->open_modal == B24_MODAL_NOTICE) title = "Notice & Keyboard Reference";

    draw_text_ex(ui, title, mx + 10, my + 8, 1, COL_NAVY_TEXT, true, 0.0);
    draw_button(ui, mx + mw - 26, my + 6, 18, 18, "X", false, true, COL_CHROME);

    if (ui->open_modal == B24_MODAL_DECK) {
        draw_text_ex(ui, "NanoBanana 3 Decks:", mx + 16, my + 38, 1, COL_BLACK, true, 0.0);
        for (size_t i = 0; i < ui->deck_count; i++) {
            const B24DeckThemeAsset *d = &ui->decks[i];
            int dy = my + 60 + (int)i * 58;
            bool active = (i == ui->active_deck_idx);
            draw_bevel_rect(sdl, r, mx + 16, dy, mw - 32, 52, !active, active ? (B24SdlColor){0xD8, 0xE6, 0xFF, 0xFF} : COL_CHROME);
            if (d->face_tex) {
                B24SdlRect dst = {mx + 22, dy + 4, 44, 44};
                sdl->RenderCopy(r, d->face_tex, NULL, &dst);
            }
            if (d->back_tex) {
                B24SdlRect dst = {mx + 70, dy + 4, 44, 44};
                sdl->RenderCopy(r, d->back_tex, NULL, &dst);
            }
            draw_text_ex(ui, d->name, mx + 124, dy + 8, 1, COL_BLACK, true, 0.0);
            draw_text_ex(ui, d->tagline, mx + 124, dy + 28, 1, COL_CHROME_SHAD, false, 0.0);
        }
        draw_text_ex(ui, "Felt Surface:", mx + 16, my + 300, 1, COL_BLACK, true, 0.0);
        static const char *felt_names[4] = {"95 Teal", "Baize Green", "Midnight Navy", "Classic Slate"};
        for (int f = 0; f < 4; f++) {
            int fx = mx + 16 + f * 134;
            bool sel = ((int)ui->felt_theme == f);
            draw_button(ui, fx, my + 322, 126, 28, felt_names[f], sel, true, COL_CHROME);
        }
        draw_button(ui, mx + mw - 104, my + mh - 42, 88, 28, "Close", false, true, COL_CHROME);
    } else if (ui->open_modal == B24_MODAL_EXPR) {
        const B24ActiveCard *c = b24_session_current_card(session);
        char hbuf[64] = "";
        if (c) snprintf(hbuf, sizeof(hbuf), "Hand: %d, %d, %d, %d", c->hand[0], c->hand[1], c->hand[2], c->hand[3]);
        draw_text_ex(ui, hbuf, mx + 20, my + 52, 2, COL_BLACK, true, 0.0);
        draw_text_ex(ui, "Enter an expression using + - * / and parentheses (max 128 bytes):",
                     mx + 20, my + 104, 1, COL_BLACK, false, 0.0);
        draw_bevel_rect(sdl, r, mx + 20, my + 134, mw - 40, 38, false, COL_PAPER);
        char disp[140];
        snprintf(disp, sizeof(disp), "%s_", ui->expr_input);
        draw_text_ex(ui, disp, mx + 28, my + 145, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, session->status_msg, mx + 20, my + 190, 1, COL_NAVY, false, 0.0);
        draw_button(ui, mx + 20, my + mh - 46, 110, 28, "Verify (Enter)", false, true, COL_CHROME);
        draw_button(ui, mx + mw - 110, my + mh - 46, 90, 28, "Cancel (Esc)", false, true, COL_CHROME);
    } else if (ui->open_modal == B24_MODAL_SEED) {
        draw_text_ex(ui, "Enter unsigned 64-bit SplitMix64 seed (0 .. 2^64-1):", mx + 20, my + 58, 1, COL_BLACK, false, 0.0);
        draw_bevel_rect(sdl, r, mx + 20, my + 90, mw - 40, 38, false, COL_PAPER);
        char disp[40];
        snprintf(disp, sizeof(disp), "%s_", ui->seed_input);
        draw_text_ex(ui, disp, mx + 28, my + 101, 1, COL_BLACK, false, 0.0);
        draw_button(ui, mx + 20, my + 148, 130, 28, "Random Seed", false, true, COL_CHROME);
        draw_button(ui, mx + 160, my + mh - 46, 120, 28, "Deal Seed", false, true, COL_CHROME);
        draw_button(ui, mx + mw - 110, my + mh - 46, 90, 28, "Cancel", false, true, COL_CHROME);
    } else if (ui->open_modal == B24_MODAL_STATS) {
        char sline[128];
        snprintf(sline, sizeof(sline), "Played: %d   Solved: %d   Best Blitz: %d   Records: %zu/500",
                 ui->storage->games_played, ui->storage->games_solved,
                 ui->storage->best_blitz_score, ui->storage->record_count);
        draw_text_ex(ui, sline, mx + 16, my + 38, 1, COL_BLACK, true, 0.0);

        draw_bevel_rect(sdl, r, mx + 16, my + 64, mw - 32, mh - 114, false, COL_PAPER);
        B24TelemetrySummary sum;
        if (b24_telemetry_summarize(ui->storage->records, ui->storage->record_count, &sum) == B24_OK) {
            int y = my + 72;
            draw_text_ex(ui, "Tier Baselines (Deck / Dots / Solved / Median ms):", mx + 24, y, 1, COL_NAVY, true, 0.0);
            y += 20;
            for (size_t i = 0; i < sum.tier_count && y < my + 180; i++) {
                const B24TierSummary *t = &sum.tiers[i];
                char line[128];
                snprintf(line, sizeof(line), "%-18s %d-dot  %zu/%zu  med=%s%" PRId64,
                         b24_deck_type_str(t->deck_type), t->math_dots, t->solved_count, t->attempts,
                         t->has_median_solve_ms ? "" : "N/A",
                         t->has_median_solve_ms ? t->median_solve_ms : 0);
                if (!t->has_median_solve_ms) {
                    snprintf(line, sizeof(line), "%-18s %d-dot  %zu/%zu  med=N/A",
                             b24_deck_type_str(t->deck_type), t->math_dots, t->solved_count, t->attempts);
                }
                draw_text_ex(ui, line, mx + 24, y, 1, COL_BLACK, false, 0.0);
                y += 18;
            }
            y += 8;
            draw_text_ex(ui, "Hand Empirical Drift (Scroll Wheel):", mx + 24, y, 1, COL_NAVY, true, 0.0);
            y += 20;
            size_t start = (size_t)(ui->stats_scroll < 0 ? 0 : ui->stats_scroll);
            if (start >= sum.hand_count && sum.hand_count > 0) start = sum.hand_count - 1;
            for (size_t i = start; i < sum.hand_count && y < my + mh - 62; i++) {
                const B24HandSummary *h = &sum.hands[i];
                char line[128];
                snprintf(line, sizeof(line), "%-11s %d-dot %zu/%zu [%s]",
                         h->hand_key, h->math_dots, h->solved_count, h->attempts, b24_drift_str(h->drift));
                draw_text_ex(ui, line, mx + 24, y, 1, COL_BLACK, false, 0.0);
                y += 18;
            }
            b24_telemetry_summary_free(&sum);
        }
        draw_button(ui, mx + mw - 104, my + mh - 42, 88, 28, "Close", false, true, COL_CHROME);
    } else if (ui->open_modal == B24_MODAL_ABOUT) {
        draw_text_ex(ui, "Better24 — LCOS 90's Linux Edition", mx + 20, my + 48, 1, COL_NAVY, true, 0.0);
        draw_text_ex(ui, "C11 Exact Rational Engine + SDL2 (2.0.14+ ABI)", mx + 20, my + 76, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, "100% Offline, Zero Network, Apache-2.0 License", mx + 20, my + 100, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, "Original NanoBanana 3 Card Artwork", mx + 20, my + 124, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, "XDG Atomic Persistence: ~/.config/better24/Better24.ini", mx + 20, my + 152, 1, COL_BLACK, false, 0.0);
        draw_button(ui, mx + mw - 104, my + mh - 42, 88, 28, "OK", false, true, COL_CHROME);
    } else if (ui->open_modal == B24_MODAL_NOTICE) {
        draw_text_ex(ui, "Keyboard Shortcuts:", mx + 20, my + 48, 1, COL_NAVY, true, 0.0);
        draw_text_ex(ui, "1-4: Select Tile     + - * /: Select Operator", mx + 20, my + 74, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, "Z / Backspace: Undo  R: Reset Hand    H: Hint", mx + 20, my + 98, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, "N: Claim No Solution S: Skip Hand     Enter: Next Card", mx + 20, my + 122, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, "Ctrl+N: New Deal     Ctrl+E: Type Expr Ctrl+I: Stats", mx + 20, my + 146, 1, COL_BLACK, false, 0.0);
        draw_text_ex(ui, "Ctrl+Q: Quit         4P Buzzer: Q(P1) P(P2) Z(P3) M(P4)", mx + 20, my + 174, 1, COL_BLACK, false, 0.0);
        draw_button(ui, mx + mw - 104, my + mh - 42, 88, 28, "OK", false, true, COL_CHROME);
    }
}

static void render_open_menu(B24RetroUI *ui, const B24GameSession *session) {
    if (ui->open_menu == B24_MENU_NONE) return;
    RectHit tab = menu_tab_rect((int)ui->open_menu);
    int x = tab.x;
    int y = MENU_H;
    int w = 210;
    const char *items[9] = {NULL};
    int count = 0;

    if (ui->open_menu == B24_MENU_GAME) {
        static const char *g[9] = {
            "New Seeded Deal...", "Solo: Classic 1-9", "Solo: Playing A-10",
            "Solo: Playing A-K", "Timed Blitz (3m)", "Daily 10-Card Seed",
            "vs Non-LLM Bot", "4-Player Buzzer", "Quit (Ctrl+Q)"
        };
        memcpy(items, g, sizeof(g));
        count = 9;
    } else if (ui->open_menu == B24_MENU_ACTION) {
        const char *a[6] = {
            "Undo (Z)", "Reset Hand (R)", "Reveal Hint (H)",
            "Type Expression (^E)", "Claim No Solution (N)",
            can_advance_next(session) ? "Next Card (Enter)" : "Skip Hand (S)"
        };
        memcpy(items, a, sizeof(a));
        count = 6;
    } else if (ui->open_menu == B24_MENU_DECK) {
        static const char *d[5] = {
            "Deck: Classic Linen", "Deck: Midnight Deco", "Deck: Retro 90's",
            "Deck: Botanical Salon", "Deck & Felt Options..."
        };
        memcpy(items, d, sizeof(d));
        count = 5;
    } else if (ui->open_menu == B24_MENU_VIEW) {
        static const char *v[1] = {"Statistics & Drift (^I)"};
        memcpy(items, v, sizeof(v));
        count = 1;
    } else if (ui->open_menu == B24_MENU_HELP) {
        static const char *h[2] = {"About Better24...", "Notice & Shortcuts..."};
        memcpy(items, h, sizeof(h));
        count = 2;
    }

    int h = count * 24 + 8;
    draw_bevel_rect(ui->sdl, ui->renderer, x, y, w, h, true, COL_CHROME);
    for (int i = 0; i < count; i++) {
        draw_text_ex(ui, items[i], x + 12, y + 8 + i * 24, 1, COL_BLACK, false, 0.0);
    }
}

/* -------------------------------------------------------------------------
 * Full Frame Render
 * ------------------------------------------------------------------------- */

void b24_retro_ui_render(B24RetroUI *ui, const B24GameSession *session) {
    if (!ui || !ui->renderer || !session) return;
    B24Sdl2 *sdl = ui->sdl;
    B24SdlRenderer *r = ui->renderer;
    const B24DeckThemeAsset *deck = b24_retro_ui_active_deck(ui);

    /* Felt table backdrop */
    B24SdlColor felt = felt_color(ui->felt_theme);
    fill_rect(sdl, r, 0, 0, B24_UI_LOGICAL_W, B24_UI_LOGICAL_H, felt);

    /* Top Menu Bar (#C0C0C0) */
    draw_bevel_rect(sdl, r, 0, 0, B24_UI_LOGICAL_W, MENU_H, true, COL_CHROME);
    static const char *menu_labels[5] = {"Game", "Action", "Deck", "View", "Help"};
    for (int m = 0; m < 5; m++) {
        RectHit rc = menu_tab_rect(m);
        bool active = ((int)ui->open_menu == m);
        if (active) {
            fill_rect(sdl, r, rc.x, rc.y, rc.w, rc.h, COL_NAVY);
        }
        draw_text_centered(ui, menu_labels[m], rc.x, rc.y, rc.w, rc.h, 1,
                           active ? COL_NAVY_TEXT : COL_BLACK, false);
    }

    /* Toolbar (#C0C0C0) */
    draw_bevel_rect(sdl, r, 0, MENU_H, B24_UI_LOGICAL_W, TOOLBAR_H, true, COL_CHROME);
    static const char *tb_labels[7] = {"New Deal", "Mode", "Deck", "Undo", "Hint", "Expr", "Stats"};
    for (int i = 0; i < 7; i++) {
        RectHit rc = toolbar_btn_rect(i);
        draw_button(ui, rc.x, rc.y, rc.w, rc.h, tb_labels[i], false, true, COL_CHROME);
    }
    RectHit snd_rc = toolbar_btn_rect(7);
    draw_button(ui, snd_rc.x, snd_rc.y, snd_rc.w, snd_rc.h,
                ui->storage->sound_enabled ? "Sound: ON" : "Sound: OFF",
                false, true, COL_CHROME);

    /* Left Card Stage Frame */
    draw_bevel_rect(sdl, r, STAGE_X, STAGE_Y, STAGE_W, STAGE_H, true, COL_CHROME);
    fill_rect(sdl, r, STAGE_X + 6, STAGE_Y + 6, STAGE_W - 12, 24, COL_NAVY);
    char stage_hdr[96];
    snprintf(stage_hdr, sizeof(stage_hdr), "Deck: %s   |   Seed: %" PRIu64,
             deck->name, session->seed);
    draw_text_ex(ui, stage_hdr, STAGE_X + 14, STAGE_Y + 10, 1, COL_NAVY_TEXT, true, 0.0);

    const B24ActiveCard *card = b24_session_current_card(session);
    fill_rect(sdl, r, STAGE_X + 8, STAGE_Y + 36, STAGE_W - 16, STAGE_H - 44, felt);
    if (card) {
        if (card->is_playing_cards) {
            render_playing_cards(ui, card, deck);
        } else {
            render_classic_card(ui, card, deck);
        }
    }

    /* Right Workspace Chrome Panel */
    draw_bevel_rect(sdl, r, RIGHT_X, RIGHT_Y, RIGHT_W, STAGE_H, true, COL_CHROME);
    fill_rect(sdl, r, RIGHT_X + 6, RIGHT_Y + 6, RIGHT_W - 12, 24, COL_NAVY);

    const char *mode_title = "Solo Mode";
    if (session->mode == B24_MODE_BLITZ) {
        mode_title = session->daily_10_card ? "Daily 10-Card Blitz" : "Timed Blitz (3:00)";
    } else if (session->mode == B24_MODE_VS_BOT) {
        mode_title = "vs Non-LLM Bot";
    } else if (session->mode == B24_MODE_BUZZER_4P) {
        mode_title = "4-Player Local Buzzer";
    }
    draw_text_ex(ui, mode_title, RIGHT_X + 14, RIGHT_Y + 10, 1, COL_NAVY_TEXT, true, 0.0);

    /* Mode Telemetry / Timer Banner */
    draw_bevel_rect(sdl, r, RIGHT_X + 12, RIGHT_Y + 38, RIGHT_W - 24, 42, false, COL_PAPER);
    char banner_l1[96] = "", banner_l2[96] = "";
    if (session->mode == B24_MODE_BLITZ) {
        uint64_t rem_s = (b24_session_blitz_remaining_ms(session) + 999ULL) / 1000ULL;
        snprintf(banner_l1, sizeof(banner_l1), "Time: %02llu:%02llu   Score: %d / %d",
                 (unsigned long long)(rem_s / 60ULL), (unsigned long long)(rem_s % 60ULL),
                 session->blitz_score, session->blitz_attempted);
        snprintf(banner_l2, sizeof(banner_l2), "%s",
                 session->blitz_finished ? "BLITZ COMPLETE" : "Anchored 3m Clock Active");
    } else if (session->mode == B24_MODE_VS_BOT) {
        snprintf(banner_l1, sizeof(banner_l1), "You: %d   Bot (%s): %d",
                 session->human_score, b24_skill_str(session->bot_skill), session->bot_score);
        snprintf(banner_l2, sizeof(banner_l2), "Bot State: %s",
                 session->bot_phase == B24_BOT_PHASE_WAITING_CLAIM ? "Thinking..." :
                 session->bot_phase == B24_BOT_PHASE_EXECUTING ? "Solving!" :
                 session->card_solved_by_bot ? "Bot Won Card" : "Ready");
    } else if (session->mode == B24_MODE_BUZZER_4P) {
        uint64_t rem_s = (b24_session_shot_remaining_ms(session) + 999ULL) / 1000ULL;
        snprintf(banner_l1, sizeof(banner_l1), "P1:%d  P2:%d  P3:%d  P4:%d  (Goal %d)",
                 session->player_scores[0], session->player_scores[1],
                 session->player_scores[2], session->player_scores[3], session->target_score);
        if (session->claiming_player >= 0) {
            snprintf(banner_l2, sizeof(banner_l2), "Claimed by P%d  |  Shot Clock: %llus",
                     session->claiming_player + 1, (unsigned long long)rem_s);
        } else {
            snprintf(banner_l2, sizeof(banner_l2), "Open: Press Q / P / Z / M to buzz in!");
        }
    } else {
        snprintf(banner_l1, sizeof(banner_l1), "Deck: %s  (%zu/%zu)",
                 b24_deck_type_str(session->deck_type),
                 session->card_index + 1, session->card_count);
        snprintf(banner_l2, sizeof(banner_l2), "%s",
                 (card && card->analysis.solvable)
                     ? "Combine all 4 tiles to reach 24"
                     : "Check if hand has No Solution");
    }
    draw_text_ex(ui, banner_l1, RIGHT_X + 20, RIGHT_Y + 42, 1, COL_BLACK, true, 0.0);
    draw_text_ex(ui, banner_l2, RIGHT_X + 20, RIGHT_Y + 60, 1, COL_NAVY, false, 0.0);

    /* Interactive Tile Rack */
    if (session->has_reducer) {
        for (size_t i = 0; i < session->reducer.tile_count; i++) {
            const B24Tile *t = &session->reducer.tiles[i];
            RectHit rc = tile_btn_rect(i, session->reducer.tile_count);
            bool sel = (session->selected_tile_id == t->id);
            B24SdlColor bg = sel ? deck->tile_selected_bg :
                             (t->is_derived ? deck->tile_derived_bg : deck->tile_bg);
            draw_bevel_rect(sdl, r, rc.x, rc.y, rc.w, rc.h, !sel, bg);
            if (sel) {
                draw_rect(sdl, r, rc.x + 2, rc.y + 2, rc.w - 4, rc.h - 4, COL_NAVY);
            }
            char val_str[64];
            b24_rational_format_display(t->value, val_str, sizeof(val_str));
            draw_text_centered(ui, val_str, rc.x, rc.y + 6, rc.w, 32, 2, deck->ink_primary, true);
            draw_text_centered(ui, t->expr, rc.x + 4, rc.y + 42, rc.w - 8, 16, 1, deck->ink_muted, false);
        }
    }

    /* Operator Pad (+ - * /) */
    static const char *op_syms[4] = {"+", "\xE2\x88\x92", "\xC3\x97", "\xC3\xB7"};
    for (int oi = 0; oi < 4; oi++) {
        RectHit rc = op_btn_rect(oi);
        bool sel = (session->has_selected_op && (int)session->selected_op == oi);
        draw_bevel_rect(sdl, r, rc.x, rc.y, rc.w, rc.h, !sel,
                        sel ? (B24SdlColor){0xD0, 0xE6, 0xFF, 0xFF} : COL_CHROME);
        draw_text_centered(ui, op_syms[oi], rc.x, rc.y, rc.w, rc.h, 2, COL_BLACK, true);
    }

    /* Action Buttons */
    bool show_next = can_advance_next(session);
    const char *act_labels[6] = {
        "Undo", "Reset", "Hint", "No Sol", "Type^E", show_next ? "Next" : "Skip"
    };
    const B24SdlColor col_next_bg = {0xC8, 0xEC, 0xC8, 0xFF};
    for (int ai = 0; ai < 6; ai++) {
        RectHit rc = act_btn_rect(ai);
        B24SdlColor bg = (ai == 5 && show_next) ? col_next_bg : COL_CHROME;
        draw_button(ui, rc.x, rc.y, rc.w, rc.h, act_labels[ai], false, true, bg);
    }

    /* Reduction Steps & Hints Paper Well */
    int well_h = (session->mode == B24_MODE_BUZZER_4P) ? 214 : 262;
    draw_bevel_rect(sdl, r, RIGHT_X + 12, RIGHT_Y + 292, RIGHT_W - 24, well_h, false, COL_PAPER);
    int wy = RIGHT_Y + 300;
    draw_text_ex(ui, "Reduction Steps & Hints:", RIGHT_X + 20, wy, 1, COL_NAVY, true, 0.0);
    wy += 20;
    if (session->has_reducer) {
        for (size_t i = 0; i < session->reducer.history_count && i < 3; i++) {
            const B24Tile *rt = &session->reducer.history[i].result_tile;
            char disp[64], line[128];
            b24_rational_format_display(rt->value, disp, sizeof(disp));
            snprintf(line, sizeof(line), "%zu) %s = %s", i + 1, rt->expr, disp);
            draw_text_ex(ui, line, RIGHT_X + 20, wy, 1, COL_BLACK, false, 0.0);
            wy += 18;
        }
    }
    for (int h = 0; h < session->hints_revealed && h < 3; h++) {
        if (session->hint_valid[h] && wy < RIGHT_Y + 292 + well_h - 22) {
            char hline[140];
            snprintf(hline, sizeof(hline), "Hint %d: %s", h + 1, session->hints[h].message);
            hline[52] = '\0';
            draw_text_ex(ui, hline, RIGHT_X + 20, wy, 1, COL_GREEN_OK, false, 0.0);
            wy += 18;
        }
    }
    if (session->card_completed) {
        if (show_next) {
            const char *short_done =
                (strncmp(session->status_msg, "Solved = 24!", 12) == 0)
                    ? "Solved = 24!"
                    : session->status_msg;
            char done_clip[36];
            snprintf(done_clip, sizeof(done_clip), "%.33s", short_done);
            draw_text_ex(ui, done_clip, RIGHT_X + 20, RIGHT_Y + 292 + well_h - 28, 1,
                         session->card_solved_by_human ? COL_GREEN_OK : COL_RED_WARN, true, 0.0);
            RectHit nb = next_well_btn_rect(session);
            draw_button(ui, nb.x, nb.y, nb.w, nb.h, "Next Card >>", false, true, col_next_bg);
        } else {
            draw_text_ex(ui, session->status_msg, RIGHT_X + 20, RIGHT_Y + 292 + well_h - 24, 1,
                         session->card_solved_by_human ? COL_GREEN_OK : COL_RED_WARN, true, 0.0);
        }
    }

    /* 4-Player Buzzer Pods */
    if (session->mode == B24_MODE_BUZZER_4P) {
        static const char *keys[4] = {"Q", "P", "Z", "M"};
        for (int p = 0; p < session->player_count; p++) {
            RectHit rc = buzzer_btn_rect(p);
            bool claimed = (session->claiming_player == p);
            bool locked = session->player_locked_out[p];
            B24SdlColor bg = claimed ? (B24SdlColor){0xFF, 0xEB, 0x99, 0xFF} :
                             locked ? (B24SdlColor){0x90, 0x90, 0x90, 0xFF} : COL_CHROME;
            draw_bevel_rect(sdl, r, rc.x, rc.y, rc.w, rc.h, !claimed, bg);
            char lbl[32];
            snprintf(lbl, sizeof(lbl), "P%d [%s]:%d", p + 1, keys[p], session->player_scores[p]);
            draw_text_centered(ui, lbl, rc.x, rc.y, rc.w, rc.h, 1,
                               locked ? COL_CHROME_SHAD : COL_BLACK, claimed);
        }
    }

    /* Bottom 4-Pane Recessed Status Bar */
    int sy = B24_UI_LOGICAL_H - STATUS_H;
    draw_bevel_rect(sdl, r, 0, sy, B24_UI_LOGICAL_W, STATUS_H, true, COL_CHROME);
    draw_bevel_rect(sdl, r, 4, sy + 3, 390, 18, false, COL_CHROME);
    draw_bevel_rect(sdl, r, 398, sy + 3, 180, 18, false, COL_CHROME);
    draw_bevel_rect(sdl, r, 582, sy + 3, 210, 18, false, COL_CHROME);
    draw_bevel_rect(sdl, r, 796, sy + 3, 160, 18, false, COL_CHROME);

    char msg_clip[48];
    snprintf(msg_clip, sizeof(msg_clip), "%.46s", session->status_msg);
    draw_text_ex(ui, msg_clip, 10, sy + 4, 1, COL_BLACK, false, 0.0);

    char p2[32];
    snprintf(p2, sizeof(p2), "%s", b24_deck_type_str(session->deck_type));
    draw_text_ex(ui, p2, 404, sy + 4, 1, COL_BLACK, false, 0.0);

    char p3[32];
    snprintf(p3, sizeof(p3), "%s", deck->name);
    draw_text_ex(ui, p3, 588, sy + 4, 1, COL_BLACK, false, 0.0);

    char p4[32];
    if (session->mode == B24_MODE_BLITZ) {
        uint64_t rs = (b24_session_blitz_remaining_ms(session) + 999ULL) / 1000ULL;
        snprintf(p4, sizeof(p4), "Blitz %02llu:%02llu",
                 (unsigned long long)(rs / 60ULL), (unsigned long long)(rs % 60ULL));
    } else {
        snprintf(p4, sizeof(p4), "%s", session->pause_mask ? "PAUSED" : "Offline Ready");
    }
    draw_text_ex(ui, p4, 802, sy + 4, 1, COL_BLACK, false, 0.0);

    /* Dropdown Menu & Modals on top */
    render_open_menu(ui, session);
    render_modal(ui, session);

    sdl->RenderPresent(r);
}

/* -------------------------------------------------------------------------
 * Input & Menu / Modal Event Handling
 * ------------------------------------------------------------------------- */

static void open_modal(B24RetroUI *ui, B24GameSession *session, B24ModalKind m) {
    ui->open_menu = B24_MENU_NONE;
    b24_session_resume(session, B24_PAUSE_MENU);
    ui->open_modal = m;
    b24_session_pause(session, B24_PAUSE_MODAL);
    if (m == B24_MODAL_EXPR) {
        ui->expr_input[0] = '\0';
        ui->expr_len = 0;
        ui->sdl->StartTextInput();
    } else if (m == B24_MODAL_SEED) {
        snprintf(ui->seed_input, sizeof(ui->seed_input), "%" PRIu64, session->seed);
        ui->seed_len = strlen(ui->seed_input);
        ui->sdl->StartTextInput();
    }
}

static void close_modal(B24RetroUI *ui, B24GameSession *session) {
    if (ui->open_modal == B24_MODAL_EXPR || ui->open_modal == B24_MODAL_SEED) {
        ui->sdl->StopTextInput();
    }
    ui->open_modal = B24_MODAL_NONE;
    b24_session_resume(session, B24_PAUSE_MODAL);
}

static void apply_deck_selection(B24RetroUI *ui, const char *deck_id, bool *save_needed) {
    b24_retro_ui_select_deck(ui, deck_id);
    snprintf(ui->storage->deck_theme, sizeof(ui->storage->deck_theme), "%s",
             b24_retro_ui_active_deck(ui)->id);
    if (save_needed) *save_needed = true;
}

static void apply_felt_selection(B24RetroUI *ui, B24FeltTheme ft, bool *save_needed) {
    ui->felt_theme = ft;
    ui->storage->felt_theme = ft;
    if (save_needed) *save_needed = true;
}

void b24_retro_ui_handle_event(
    B24RetroUI *ui,
    B24GameSession *session,
    const B24SdlEvent *ev,
    bool *out_save_needed
) {
    if (!ui || !session || !ev) return;

    if (ev->type == BS_SDL_QUIT) {
        ui->should_quit = true;
        return;
    }

    if (ev->type == BS_SDL_WINDOWEVENT) {
        if (ev->window.event == BS_SDL_WINDOWEVENT_FOCUS_LOST) {
            b24_session_pause(session, B24_PAUSE_FOCUS_LOST);
        } else if (ev->window.event == BS_SDL_WINDOWEVENT_FOCUS_GAINED) {
            b24_session_resume(session, B24_PAUSE_FOCUS_LOST);
        }
        return;
    }

    if (ev->type == BS_SDL_MOUSEWHEEL && ui->open_modal == B24_MODAL_STATS) {
        if (ev->wheel.y > 0 && ui->stats_scroll > 0) ui->stats_scroll--;
        else if (ev->wheel.y < 0) ui->stats_scroll++;
        return;
    }

    if (ev->type == BS_SDL_TEXTINPUT) {
        if (ui->open_modal == B24_MODAL_EXPR) {
            size_t add_len = strlen(ev->text.text);
            if (ui->expr_len + add_len < 128) {
                memcpy(ui->expr_input + ui->expr_len, ev->text.text, add_len);
                ui->expr_len += add_len;
                ui->expr_input[ui->expr_len] = '\0';
            }
        } else if (ui->open_modal == B24_MODAL_SEED) {
            for (const char *p = ev->text.text; *p; p++) {
                if (*p >= '0' && *p <= '9' && ui->seed_len < 20) {
                    ui->seed_input[ui->seed_len++] = *p;
                    ui->seed_input[ui->seed_len] = '\0';
                }
            }
        }
        return;
    }

    if (ev->type == BS_SDL_KEYDOWN) {
        if (ev->key.repeat) return;
        int32_t sym = ev->key.keysym.sym;
        bool ctrl = (ev->key.keysym.mod & BS_KMOD_CTRL) != 0;

        if (ctrl && sym == BS_SDLK_q) {
            ui->should_quit = true;
            return;
        }
        if (ui->open_modal != B24_MODAL_NONE) {
            if (sym == BS_SDLK_ESCAPE) {
                close_modal(ui, session);
                return;
            }
            if (ui->open_modal == B24_MODAL_EXPR) {
                if (sym == BS_SDLK_BACKSPACE && ui->expr_len > 0) {
                    /* Step back over UTF-8 continuation bytes */
                    do { ui->expr_len--; } while (ui->expr_len > 0 && ((unsigned char)ui->expr_input[ui->expr_len] & 0xC0u) == 0x80u);
                    ui->expr_input[ui->expr_len] = '\0';
                } else if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER) {
                    close_modal(ui, session);
                    B24Error verr = B24_OK;
                    if (b24_session_submit_expression(session, ui->expr_input, &verr)) {
                        b24_audio_play(ui->audio, B24_SFX_SOLVE);
                    } else {
                        b24_audio_play(ui->audio, B24_SFX_ERROR);
                    }
                }
            } else if (ui->open_modal == B24_MODAL_SEED) {
                if (sym == BS_SDLK_BACKSPACE && ui->seed_len > 0) {
                    ui->seed_input[--ui->seed_len] = '\0';
                } else if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER) {
                    uint64_t new_seed = 0;
                    if (b24_parse_u64_decimal(ui->seed_input, &new_seed) == B24_OK) {
                        close_modal(ui, session);
                        b24_session_start(
                            session, session->mode, session->deck_type,
                            session->difficulty_filter, session->guaranteed_solvable,
                            session->daily_10_card, session->bot_skill,
                            session->player_count, new_seed
                        );
                    }
                }
            }
            return;
        }

        if (ctrl && sym == BS_SDLK_e) { open_modal(ui, session, B24_MODAL_EXPR); return; }
        if (ctrl && sym == BS_SDLK_i) { open_modal(ui, session, B24_MODAL_STATS); return; }
        if (ctrl && sym == BS_SDLK_n) { open_modal(ui, session, B24_MODAL_SEED); return; }
        if (ctrl && sym == BS_SDLK_z) { b24_session_undo(session); return; }

        if (session->mode == B24_MODE_BUZZER_4P && session->claiming_player < 0) {
            if (sym == BS_SDLK_q) { if (b24_session_buzz_player(session, 0)) b24_audio_play(ui->audio, B24_SFX_BUZZ); return; }
            if (sym == BS_SDLK_p) { if (b24_session_buzz_player(session, 1)) b24_audio_play(ui->audio, B24_SFX_BUZZ); return; }
            if (sym == BS_SDLK_z) { if (b24_session_buzz_player(session, 2)) b24_audio_play(ui->audio, B24_SFX_BUZZ); return; }
            if (sym == BS_SDLK_m) { if (b24_session_buzz_player(session, 3)) b24_audio_play(ui->audio, B24_SFX_BUZZ); return; }
        }

        if (sym >= BS_SDLK_1 && sym <= BS_SDLK_4 && session->has_reducer) {
            size_t idx = (size_t)(sym - BS_SDLK_1);
            if (idx < session->reducer.tile_count) {
                bool prev_solved = session->card_completed;
                if (b24_session_click_tile(session, session->reducer.tiles[idx].id)) {
                    b24_audio_play(ui->audio, (!prev_solved && session->card_completed) ? B24_SFX_SOLVE : B24_SFX_CLICK);
                } else {
                    b24_audio_play(ui->audio, B24_SFX_ERROR);
                }
            }
            return;
        }
        if (sym == BS_SDLK_PLUS || sym == BS_SDLK_KP_PLUS || sym == '=') {
            if (b24_session_select_op(session, B24_OP_ADD)) b24_audio_play(ui->audio, B24_SFX_CLICK);
        } else if (sym == BS_SDLK_MINUS || sym == BS_SDLK_KP_MINUS) {
            if (b24_session_select_op(session, B24_OP_SUB)) b24_audio_play(ui->audio, B24_SFX_CLICK);
        } else if (sym == BS_SDLK_ASTERISK || sym == BS_SDLK_KP_MULTIPLY) {
            if (b24_session_select_op(session, B24_OP_MUL)) b24_audio_play(ui->audio, B24_SFX_CLICK);
        } else if (sym == BS_SDLK_SLASH || sym == BS_SDLK_KP_DIVIDE) {
            if (b24_session_select_op(session, B24_OP_DIV)) b24_audio_play(ui->audio, B24_SFX_CLICK);
        } else if (sym == BS_SDLK_z || sym == BS_SDLK_BACKSPACE) {
            b24_session_undo(session);
        } else if (sym == BS_SDLK_r) {
            b24_session_reset_hand(session);
        } else if (sym == BS_SDLK_h) {
            b24_session_reveal_next_hint(session);
        } else if (sym == BS_SDLK_n) {
            b24_session_claim_no_solution(session);
        } else if (sym == 's') {
            b24_session_skip_hand(session);
        } else if ((sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER || sym == BS_SDLK_SPACE) &&
                   can_advance_next(session)) {
            if (b24_session_next_card(session)) {
                b24_audio_play(ui->audio, B24_SFX_CLICK);
            }
        }
        return;
    }

    if (ev->type == BS_SDL_MOUSEBUTTONDOWN && ev->button.button == BS_SDL_BUTTON_LEFT) {
        int px = ev->button.x;
        int py = ev->button.y;

        /* Modal clicks first */
        if (ui->open_modal != B24_MODAL_NONE) {
            int mw = 560, mh = 420;
            int mx = (B24_UI_LOGICAL_W - mw) / 2;
            int my = (B24_UI_LOGICAL_H - mh) / 2;
            if (pt_in(px, py, mx + mw - 26, my + 6, 18, 18)) {
                close_modal(ui, session);
                return;
            }
            if (ui->open_modal == B24_MODAL_DECK) {
                for (size_t i = 0; i < ui->deck_count; i++) {
                    int dy = my + 60 + (int)i * 58;
                    if (pt_in(px, py, mx + 16, dy, mw - 32, 52)) {
                        apply_deck_selection(ui, ui->decks[i].id, out_save_needed);
                        return;
                    }
                }
                for (int f = 0; f < 4; f++) {
                    if (pt_in(px, py, mx + 16 + f * 134, my + 322, 126, 28)) {
                        apply_felt_selection(ui, (B24FeltTheme)f, out_save_needed);
                        return;
                    }
                }
                if (pt_in(px, py, mx + mw - 104, my + mh - 42, 88, 28)) {
                    close_modal(ui, session);
                }
            } else if (ui->open_modal == B24_MODAL_EXPR) {
                if (pt_in(px, py, mx + 20, my + mh - 46, 110, 28)) {
                    close_modal(ui, session);
                    B24Error verr = B24_OK;
                    if (b24_session_submit_expression(session, ui->expr_input, &verr)) {
                        b24_audio_play(ui->audio, B24_SFX_SOLVE);
                    } else {
                        b24_audio_play(ui->audio, B24_SFX_ERROR);
                    }
                } else if (pt_in(px, py, mx + mw - 110, my + mh - 46, 90, 28)) {
                    close_modal(ui, session);
                }
            } else if (ui->open_modal == B24_MODAL_SEED) {
                if (pt_in(px, py, mx + 20, my + 148, 130, 28)) {
                    uint64_t rseed = (ui->sdl->GetPerformanceCounter() ^ 0xB24CAFEULL);
                    snprintf(ui->seed_input, sizeof(ui->seed_input), "%" PRIu64, rseed);
                    ui->seed_len = strlen(ui->seed_input);
                } else if (pt_in(px, py, mx + 160, my + mh - 46, 120, 28)) {
                    uint64_t ns = 0;
                    if (b24_parse_u64_decimal(ui->seed_input, &ns) == B24_OK) {
                        close_modal(ui, session);
                        b24_session_start(session, session->mode, session->deck_type,
                                          session->difficulty_filter, session->guaranteed_solvable,
                                          session->daily_10_card, session->bot_skill,
                                          session->player_count, ns);
                    }
                } else if (pt_in(px, py, mx + mw - 110, my + mh - 46, 90, 28)) {
                    close_modal(ui, session);
                }
            } else {
                if (pt_in(px, py, mx + mw - 104, my + mh - 42, 88, 28)) {
                    close_modal(ui, session);
                }
            }
            return;
        }

        /* Open dropdown menu clicks */
        if (ui->open_menu != B24_MENU_NONE) {
            RectHit tab = menu_tab_rect((int)ui->open_menu);
            int mx = tab.x, my = MENU_H, mw = 210;
            int counts[5] = {9, 6, 5, 1, 2};
            int cnt = counts[(int)ui->open_menu];
            if (pt_in(px, py, mx, my, mw, cnt * 24 + 8)) {
                int item = (py - (my + 4)) / 24;
                if (item >= 0 && item < cnt) {
                    B24MenuKind mk = ui->open_menu;
                    ui->open_menu = B24_MENU_NONE;
                    b24_session_resume(session, B24_PAUSE_MENU);
                    if (mk == B24_MENU_GAME) {
                        if (item == 0) open_modal(ui, session, B24_MODAL_SEED);
                        else if (item == 1) b24_session_start(session, B24_MODE_SOLO, B24_DECK_CLASSIC_1_9, 0, true, false, session->bot_skill, 4, session->seed);
                        else if (item == 2) b24_session_start(session, B24_MODE_SOLO, B24_DECK_PLAYING_A10, 0, true, false, session->bot_skill, 4, session->seed);
                        else if (item == 3) b24_session_start(session, B24_MODE_SOLO, B24_DECK_PLAYING_AK, 0, false, false, session->bot_skill, 4, session->seed);
                        else if (item == 4) b24_session_start(session, B24_MODE_BLITZ, session->deck_type, 0, true, false, session->bot_skill, 4, session->seed);
                        else if (item == 5) b24_session_start(session, B24_MODE_BLITZ, B24_DECK_CLASSIC_1_9, 0, true, true, session->bot_skill, 4, 20261211ULL);
                        else if (item == 6) b24_session_start(session, B24_MODE_VS_BOT, session->deck_type, 0, true, false, session->bot_skill, 4, session->seed);
                        else if (item == 7) b24_session_start(session, B24_MODE_BUZZER_4P, session->deck_type, 0, true, false, session->bot_skill, 4, session->seed);
                        else if (item == 8) ui->should_quit = true;
                    } else if (mk == B24_MENU_ACTION) {
                        if (item == 0) b24_session_undo(session);
                        else if (item == 1) b24_session_reset_hand(session);
                        else if (item == 2) b24_session_reveal_next_hint(session);
                        else if (item == 3) open_modal(ui, session, B24_MODAL_EXPR);
                        else if (item == 4) b24_session_claim_no_solution(session);
                        else if (item == 5) b24_session_skip_hand(session);
                    } else if (mk == B24_MENU_DECK) {
                        if (item < 4) apply_deck_selection(ui, ui->decks[item].id, out_save_needed);
                        else open_modal(ui, session, B24_MODAL_DECK);
                    } else if (mk == B24_MENU_VIEW) {
                        open_modal(ui, session, B24_MODAL_STATS);
                    } else if (mk == B24_MENU_HELP) {
                        open_modal(ui, session, item == 0 ? B24_MODAL_ABOUT : B24_MODAL_NOTICE);
                    }
                    return;
                }
            }
            ui->open_menu = B24_MENU_NONE;
            b24_session_resume(session, B24_PAUSE_MENU);
        }

        /* Menu bar tabs */
        for (int m = 0; m < 5; m++) {
            RectHit rc = menu_tab_rect(m);
            if (pt_in(px, py, rc.x, rc.y, rc.w, rc.h)) {
                ui->open_menu = (B24MenuKind)m;
                b24_session_pause(session, B24_PAUSE_MENU);
                return;
            }
        }

        /* Toolbar buttons */
        for (int i = 0; i < 8; i++) {
            RectHit rc = toolbar_btn_rect(i);
            if (pt_in(px, py, rc.x, rc.y, rc.w, rc.h)) {
                if (i == 0) open_modal(ui, session, B24_MODAL_SEED);
                else if (i == 1) {
                    B24GameMode next_mode = (B24GameMode)(((int)session->mode + 1) % 4);
                    b24_session_pause(session, B24_PAUSE_MODE_SWITCH);
                    b24_session_start(session, next_mode, session->deck_type, 0, true, false,
                                      session->bot_skill, 4, session->seed);
                    b24_session_resume(session, B24_PAUSE_MODE_SWITCH);
                } else if (i == 2) open_modal(ui, session, B24_MODAL_DECK);
                else if (i == 3) b24_session_undo(session);
                else if (i == 4) b24_session_reveal_next_hint(session);
                else if (i == 5) open_modal(ui, session, B24_MODAL_EXPR);
                else if (i == 6) open_modal(ui, session, B24_MODAL_STATS);
                else if (i == 7) {
                    ui->storage->sound_enabled = !ui->storage->sound_enabled;
                    if (ui->audio) ui->audio->enabled = ui->storage->sound_enabled;
                    if (out_save_needed) *out_save_needed = true;
                }
                return;
            }
        }

        /* Tiles */
        if (session->has_reducer) {
            for (size_t i = 0; i < session->reducer.tile_count; i++) {
                RectHit rc = tile_btn_rect(i, session->reducer.tile_count);
                if (pt_in(px, py, rc.x, rc.y, rc.w, rc.h)) {
                    bool prev = session->card_completed;
                    if (b24_session_click_tile(session, session->reducer.tiles[i].id)) {
                        b24_audio_play(ui->audio, (!prev && session->card_completed) ? B24_SFX_SOLVE : B24_SFX_CLICK);
                    } else {
                        b24_audio_play(ui->audio, B24_SFX_ERROR);
                    }
                    return;
                }
            }
        }

        /* Operators */
        for (int oi = 0; oi < 4; oi++) {
            RectHit rc = op_btn_rect(oi);
            if (pt_in(px, py, rc.x, rc.y, rc.w, rc.h)) {
                if (b24_session_select_op(session, (B24Op)oi)) {
                    b24_audio_play(ui->audio, B24_SFX_CLICK);
                }
                return;
            }
        }

        /* Actions */
        for (int ai = 0; ai < 6; ai++) {
            RectHit rc = act_btn_rect(ai);
            if (pt_in(px, py, rc.x, rc.y, rc.w, rc.h)) {
                if (ai == 0) b24_session_undo(session);
                else if (ai == 1) b24_session_reset_hand(session);
                else if (ai == 2) b24_session_reveal_next_hint(session);
                else if (ai == 3) b24_session_claim_no_solution(session);
                else if (ai == 4) open_modal(ui, session, B24_MODAL_EXPR);
                else if (ai == 5) {
                    if (can_advance_next(session)) {
                        if (b24_session_next_card(session)) b24_audio_play(ui->audio, B24_SFX_CLICK);
                    } else {
                        b24_session_skip_hand(session);
                    }
                }
                return;
            }
        }

        /* Prominent "Next Card >>" button inside Reduction Steps well */
        if (can_advance_next(session)) {
            RectHit nb = next_well_btn_rect(session);
            if (pt_in(px, py, nb.x, nb.y, nb.w, nb.h)) {
                if (b24_session_next_card(session)) {
                    b24_audio_play(ui->audio, B24_SFX_CLICK);
                }
                return;
            }
        }

        /* Buzzer pods */
        if (session->mode == B24_MODE_BUZZER_4P) {
            for (int p = 0; p < session->player_count; p++) {
                RectHit rc = buzzer_btn_rect(p);
                if (pt_in(px, py, rc.x, rc.y, rc.w, rc.h)) {
                    if (b24_session_buzz_player(session, p)) {
                        b24_audio_play(ui->audio, B24_SFX_BUZZ);
                    }
                    return;
                }
            }
        }
    }
}
