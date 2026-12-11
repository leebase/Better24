#define _POSIX_C_SOURCE 200809L
#include "b24_sdl2_loader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef B24_SDL2_DYNAMIC
#define B24_SDL2_DYNAMIC 1
#endif

static bool is_sdl_version_at_least_2_0_14(B24SdlVersion v) {
    if (v.major > 2) return true;
    if (v.major < 2) return false;
    if (v.minor > 0) return true;
    return v.patch >= 14;
}

#if B24_SDL2_DYNAMIC

#include <dlfcn.h>

static bool load_sym(void *handle, const char *name, void *fn_out, char *err_buf, size_t err_cap) {
    dlerror();
    void *sym = dlsym(handle, name);
    const char *dlerr = dlerror();
    if (!sym || dlerr != NULL) {
        snprintf(err_buf, err_cap, "Missing SDL2 symbol '%s': %s", name, dlerr ? dlerr : "not found");
        return false;
    }
    memcpy(fn_out, &sym, sizeof(sym));
    return true;
}

bool b24_sdl2_load(B24Sdl2 *out, char *err_buf, size_t err_buf_size) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (err_buf && err_buf_size > 0) err_buf[0] = '\0';

    const char *override = getenv("B24_SDL2_LIB");
    const char *candidates[4] = {NULL, NULL, NULL, NULL};
    size_t cand_count = 0;

    if (override && override[0] != '\0') {
        candidates[cand_count++] = override;
    } else {
#ifdef __APPLE__
        candidates[cand_count++] = "/opt/homebrew/lib/libSDL2-2.0.0.dylib";
        candidates[cand_count++] = "/usr/local/lib/libSDL2-2.0.0.dylib";
        candidates[cand_count++] = "libSDL2-2.0.0.dylib";
#else
        candidates[cand_count++] = "libSDL2-2.0.so.0";
        candidates[cand_count++] = "libSDL2.so";
#endif
    }

    void *handle = NULL;
    char last_err[256] = "dlopen failed";
    for (size_t i = 0; i < cand_count; i++) {
        dlerror();
        handle = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
        if (handle) break;
        const char *e = dlerror();
        if (e) snprintf(last_err, sizeof(last_err), "%s", e);
    }

    if (!handle) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Failed to load SDL2 library (%s): %s",
                     candidates[0] ? candidates[0] : "none", last_err);
        }
        return false;
    }

    out->dl_handle = handle;
    char local_err[256] = {0};
    char *eb = (err_buf && err_buf_size > 0) ? err_buf : local_err;
    size_t ec = (err_buf && err_buf_size > 0) ? err_buf_size : sizeof(local_err);

    if (!load_sym(handle, "SDL_GetVersion", &out->GetVersion, eb, ec)) {
        b24_sdl2_unload(out);
        return false;
    }

    B24SdlVersion ver = {0, 0, 0};
    out->GetVersion(&ver);
    out->loaded_version = ver;
    if (!is_sdl_version_at_least_2_0_14(ver)) {
        snprintf(eb, ec, "SDL2 version %u.%u.%u is older than required 2.0.14",
                 (unsigned)ver.major, (unsigned)ver.minor, (unsigned)ver.patch);
        b24_sdl2_unload(out);
        return false;
    }

#define B24_SYM(field, sym_name) \
    do { \
        if (!load_sym(handle, sym_name, &out->field, eb, ec)) { \
            b24_sdl2_unload(out); \
            return false; \
        } \
    } while (0)

    B24_SYM(Init, "SDL_Init");
    B24_SYM(InitSubSystem, "SDL_InitSubSystem");
    B24_SYM(QuitSubSystem, "SDL_QuitSubSystem");
    B24_SYM(WasInit, "SDL_WasInit");
    B24_SYM(Quit, "SDL_Quit");
    B24_SYM(GetError, "SDL_GetError");

    B24_SYM(GetPerformanceCounter, "SDL_GetPerformanceCounter");
    B24_SYM(GetPerformanceFrequency, "SDL_GetPerformanceFrequency");
    B24_SYM(Delay, "SDL_Delay");

    B24_SYM(CreateWindow, "SDL_CreateWindow");
    B24_SYM(DestroyWindow, "SDL_DestroyWindow");
    B24_SYM(SetWindowIcon, "SDL_SetWindowIcon");

    B24_SYM(CreateRenderer, "SDL_CreateRenderer");
    B24_SYM(CreateSoftwareRenderer, "SDL_CreateSoftwareRenderer");
    B24_SYM(DestroyRenderer, "SDL_DestroyRenderer");
    B24_SYM(RenderSetLogicalSize, "SDL_RenderSetLogicalSize");
    B24_SYM(SetRenderDrawColor, "SDL_SetRenderDrawColor");
    B24_SYM(SetRenderDrawBlendMode, "SDL_SetRenderDrawBlendMode");
    B24_SYM(RenderClear, "SDL_RenderClear");
    B24_SYM(RenderPresent, "SDL_RenderPresent");
    B24_SYM(RenderFillRect, "SDL_RenderFillRect");
    B24_SYM(RenderDrawRect, "SDL_RenderDrawRect");
    B24_SYM(RenderDrawLine, "SDL_RenderDrawLine");
    B24_SYM(RenderCopy, "SDL_RenderCopy");
    B24_SYM(RenderCopyEx, "SDL_RenderCopyEx");
    B24_SYM(RenderReadPixels, "SDL_RenderReadPixels");

    B24_SYM(CreateTexture, "SDL_CreateTexture");
    B24_SYM(DestroyTexture, "SDL_DestroyTexture");
    B24_SYM(UpdateTexture, "SDL_UpdateTexture");
    B24_SYM(SetTextureBlendMode, "SDL_SetTextureBlendMode");
    B24_SYM(SetTextureAlphaMod, "SDL_SetTextureAlphaMod");
    B24_SYM(SetTextureColorMod, "SDL_SetTextureColorMod");

    B24_SYM(CreateRGBSurfaceWithFormat, "SDL_CreateRGBSurfaceWithFormat");
    B24_SYM(CreateRGBSurfaceWithFormatFrom, "SDL_CreateRGBSurfaceWithFormatFrom");
    B24_SYM(FreeSurface, "SDL_FreeSurface");

    B24_SYM(PollEvent, "SDL_PollEvent");
    B24_SYM(PushEvent, "SDL_PushEvent");
    B24_SYM(StartTextInput, "SDL_StartTextInput");
    B24_SYM(StopTextInput, "SDL_StopTextInput");

    B24_SYM(OpenAudioDevice, "SDL_OpenAudioDevice");
    B24_SYM(PauseAudioDevice, "SDL_PauseAudioDevice");
    B24_SYM(CloseAudioDevice, "SDL_CloseAudioDevice");
    B24_SYM(LockAudioDevice, "SDL_LockAudioDevice");
    B24_SYM(UnlockAudioDevice, "SDL_UnlockAudioDevice");

#undef B24_SYM
    return true;
}

void b24_sdl2_unload(B24Sdl2 *sdl) {
    if (!sdl) return;
    void *h = sdl->dl_handle;
    memset(sdl, 0, sizeof(*sdl));
    if (h) {
        dlclose(h);
    }
}

#else /* B24_SDL2_DYNAMIC == 0 (direct-link host native build) */

#include <SDL.h>

/* Thin type-safe shims where opaque B24Sdl* types wrap SDL_* pointers */
static void wrap_get_version(B24SdlVersion *ver) {
    SDL_version v;
    SDL_GetVersion(&v);
    ver->major = v.major;
    ver->minor = v.minor;
    ver->patch = v.patch;
}

static B24SdlWindow *wrap_create_window(const char *t, int x, int y, int w, int h, uint32_t f) {
    return (B24SdlWindow *)SDL_CreateWindow(t, x, y, w, h, f);
}
static void wrap_destroy_window(B24SdlWindow *w) { SDL_DestroyWindow((SDL_Window *)w); }
static void wrap_set_window_icon(B24SdlWindow *w, B24SdlSurface *s) { SDL_SetWindowIcon((SDL_Window *)w, (SDL_Surface *)s); }

static B24SdlRenderer *wrap_create_renderer(B24SdlWindow *w, int idx, uint32_t f) {
    return (B24SdlRenderer *)SDL_CreateRenderer((SDL_Window *)w, idx, f);
}
static B24SdlRenderer *wrap_create_sw_renderer(B24SdlSurface *s) {
    return (B24SdlRenderer *)SDL_CreateSoftwareRenderer((SDL_Surface *)s);
}
static void wrap_destroy_renderer(B24SdlRenderer *r) { SDL_DestroyRenderer((SDL_Renderer *)r); }
static int wrap_render_set_logical_size(B24SdlRenderer *r, int w, int h) { return SDL_RenderSetLogicalSize((SDL_Renderer *)r, w, h); }
static int wrap_set_render_draw_color(B24SdlRenderer *r, uint8_t cr, uint8_t g, uint8_t b, uint8_t a) { return SDL_SetRenderDrawColor((SDL_Renderer *)r, cr, g, b, a); }
static int wrap_set_render_draw_blend_mode(B24SdlRenderer *r, int m) { return SDL_SetRenderDrawBlendMode((SDL_Renderer *)r, (SDL_BlendMode)m); }
static int wrap_render_clear(B24SdlRenderer *r) { return SDL_RenderClear((SDL_Renderer *)r); }
static void wrap_render_present(B24SdlRenderer *r) { SDL_RenderPresent((SDL_Renderer *)r); }
static int wrap_render_fill_rect(B24SdlRenderer *r, const B24SdlRect *rc) { return SDL_RenderFillRect((SDL_Renderer *)r, (const SDL_Rect *)rc); }
static int wrap_render_draw_rect(B24SdlRenderer *r, const B24SdlRect *rc) { return SDL_RenderDrawRect((SDL_Renderer *)r, (const SDL_Rect *)rc); }
static int wrap_render_draw_line(B24SdlRenderer *r, int x1, int y1, int x2, int y2) { return SDL_RenderDrawLine((SDL_Renderer *)r, x1, y1, x2, y2); }
static int wrap_render_copy(B24SdlRenderer *r, B24SdlTexture *t, const B24SdlRect *s, const B24SdlRect *d) {
    return SDL_RenderCopy((SDL_Renderer *)r, (SDL_Texture *)t, (const SDL_Rect *)s, (const SDL_Rect *)d);
}
static int wrap_render_copy_ex(B24SdlRenderer *r, B24SdlTexture *t, const B24SdlRect *s, const B24SdlRect *d, double a, const B24SdlPoint *c, int fl) {
    return SDL_RenderCopyEx((SDL_Renderer *)r, (SDL_Texture *)t, (const SDL_Rect *)s, (const SDL_Rect *)d, a, (const SDL_Point *)c, (SDL_RendererFlip)fl);
}
static int wrap_render_read_pixels(B24SdlRenderer *r, const B24SdlRect *rc, uint32_t fmt, void *px, int pitch) {
    return SDL_RenderReadPixels((SDL_Renderer *)r, (const SDL_Rect *)rc, fmt, px, pitch);
}

static B24SdlTexture *wrap_create_texture(B24SdlRenderer *r, uint32_t fmt, int acc, int w, int h) {
    return (B24SdlTexture *)SDL_CreateTexture((SDL_Renderer *)r, fmt, acc, w, h);
}
static void wrap_destroy_texture(B24SdlTexture *t) { SDL_DestroyTexture((SDL_Texture *)t); }
static int wrap_update_texture(B24SdlTexture *t, const B24SdlRect *rc, const void *px, int pitch) {
    return SDL_UpdateTexture((SDL_Texture *)t, (const SDL_Rect *)rc, px, pitch);
}
static int wrap_set_texture_blend_mode(B24SdlTexture *t, int m) { return SDL_SetTextureBlendMode((SDL_Texture *)t, (SDL_BlendMode)m); }
static int wrap_set_texture_alpha_mod(B24SdlTexture *t, uint8_t a) { return SDL_SetTextureAlphaMod((SDL_Texture *)t, a); }
static int wrap_set_texture_color_mod(B24SdlTexture *t, uint8_t r, uint8_t g, uint8_t b) { return SDL_SetTextureColorMod((SDL_Texture *)t, r, g, b); }

static B24SdlSurface *wrap_create_rgb_surface(uint32_t f, int w, int h, int d, uint32_t fmt) {
    return (B24SdlSurface *)SDL_CreateRGBSurfaceWithFormat(f, w, h, d, fmt);
}
static B24SdlSurface *wrap_create_rgb_surface_from(void *px, int w, int h, int d, int p, uint32_t fmt) {
    return (B24SdlSurface *)SDL_CreateRGBSurfaceWithFormatFrom(px, w, h, d, p, fmt);
}
static void wrap_free_surface(B24SdlSurface *s) { SDL_FreeSurface((SDL_Surface *)s); }

static int wrap_poll_event(B24SdlEvent *ev) { return SDL_PollEvent((SDL_Event *)ev); }
static int wrap_push_event(B24SdlEvent *ev) { return SDL_PushEvent((SDL_Event *)ev); }

static B24SdlAudioDeviceID wrap_open_audio(const char *dev, int iscap, const B24SdlAudioSpec *des, B24SdlAudioSpec *obt, int chg) {
    return SDL_OpenAudioDevice(dev, iscap, (const SDL_AudioSpec *)des, (SDL_AudioSpec *)obt, chg);
}

bool b24_sdl2_load(B24Sdl2 *out, char *err_buf, size_t err_buf_size) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (err_buf && err_buf_size > 0) err_buf[0] = '\0';

    B24SdlVersion ver = {0, 0, 0};
    wrap_get_version(&ver);
    out->loaded_version = ver;
    if (!is_sdl_version_at_least_2_0_14(ver)) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "SDL2 version %u.%u.%u < 2.0.14",
                     (unsigned)ver.major, (unsigned)ver.minor, (unsigned)ver.patch);
        }
        return false;
    }

    out->Init = SDL_Init;
    out->InitSubSystem = SDL_InitSubSystem;
    out->QuitSubSystem = SDL_QuitSubSystem;
    out->WasInit = SDL_WasInit;
    out->Quit = SDL_Quit;
    out->GetError = SDL_GetError;
    out->GetVersion = wrap_get_version;

    out->GetPerformanceCounter = SDL_GetPerformanceCounter;
    out->GetPerformanceFrequency = SDL_GetPerformanceFrequency;
    out->Delay = SDL_Delay;

    out->CreateWindow = wrap_create_window;
    out->DestroyWindow = wrap_destroy_window;
    out->SetWindowIcon = wrap_set_window_icon;

    out->CreateRenderer = wrap_create_renderer;
    out->CreateSoftwareRenderer = wrap_create_sw_renderer;
    out->DestroyRenderer = wrap_destroy_renderer;
    out->RenderSetLogicalSize = wrap_render_set_logical_size;
    out->SetRenderDrawColor = wrap_set_render_draw_color;
    out->SetRenderDrawBlendMode = wrap_set_render_draw_blend_mode;
    out->RenderClear = wrap_render_clear;
    out->RenderPresent = wrap_render_present;
    out->RenderFillRect = wrap_render_fill_rect;
    out->RenderDrawRect = wrap_render_draw_rect;
    out->RenderDrawLine = wrap_render_draw_line;
    out->RenderCopy = wrap_render_copy;
    out->RenderCopyEx = wrap_render_copy_ex;
    out->RenderReadPixels = wrap_render_read_pixels;

    out->CreateTexture = wrap_create_texture;
    out->DestroyTexture = wrap_destroy_texture;
    out->UpdateTexture = wrap_update_texture;
    out->SetTextureBlendMode = wrap_set_texture_blend_mode;
    out->SetTextureAlphaMod = wrap_set_texture_alpha_mod;
    out->SetTextureColorMod = wrap_set_texture_color_mod;

    out->CreateRGBSurfaceWithFormat = wrap_create_rgb_surface;
    out->CreateRGBSurfaceWithFormatFrom = wrap_create_rgb_surface_from;
    out->FreeSurface = wrap_free_surface;

    out->PollEvent = wrap_poll_event;
    out->PushEvent = wrap_push_event;
    out->StartTextInput = SDL_StartTextInput;
    out->StopTextInput = SDL_StopTextInput;

    out->OpenAudioDevice = wrap_open_audio;
    out->PauseAudioDevice = SDL_PauseAudioDevice;
    out->CloseAudioDevice = SDL_CloseAudioDevice;
    out->LockAudioDevice = SDL_LockAudioDevice;
    out->UnlockAudioDevice = SDL_UnlockAudioDevice;
    return true;
}

void b24_sdl2_unload(B24Sdl2 *sdl) {
    if (!sdl) return;
    memset(sdl, 0, sizeof(*sdl));
}

#endif
