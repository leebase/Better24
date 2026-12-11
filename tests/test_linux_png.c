#include "b24_png.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static uint32_t test_crc32(const uint8_t *buf, size_t len) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        c ^= buf[i];
        for (int k = 0; k < 8; k++) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
    }
    return c ^ 0xFFFFFFFFu;
}

static uint32_t test_adler32(const uint8_t *buf, size_t len) {
    uint32_t s1 = 1u, s2 = 0u;
    for (size_t i = 0; i < len; i++) {
        s1 = (s1 + buf[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    return (s2 << 16) | s1;
}

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} Buf;

static void buf_append(Buf *b, const void *src, size_t n) {
    if (b->len + n > b->cap) {
        size_t nc = b->cap == 0 ? 1024 : b->cap * 2;
        while (nc < b->len + n) nc *= 2;
        uint8_t *nd = (uint8_t *)realloc(b->data, nc);
        assert(nd != NULL);
        b->data = nd;
        b->cap = nc;
    }
    if (n > 0) memcpy(b->data + b->len, src, n);
    b->len += n;
}

static void buf_chunk(Buf *b, const char type[4], const uint8_t *payload, uint32_t plen) {
    uint8_t hdr[8];
    write_be32(hdr, plen);
    memcpy(hdr + 4, type, 4);
    buf_append(b, hdr, 8);
    if (plen > 0) buf_append(b, payload, plen);
    uint32_t crc = test_crc32(b->data + b->len - plen - 4, (size_t)plen + 4);
    uint8_t crc_be[4];
    write_be32(crc_be, crc);
    buf_append(b, crc_be, 4);
}

static void build_ihdr(uint8_t ihdr[13], uint32_t w, uint32_t h, uint8_t bd, uint8_t ct, uint8_t il) {
    write_be32(ihdr, w);
    write_be32(ihdr + 4, h);
    ihdr[8] = bd;
    ihdr[9] = ct;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = il;
}

static void test_roundtrip_and_filters(void) {
    const uint32_t w = 8, h = 6;
    uint8_t pixels[8 * 6 * 4];
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            size_t idx = ((size_t)y * w + x) * 4u;
            pixels[idx + 0] = (uint8_t)(x * 31u + y * 17u);
            pixels[idx + 1] = (uint8_t)(y * 41u + 13u);
            pixels[idx + 2] = (uint8_t)((x ^ y) * 29u);
            pixels[idx + 3] = (uint8_t)(200u + ((x + y) & 0x37u));
        }
    }

    uint8_t *enc = NULL;
    size_t enc_len = 0;
    assert(b24_png_encode_rgba8(w, h, pixels, &enc, &enc_len) == B24_PNG_OK);
    B24PngImage dec;
    assert(b24_png_decode_rgba8(enc, enc_len, &dec) == B24_PNG_OK);
    assert(dec.width == w && dec.height == h);
    assert(memcmp(dec.rgba, pixels, sizeof(pixels)) == 0);
    b24_png_image_free(&dec);
    free(enc);

    /* Test all 5 PNG filters (0, 1, 2, 3, 4) across rows + split IDAT through zlib hdr & Adler trailer */
    size_t stride = w * 4u;
    size_t raw_len = (stride + 1u) * h;
    uint8_t *raw = (uint8_t *)malloc(raw_len);
    assert(raw != NULL);
    for (uint32_t y = 0; y < h; y++) {
        uint8_t ftype = (uint8_t)(y % 5u);
        uint8_t *dst = raw + (size_t)y * (stride + 1u);
        const uint8_t *cur = pixels + (size_t)y * stride;
        const uint8_t *prev = (y > 0) ? (pixels + (size_t)(y - 1u) * stride) : NULL;
        dst[0] = ftype;
        for (size_t i = 0; i < stride; i++) {
            uint8_t a = (i >= 4) ? cur[i - 4] : 0;
            uint8_t b = prev ? prev[i] : 0;
            uint8_t c = (prev && i >= 4) ? prev[i - 4] : 0;
            uint8_t pred = 0;
            if (ftype == 1) pred = a;
            else if (ftype == 2) pred = b;
            else if (ftype == 3) pred = (uint8_t)(((int)a + (int)b) >> 1);
            else if (ftype == 4) {
                int p = (int)a + (int)b - (int)c;
                int pa = abs(p - (int)a), pb = abs(p - (int)b), pc = abs(p - (int)c);
                pred = (pa <= pb && pa <= pc) ? a : ((pb <= pc) ? b : c);
            }
            dst[1 + i] = (uint8_t)(cur[i] - pred);
        }
    }

    size_t zlen = 2 + 5 + raw_len + 4;
    uint8_t *zstream = (uint8_t *)malloc(zlen);
    assert(zstream != NULL);
    zstream[0] = 0x78u;
    zstream[1] = 0x01u;
    zstream[2] = 0x01u;
    zstream[3] = (uint8_t)(raw_len & 0xFFu);
    zstream[4] = (uint8_t)((raw_len >> 8) & 0xFFu);
    zstream[5] = (uint8_t)((raw_len ^ 0xFFFFu) & 0xFFu);
    zstream[6] = (uint8_t)(((raw_len ^ 0xFFFFu) >> 8) & 0xFFu);
    memcpy(zstream + 7, raw, raw_len);
    write_be32(zstream + 7 + raw_len, test_adler32(raw, raw_len));
    free(raw);

    /* Build PNG with bKGD ancillary chunk and 1-byte IDAT chunks (splitting zlib header & Adler trailer!) */
    Buf b = {NULL, 0, 0};
    static const uint8_t sig[8] = {0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n'};
    buf_append(&b, sig, 8);
    uint8_t ihdr[13];
    build_ihdr(ihdr, w, h, 8, 6, 0);
    buf_chunk(&b, "IHDR", ihdr, 13);
    uint8_t bkgd[6] = {0, 255, 0, 255, 0, 255};
    buf_chunk(&b, "bKGD", bkgd, 6);
    for (size_t i = 0; i < zlen; i++) {
        buf_chunk(&b, "IDAT", zstream + i, 1);
    }
    uint8_t text_payload[5] = {'t', 'e', 's', 't', 0};
    buf_chunk(&b, "tEXt", text_payload, 5);
    buf_chunk(&b, "IEND", NULL, 0);
    free(zstream);

    assert(b24_png_decode_rgba8(b.data, b.len, &dec) == B24_PNG_OK);
    assert(dec.width == w && dec.height == h);
    assert(memcmp(dec.rgba, pixels, sizeof(pixels)) == 0);
    b24_png_image_free(&dec);
    free(b.data);
}

static void test_malformed_fixtures(void) {
    B24PngImage img;

    /* 1. Bad signature */
    const uint8_t bad_sig[16] = {'N','O','T','A','P','N','G','F','I','L','E','1','2','3','4','5'};
    assert(b24_png_decode_rgba8(bad_sig, sizeof(bad_sig), &img) == B24_PNG_ERR_BAD_SIG);

    /* Valid 1x1 PNG base */
    uint8_t px[4] = {10, 20, 30, 40};
    uint8_t *valid = NULL;
    size_t valid_len = 0;
    assert(b24_png_encode_rgba8(1, 1, px, &valid, &valid_len) == B24_PNG_OK);

    /* 2. Truncated */
    assert(b24_png_decode_rgba8(valid, valid_len - 5, &img) == B24_PNG_ERR_TRUNCATED);

    /* 3. CRC mismatch */
    uint8_t *bad_crc = (uint8_t *)malloc(valid_len);
    memcpy(bad_crc, valid, valid_len);
    bad_crc[valid_len - 1] ^= 0x01u;
    assert(b24_png_decode_rgba8(bad_crc, valid_len, &img) == B24_PNG_ERR_CRC);
    free(bad_crc);

    /* 4. Trailing bytes after IEND */
    uint8_t *trailing = (uint8_t *)malloc(valid_len + 12);
    memcpy(trailing, valid, valid_len);
    memset(trailing + valid_len, 0, 12);
    assert(b24_png_decode_rgba8(trailing, valid_len + 12, &img) == B24_PNG_ERR_BAD_CHUNK_ORDER);
    free(trailing);

    /* 5. Unknown critical chunk */
    Buf bcrit = {NULL, 0, 0};
    static const uint8_t sig[8] = {0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n'};
    buf_append(&bcrit, sig, 8);
    uint8_t ihdr[13];
    build_ihdr(ihdr, 1, 1, 8, 6, 0);
    buf_chunk(&bcrit, "IHDR", ihdr, 13);
    buf_chunk(&bcrit, "CRIT", (const uint8_t *)"x", 1);
    buf_chunk(&bcrit, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bcrit.data, bcrit.len, &img) == B24_PNG_ERR_UNKNOWN_CRITICAL_CHUNK);
    free(bcrit.data);

    /* 6. Non-contiguous IDAT */
    Buf bnon = {NULL, 0, 0};
    buf_append(&bnon, sig, 8);
    buf_chunk(&bnon, "IHDR", ihdr, 13);
    buf_chunk(&bnon, "IDAT", (const uint8_t *)"\x78\x01", 2);
    buf_chunk(&bnon, "tEXt", (const uint8_t *)"a", 1);
    buf_chunk(&bnon, "IDAT", (const uint8_t *)"\x01", 1);
    buf_chunk(&bnon, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bnon.data, bnon.len, &img) == B24_PNG_ERR_BAD_CHUNK_ORDER);
    free(bnon.data);

    /* 7. Oversized dimensions (> 4096 and > 16,777,216 pixels) */
    Buf bdim = {NULL, 0, 0};
    buf_append(&bdim, sig, 8);
    build_ihdr(ihdr, 4097, 1, 8, 6, 0);
    buf_chunk(&bdim, "IHDR", ihdr, 13);
    buf_chunk(&bdim, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bdim.data, bdim.len, &img) == B24_PNG_ERR_TOO_LARGE);
    free(bdim.data);

    Buf bpx = {NULL, 0, 0};
    buf_append(&bpx, sig, 8);
    build_ihdr(ihdr, 4096, 4097, 8, 6, 0);
    buf_chunk(&bpx, "IHDR", ihdr, 13);
    buf_chunk(&bpx, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bpx.data, bpx.len, &img) == B24_PNG_ERR_TOO_LARGE);
    free(bpx.data);

    /* 8. Unsupported color_type / bit_depth / interlace */
    Buf bf = {NULL, 0, 0};
    buf_append(&bf, sig, 8);
    build_ihdr(ihdr, 1, 1, 8, 2, 0);
    buf_chunk(&bf, "IHDR", ihdr, 13);
    buf_chunk(&bf, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bf.data, bf.len, &img) == B24_PNG_ERR_UNSUPPORTED_FORMAT);
    free(bf.data);

    /* 9. Bad zlib FDICT & bad Adler32 & bad filter byte */
    Buf bz = {NULL, 0, 0};
    buf_append(&bz, sig, 8);
    build_ihdr(ihdr, 1, 1, 8, 6, 0);
    buf_chunk(&bz, "IHDR", ihdr, 13);
    uint8_t bad_zlib[15] = {0x78, 0xBB, 0x01, 5, 0, 0xFA, 0xFF, 0, 1, 2, 3, 4, 0, 0, 0};
    buf_chunk(&bz, "IDAT", bad_zlib, sizeof(bad_zlib));
    buf_chunk(&bz, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bz.data, bz.len, &img) == B24_PNG_ERR_BAD_ZLIB);
    free(bz.data);

    Buf badl = {NULL, 0, 0};
    buf_append(&badl, sig, 8);
    buf_chunk(&badl, "IHDR", ihdr, 13);
    uint8_t bad_adler[16] = {0x78, 0x01, 0x01, 5, 0, 0xFA, 0xFF, 0, 1, 2, 3, 4, 0, 0, 0, 1};
    buf_chunk(&badl, "IDAT", bad_adler, sizeof(bad_adler));
    buf_chunk(&badl, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(badl.data, badl.len, &img) == B24_PNG_ERR_ADLER32);
    free(badl.data);

    Buf bflt = {NULL, 0, 0};
    buf_append(&bflt, sig, 8);
    buf_chunk(&bflt, "IHDR", ihdr, 13);
    uint8_t raw_bad_flt[5] = {5, 1, 2, 3, 4};
    uint8_t z_bad_flt[16] = {0x78, 0x01, 0x01, 5, 0, 0xFA, 0xFF, 5, 1, 2, 3, 4, 0, 0, 0, 0};
    write_be32(z_bad_flt + 12, test_adler32(raw_bad_flt, 5));
    buf_chunk(&bflt, "IDAT", z_bad_flt, sizeof(z_bad_flt));
    buf_chunk(&bflt, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bflt.data, bflt.len, &img) == B24_PNG_ERR_BAD_FILTER);
    free(bflt.data);

    /* 10. > 4096 chunks cap */
    Buf bchunks = {NULL, 0, 0};
    buf_append(&bchunks, sig, 8);
    buf_chunk(&bchunks, "IHDR", ihdr, 13);
    for (int i = 0; i < 4098; i++) {
        buf_chunk(&bchunks, "tEXt", (const uint8_t *)"x", 1);
    }
    buf_chunk(&bchunks, "IEND", NULL, 0);
    assert(b24_png_decode_rgba8(bchunks.data, bchunks.len, &img) == B24_PNG_ERR_TOO_LARGE);
    free(bchunks.data);

    free(valid);
}

static uint64_t xorshift64(uint64_t *s) {
    uint64_t x = *s;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *s = x;
    return x * UINT64_C(0x2545F4914F6CDD1D);
}

static void test_fuzz_10000(const char *seed_png_path) {
    FILE *fp = fopen(seed_png_path, "rb");
    assert(fp != NULL);
    fseek(fp, 0, SEEK_END);
    long fsz = ftell(fp);
    assert(fsz > 0 && fsz < 4 * 1024 * 1024);
    fseek(fp, 0, SEEK_SET);
    size_t seed_len = (size_t)fsz;
    uint8_t *seed_buf = (uint8_t *)malloc(seed_len);
    assert(seed_buf != NULL);
    assert(fread(seed_buf, 1, seed_len, fp) == seed_len);
    fclose(fp);

    /* First verify seed decodes cleanly */
    B24PngImage seed_img;
    assert(b24_png_decode_rgba8(seed_buf, seed_len, &seed_img) == B24_PNG_OK);
    b24_png_image_free(&seed_img);

    uint8_t *mut = (uint8_t *)malloc(seed_len + 64);
    assert(mut != NULL);
    uint64_t rng = UINT64_C(0xB24F00220261211);

    for (int iter = 0; iter < 10000; iter++) {
        size_t mlen = seed_len;
        memcpy(mut, seed_buf, seed_len);
        uint64_t r = xorshift64(&rng);
        int mode = (int)(r % 4u);
        if (mode == 0) {
            /* Bit flips at 1..4 positions */
            int flips = 1 + (int)((r >> 8) % 4u);
            for (int f = 0; f < flips; f++) {
                size_t idx = (size_t)(xorshift64(&rng) % mlen);
                mut[idx] ^= (uint8_t)(1u << (xorshift64(&rng) % 8u));
            }
        } else if (mode == 1) {
            /* Truncate */
            mlen = (size_t)(xorshift64(&rng) % (seed_len + 1));
        } else if (mode == 2) {
            /* Mutate IHDR or chunk header */
            size_t idx = (size_t)(xorshift64(&rng) % (mlen < 64 ? mlen : 64));
            mut[idx] = (uint8_t)(xorshift64(&rng) & 0xFFu);
        } else {
            /* Append trailing bytes */
            size_t extra = 1 + (size_t)(xorshift64(&rng) % 32u);
            for (size_t e = 0; e < extra; e++) {
                mut[mlen++] = (uint8_t)(xorshift64(&rng) & 0xFFu);
            }
        }
        B24PngImage out;
        B24PngError err = b24_png_decode_rgba8(mut, mlen, &out);
        if (err == B24_PNG_OK) {
            assert(out.rgba != NULL);
            b24_png_image_free(&out);
        } else {
            assert(out.rgba == NULL);
        }
    }
    free(mut);
    free(seed_buf);
}

static void verify_raw_pixels(const char *png_path, const char *raw_path, uint32_t exp_w, uint32_t exp_h) {
    B24PngImage img;
    B24PngError err = b24_png_load_rgba8(png_path, &img);
    if (err != B24_PNG_OK) {
        fprintf(stderr, "Failed to decode %s: %s\n", png_path, b24_png_error_str(err));
        exit(1);
    }
    assert(img.width == exp_w && img.height == exp_h);
    size_t expected_bytes = (size_t)exp_w * (size_t)exp_h * 4u;
    FILE *fp = fopen(raw_path, "rb");
    assert(fp != NULL);
    uint8_t *ref = (uint8_t *)malloc(expected_bytes);
    assert(ref != NULL);
    assert(fread(ref, 1, expected_bytes, fp) == expected_bytes);
    fclose(fp);
    assert(memcmp(img.rgba, ref, expected_bytes) == 0);
    free(ref);
    b24_png_image_free(&img);

    /* Also test C encoder -> round-trip back to C decoder */
    uint8_t *reenc = NULL;
    size_t reenc_len = 0;
    assert(b24_png_load_rgba8(png_path, &img) == B24_PNG_OK);
    assert(b24_png_encode_rgba8(img.width, img.height, img.rgba, &reenc, &reenc_len) == B24_PNG_OK);
    B24PngImage dec2;
    assert(b24_png_decode_rgba8(reenc, reenc_len, &dec2) == B24_PNG_OK);
    assert(dec2.width == img.width && dec2.height == img.height);
    assert(memcmp(dec2.rgba, img.rgba, expected_bytes) == 0);
    b24_png_image_free(&dec2);
    b24_png_image_free(&img);
    free(reenc);
}

int main(int argc, char **argv) {
    if (argc == 5 && strcmp(argv[1], "--verify-raw") == 0) {
        /* --verify-raw <png> <raw> <w> */
        return 1;
    }
    if (argc == 6 && strcmp(argv[1], "--verify-raw") == 0) {
        uint32_t w = (uint32_t)strtoul(argv[4], NULL, 10);
        uint32_t h = (uint32_t)strtoul(argv[5], NULL, 10);
        verify_raw_pixels(argv[2], argv[3], w, h);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "--encode-raw") == 0) {
        /* Encode a synthetic RGBA image to argv[2] so Python zlib can verify C encoder output */
        uint8_t px[4 * 3 * 4];
        for (size_t i = 0; i < sizeof(px); i++) px[i] = (uint8_t)((i * 37u + 11u) & 0xFFu);
        assert(b24_png_save_rgba8(argv[2], 4, 3, px) == B24_PNG_OK);
        return 0;
    }

    test_roundtrip_and_filters();
    test_malformed_fixtures();
    const char *fuzz_seed = (argc >= 2) ? argv[1] : "build/linux-assets/Better24.png";
    test_fuzz_10000(fuzz_seed);
    printf("test_linux_png PASS (filters 0..4, split IDAT, malformed fixtures, 10000 fuzz inputs)\n");
    return 0;
}
