#ifndef B24_SDL2_LOADER_H
#define B24_SDL2_LOADER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Strictly SDL 2.0.14 ABI-pinned definitions (little-endian x86_64 / arm64). */

#define BS_SDL_INIT_TIMER   0x00000001u
#define BS_SDL_INIT_AUDIO   0x00000010u
#define BS_SDL_INIT_VIDEO   0x00000020u
#define BS_SDL_INIT_EVENTS  0x00004000u

#define BS_SDL_PIXELFORMAT_RGBA32 0x16762004u

#define BS_SDL_WINDOWPOS_CENTERED 0x2FFF0000u
#define BS_SDL_WINDOW_SHOWN       0x00000004u
#define BS_SDL_WINDOW_RESIZABLE   0x00000020u

#define BS_SDL_RENDERER_SOFTWARE    0x00000001u
#define BS_SDL_RENDERER_ACCELERATED 0x00000002u
#define BS_SDL_RENDERER_PRESENTVSYNC 0x00000004u

#define BS_SDL_TEXTUREACCESS_STATIC    0
#define BS_SDL_TEXTUREACCESS_STREAMING 1

#define BS_SDL_BLENDMODE_NONE  0
#define BS_SDL_BLENDMODE_BLEND 1

#define BS_SDL_QUIT            0x100u
#define BS_SDL_WINDOWEVENT     0x200u
#define BS_SDL_KEYDOWN         0x300u
#define BS_SDL_KEYUP           0x301u
#define BS_SDL_TEXTINPUT       0x303u
#define BS_SDL_MOUSEMOTION     0x400u
#define BS_SDL_MOUSEBUTTONDOWN 0x401u
#define BS_SDL_MOUSEBUTTONUP   0x402u
#define BS_SDL_MOUSEWHEEL      0x403u

#define BS_SDL_WINDOWEVENT_SIZE_CHANGED 6u
#define BS_SDL_WINDOWEVENT_FOCUS_GAINED 12u
#define BS_SDL_WINDOWEVENT_FOCUS_LOST   13u

#define BS_SDL_BUTTON_LEFT 1u

#define BS_SDL_AUDIO_S16LSB 0x8010u

#define BS_KMOD_LCTRL 0x0040u
#define BS_KMOD_RCTRL 0x0080u
#define BS_KMOD_CTRL  (BS_KMOD_LCTRL | BS_KMOD_RCTRL)

#define BS_SDLK_BACKSPACE 8
#define BS_SDLK_TAB       9
#define BS_SDLK_RETURN    13
#define BS_SDLK_ESCAPE    27
#define BS_SDLK_SPACE     ' '
#define BS_SDLK_1         '1'
#define BS_SDLK_2         '2'
#define BS_SDLK_3         '3'
#define BS_SDLK_4         '4'
#define BS_SDLK_e         'e'
#define BS_SDLK_h         'h'
#define BS_SDLK_i         'i'
#define BS_SDLK_m         'm'
#define BS_SDLK_n         'n'
#define BS_SDLK_p         'p'
#define BS_SDLK_q         'q'
#define BS_SDLK_r         'r'
#define BS_SDLK_z         'z'
#define BS_SDLK_PLUS      '+'
#define BS_SDLK_MINUS     '-'
#define BS_SDLK_ASTERISK  '*'
#define BS_SDLK_SLASH     '/'
#define BS_SDLK_KP_DIVIDE   0x40000054
#define BS_SDLK_KP_MULTIPLY 0x40000055
#define BS_SDLK_KP_MINUS    0x40000056
#define BS_SDLK_KP_PLUS     0x40000057
#define BS_SDLK_KP_ENTER    0x40000058

typedef struct {
    uint8_t major;
    uint8_t minor;
    uint8_t patch;
} B24SdlVersion;

typedef struct {
    int x;
    int y;
    int w;
    int h;
} B24SdlRect;

typedef struct {
    int x;
    int y;
} B24SdlPoint;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} B24SdlColor;

typedef struct {
    int32_t scancode;
    int32_t sym;
    uint16_t mod;
    uint32_t unused;
} B24SdlKeysym;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint8_t event;
    uint8_t padding1;
    uint8_t padding2;
    uint8_t padding3;
    int32_t data1;
    int32_t data2;
} B24SdlWindowEvent;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint8_t state;
    uint8_t repeat;
    uint8_t padding2;
    uint8_t padding3;
    B24SdlKeysym keysym;
} B24SdlKeyboardEvent;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    char text[32];
} B24SdlTextInputEvent;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint32_t which;
    uint32_t state;
    int32_t x;
    int32_t y;
    int32_t xrel;
    int32_t yrel;
} B24SdlMouseMotionEvent;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint32_t which;
    uint8_t button;
    uint8_t state;
    uint8_t clicks;
    uint8_t padding1;
    int32_t x;
    int32_t y;
} B24SdlMouseButtonEvent;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint32_t which;
    int32_t x;
    int32_t y;
    uint32_t direction;
    float preciseX;
    float preciseY;
    int32_t mouseX;
    int32_t mouseY;
} B24SdlMouseWheelEvent;

typedef union {
    uint32_t type;
    B24SdlWindowEvent window;
    B24SdlKeyboardEvent key;
    B24SdlTextInputEvent text;
    B24SdlMouseMotionEvent motion;
    B24SdlMouseButtonEvent button;
    B24SdlMouseWheelEvent wheel;
    uint8_t padding[56];
} B24SdlEvent;

_Static_assert(sizeof(B24SdlEvent) == 56, "SDL_Event ABI size must be 56 bytes");

typedef void (*B24SdlAudioCallback)(void *userdata, uint8_t *stream, int len);

typedef struct {
    int freq;
    uint16_t format;
    uint8_t channels;
    uint8_t silence;
    uint16_t samples;
    uint16_t padding;
    uint32_t size;
    B24SdlAudioCallback callback;
    void *userdata;
} B24SdlAudioSpec;

typedef struct B24SdlWindow B24SdlWindow;
typedef struct B24SdlRenderer B24SdlRenderer;
typedef struct B24SdlTexture B24SdlTexture;
typedef struct B24SdlSurface B24SdlSurface;
typedef uint32_t B24SdlAudioDeviceID;

typedef struct {
    void *dl_handle;
    B24SdlVersion loaded_version;

    int (*Init)(uint32_t flags);
    int (*InitSubSystem)(uint32_t flags);
    void (*QuitSubSystem)(uint32_t flags);
    uint32_t (*WasInit)(uint32_t flags);
    void (*Quit)(void);
    const char *(*GetError)(void);
    void (*GetVersion)(B24SdlVersion *ver);

    uint64_t (*GetPerformanceCounter)(void);
    uint64_t (*GetPerformanceFrequency)(void);
    void (*Delay)(uint32_t ms);

    B24SdlWindow *(*CreateWindow)(const char *title, int x, int y, int w, int h, uint32_t flags);
    void (*DestroyWindow)(B24SdlWindow *window);
    void (*SetWindowIcon)(B24SdlWindow *window, B24SdlSurface *icon);

    B24SdlRenderer *(*CreateRenderer)(B24SdlWindow *window, int index, uint32_t flags);
    B24SdlRenderer *(*CreateSoftwareRenderer)(B24SdlSurface *surface);
    void (*DestroyRenderer)(B24SdlRenderer *renderer);
    int (*RenderSetLogicalSize)(B24SdlRenderer *renderer, int w, int h);
    int (*SetRenderDrawColor)(B24SdlRenderer *renderer, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    int (*SetRenderDrawBlendMode)(B24SdlRenderer *renderer, int blendMode);
    int (*RenderClear)(B24SdlRenderer *renderer);
    void (*RenderPresent)(B24SdlRenderer *renderer);
    int (*RenderFillRect)(B24SdlRenderer *renderer, const B24SdlRect *rect);
    int (*RenderDrawRect)(B24SdlRenderer *renderer, const B24SdlRect *rect);
    int (*RenderDrawLine)(B24SdlRenderer *renderer, int x1, int y1, int x2, int y2);
    int (*RenderCopy)(B24SdlRenderer *renderer, B24SdlTexture *texture, const B24SdlRect *srcrect, const B24SdlRect *dstrect);
    int (*RenderCopyEx)(B24SdlRenderer *renderer, B24SdlTexture *texture, const B24SdlRect *srcrect, const B24SdlRect *dstrect, double angle, const B24SdlPoint *center, int flip);
    int (*RenderReadPixels)(B24SdlRenderer *renderer, const B24SdlRect *rect, uint32_t format, void *pixels, int pitch);

    B24SdlTexture *(*CreateTexture)(B24SdlRenderer *renderer, uint32_t format, int access, int w, int h);
    void (*DestroyTexture)(B24SdlTexture *texture);
    int (*UpdateTexture)(B24SdlTexture *texture, const B24SdlRect *rect, const void *pixels, int pitch);
    int (*SetTextureBlendMode)(B24SdlTexture *texture, int blendMode);
    int (*SetTextureAlphaMod)(B24SdlTexture *texture, uint8_t alpha);
    int (*SetTextureColorMod)(B24SdlTexture *texture, uint8_t r, uint8_t g, uint8_t b);

    B24SdlSurface *(*CreateRGBSurfaceWithFormat)(uint32_t flags, int width, int height, int depth, uint32_t format);
    B24SdlSurface *(*CreateRGBSurfaceWithFormatFrom)(void *pixels, int width, int height, int depth, int pitch, uint32_t format);
    void (*FreeSurface)(B24SdlSurface *surface);

    int (*PollEvent)(B24SdlEvent *event);
    int (*PushEvent)(B24SdlEvent *event);
    void (*StartTextInput)(void);
    void (*StopTextInput)(void);

    B24SdlAudioDeviceID (*OpenAudioDevice)(const char *device, int iscapture, const B24SdlAudioSpec *desired, B24SdlAudioSpec *obtained, int allowed_changes);
    void (*PauseAudioDevice)(B24SdlAudioDeviceID dev, int pause_on);
    void (*CloseAudioDevice)(B24SdlAudioDeviceID dev);
    void (*LockAudioDevice)(B24SdlAudioDeviceID dev);
    void (*UnlockAudioDevice)(B24SdlAudioDeviceID dev);
} B24Sdl2;

bool b24_sdl2_load(B24Sdl2 *out, char *err_buf, size_t err_buf_size);
void b24_sdl2_unload(B24Sdl2 *sdl);

#ifdef __cplusplus
}
#endif

#endif /* B24_SDL2_LOADER_H */
