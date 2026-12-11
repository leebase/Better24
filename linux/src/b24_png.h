#ifndef B24_PNG_H
#define B24_PNG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define B24_PNG_MAX_DIM 4096u
#define B24_PNG_MAX_PIXELS 16777216ULL
#define B24_PNG_MAX_INPUT_BYTES (64ULL * 1024ULL * 1024ULL)
#define B24_PNG_MAX_CHUNKS 4096u

typedef enum {
    B24_PNG_OK = 0,
    B24_PNG_ERR_INVALID_ARG,
    B24_PNG_ERR_TOO_LARGE,
    B24_PNG_ERR_BAD_SIG,
    B24_PNG_ERR_TRUNCATED,
    B24_PNG_ERR_CRC,
    B24_PNG_ERR_BAD_CHUNK_ORDER,
    B24_PNG_ERR_UNKNOWN_CRITICAL_CHUNK,
    B24_PNG_ERR_UNSUPPORTED_FORMAT,
    B24_PNG_ERR_BAD_ZLIB,
    B24_PNG_ERR_BAD_DEFLATE,
    B24_PNG_ERR_ADLER32,
    B24_PNG_ERR_BAD_FILTER,
    B24_PNG_ERR_OOM,
    B24_PNG_ERR_IO
} B24PngError;

const char *b24_png_error_str(B24PngError err);

typedef struct {
    uint32_t width;
    uint32_t height;
    uint8_t *rgba; /* width * height * 4 bytes, owned by caller */
} B24PngImage;

void b24_png_image_free(B24PngImage *img);

B24PngError b24_png_decode_rgba8(const uint8_t *data, size_t len, B24PngImage *out);
B24PngError b24_png_load_rgba8(const char *path, B24PngImage *out);

B24PngError b24_png_encode_rgba8(
    uint32_t width,
    uint32_t height,
    const uint8_t *rgba,
    uint8_t **out_data,
    size_t *out_len
);
B24PngError b24_png_save_rgba8(
    const char *path,
    uint32_t width,
    uint32_t height,
    const uint8_t *rgba
);

#ifdef __cplusplus
}
#endif

#endif /* B24_PNG_H */
