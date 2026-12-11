#define _POSIX_C_SOURCE 200809L
#include "b24_sdl2_loader.h"

#include <SDL.h>
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Compile-time ABI parity assertions against real <SDL.h> */
_Static_assert(sizeof(B24SdlVersion) == sizeof(SDL_version), "SDL_version size mismatch");
_Static_assert(sizeof(B24SdlRect) == sizeof(SDL_Rect), "SDL_Rect size mismatch");
_Static_assert(sizeof(B24SdlPoint) == sizeof(SDL_Point), "SDL_Point size mismatch");
_Static_assert(sizeof(B24SdlColor) == sizeof(SDL_Color), "SDL_Color size mismatch");
_Static_assert(sizeof(B24SdlKeysym) == sizeof(SDL_Keysym), "SDL_Keysym size mismatch");
_Static_assert(offsetof(B24SdlKeysym, sym) == offsetof(SDL_Keysym, sym), "Keysym.sym offset");
_Static_assert(offsetof(B24SdlKeysym, mod) == offsetof(SDL_Keysym, mod), "Keysym.mod offset");
_Static_assert(sizeof(B24SdlKeyboardEvent) == sizeof(SDL_KeyboardEvent), "SDL_KeyboardEvent size");
_Static_assert(offsetof(B24SdlKeyboardEvent, keysym) == offsetof(SDL_KeyboardEvent, keysym), "KeyboardEvent.keysym");
_Static_assert(offsetof(B24SdlKeyboardEvent, repeat) == offsetof(SDL_KeyboardEvent, repeat), "KeyboardEvent.repeat");
_Static_assert(sizeof(B24SdlMouseButtonEvent) == sizeof(SDL_MouseButtonEvent), "MouseButtonEvent size");
_Static_assert(offsetof(B24SdlMouseButtonEvent, x) == offsetof(SDL_MouseButtonEvent, x), "MouseButton.x");
_Static_assert(offsetof(B24SdlMouseButtonEvent, y) == offsetof(SDL_MouseButtonEvent, y), "MouseButton.y");
_Static_assert(offsetof(B24SdlMouseButtonEvent, button) == offsetof(SDL_MouseButtonEvent, button), "MouseButton.button");
_Static_assert(sizeof(B24SdlMouseMotionEvent) == sizeof(SDL_MouseMotionEvent), "MouseMotion size");
_Static_assert(sizeof(B24SdlMouseWheelEvent) == sizeof(SDL_MouseWheelEvent), "MouseWheel size");
_Static_assert(offsetof(B24SdlMouseWheelEvent, y) == offsetof(SDL_MouseWheelEvent, y), "MouseWheel.y");
_Static_assert(sizeof(B24SdlWindowEvent) == sizeof(SDL_WindowEvent), "WindowEvent size");
_Static_assert(offsetof(B24SdlWindowEvent, event) == offsetof(SDL_WindowEvent, event), "WindowEvent.event");
_Static_assert(sizeof(B24SdlTextInputEvent) == sizeof(SDL_TextInputEvent), "TextInputEvent size");
_Static_assert(offsetof(B24SdlTextInputEvent, text) == offsetof(SDL_TextInputEvent, text), "TextInput.text");
_Static_assert(sizeof(B24SdlEvent) == sizeof(SDL_Event), "SDL_Event size");
_Static_assert(sizeof(B24SdlAudioSpec) == sizeof(SDL_AudioSpec), "SDL_AudioSpec size");
_Static_assert(offsetof(B24SdlAudioSpec, callback) == offsetof(SDL_AudioSpec, callback), "AudioSpec.callback");
_Static_assert(offsetof(B24SdlAudioSpec, userdata) == offsetof(SDL_AudioSpec, userdata), "AudioSpec.userdata");

_Static_assert(BS_SDL_INIT_EVENTS == SDL_INIT_EVENTS, "SDL_INIT_EVENTS mismatch");
_Static_assert(BS_SDL_INIT_VIDEO == SDL_INIT_VIDEO, "SDL_INIT_VIDEO mismatch");
_Static_assert(BS_SDL_INIT_AUDIO == SDL_INIT_AUDIO, "SDL_INIT_AUDIO mismatch");
_Static_assert(BS_SDL_PIXELFORMAT_RGBA32 == SDL_PIXELFORMAT_RGBA32, "SDL_PIXELFORMAT_RGBA32 mismatch");
_Static_assert(BS_SDL_QUIT == SDL_QUIT, "SDL_QUIT mismatch");
_Static_assert(BS_SDL_KEYDOWN == SDL_KEYDOWN, "SDL_KEYDOWN mismatch");
_Static_assert(BS_SDL_MOUSEBUTTONDOWN == SDL_MOUSEBUTTONDOWN, "SDL_MOUSEBUTTONDOWN mismatch");
_Static_assert(BS_SDL_MOUSEWHEEL == SDL_MOUSEWHEEL, "SDL_MOUSEWHEEL mismatch");
_Static_assert(BS_SDL_AUDIO_S16LSB == AUDIO_S16LSB, "AUDIO_S16LSB mismatch");
_Static_assert(BS_KMOD_CTRL == KMOD_CTRL, "KMOD_CTRL mismatch");

static void build_dummy_lib(const char *c_path, const char *so_path, const char *c_src) {
    FILE *fp = fopen(c_path, "wb");
    assert(fp != NULL);
    fputs(c_src, fp);
    fclose(fp);
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s -shared -fPIC %s -o %s",
             getenv("CC") ? getenv("CC") : "cc", c_path, so_path);
    assert(system(cmd) == 0);
}

int main(void) {
    B24Sdl2 sdl;
    char err[512];

    /* 1. Missing library diagnostic */
    setenv("B24_SDL2_LIB", "/nonexistent/path/libSDL2-missing.so", 1);
    assert(!b24_sdl2_load(&sdl, err, sizeof(err)));
    assert(strstr(err, "Failed to load SDL2 library") != NULL);

    /* 2. Below 2.0.14 version diagnostic */
    const char *old_c = "build/_dummy_sdl_old.c";
    const char *old_so = "build/_dummy_sdl_old.so";
    build_dummy_lib(
        old_c, old_so,
        "#include <stdint.h>\n"
        "typedef struct { uint8_t major, minor, patch; } V;\n"
        "void SDL_GetVersion(V *v) { v->major = 2; v->minor = 0; v->patch = 12; }\n"
    );
    setenv("B24_SDL2_LIB", old_so, 1);
    assert(!b24_sdl2_load(&sdl, err, sizeof(err)));
    assert(strstr(err, "2.0.12") != NULL && strstr(err, "2.0.14") != NULL);
    remove(old_c);
    remove(old_so);

    /* 3. Missing symbol diagnostic */
    const char *sym_c = "build/_dummy_sdl_sym.c";
    const char *sym_so = "build/_dummy_sdl_sym.so";
    build_dummy_lib(
        sym_c, sym_so,
        "#include <stdint.h>\n"
        "typedef struct { uint8_t major, minor, patch; } V;\n"
        "void SDL_GetVersion(V *v) { v->major = 2; v->minor = 0; v->patch = 14; }\n"
    );
    setenv("B24_SDL2_LIB", sym_so, 1);
    assert(!b24_sdl2_load(&sdl, err, sizeof(err)));
    assert(strstr(err, "SDL_Init") != NULL);
    remove(sym_c);
    remove(sym_so);

    /* 4. Real dynamic SDL2 load + synthetic event round-trip */
    unsetenv("B24_SDL2_LIB");
    if (!b24_sdl2_load(&sdl, err, sizeof(err))) {
        fprintf(stderr, "Real SDL2 load failed: %s\n", err);
        return 1;
    }
    assert(sdl.Init(BS_SDL_INIT_EVENTS) == 0);
    assert(sdl.WasInit(BS_SDL_INIT_VIDEO | BS_SDL_INIT_AUDIO) == 0);
    assert(sdl.WasInit(BS_SDL_INIT_EVENTS) == BS_SDL_INIT_EVENTS);

    uint64_t freq = sdl.GetPerformanceFrequency();
    uint64_t t0 = sdl.GetPerformanceCounter();
    assert(freq > 0 && t0 > 0);

    B24SdlEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_KEYDOWN;
    ev.key.state = 1;
    ev.key.repeat = 0;
    ev.key.keysym.sym = BS_SDLK_q;
    ev.key.keysym.mod = BS_KMOD_LCTRL;
    assert(sdl.PushEvent(&ev) == 1);

    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEBUTTONDOWN;
    ev.button.button = BS_SDL_BUTTON_LEFT;
    ev.button.state = 1;
    ev.button.x = 321;
    ev.button.y = 654;
    assert(sdl.PushEvent(&ev) == 1);

    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEWHEEL;
    ev.wheel.y = -2;
    assert(sdl.PushEvent(&ev) == 1);

    bool saw_key = false, saw_btn = false, saw_wheel = false;
    B24SdlEvent out;
    while (sdl.PollEvent(&out) == 1) {
        if (out.type == BS_SDL_KEYDOWN && out.key.keysym.sym == BS_SDLK_q &&
            (out.key.keysym.mod & BS_KMOD_CTRL)) {
            saw_key = true;
        } else if (out.type == BS_SDL_MOUSEBUTTONDOWN && out.button.x == 321 && out.button.y == 654) {
            saw_btn = true;
        } else if (out.type == BS_SDL_MOUSEWHEEL && out.wheel.y == -2) {
            saw_wheel = true;
        }
    }
    assert(saw_key && saw_btn && saw_wheel);

    B24SdlVersion ver = sdl.loaded_version;
    sdl.Quit();
    b24_sdl2_unload(&sdl);
    printf("test_sdl2_abi PASS (loaded SDL %u.%u.%u via dlopen, ABI offsets verified)\n",
           (unsigned)ver.major,
           (unsigned)ver.minor,
           (unsigned)ver.patch);
    return 0;
}
