#include "b24_png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *b24_png_error_str(B24PngError err) {
    switch (err) {
        case B24_PNG_OK: return "OK";
        case B24_PNG_ERR_INVALID_ARG: return "INVALID_ARG";
        case B24_PNG_ERR_TOO_LARGE: return "TOO_LARGE";
        case B24_PNG_ERR_BAD_SIG: return "BAD_SIGNATURE";
        case B24_PNG_ERR_TRUNCATED: return "TRUNCATED";
        case B24_PNG_ERR_CRC: return "CRC_MISMATCH";
        case B24_PNG_ERR_BAD_CHUNK_ORDER: return "BAD_CHUNK_ORDER";
        case B24_PNG_ERR_UNKNOWN_CRITICAL_CHUNK: return "UNKNOWN_CRITICAL_CHUNK";
        case B24_PNG_ERR_UNSUPPORTED_FORMAT: return "UNSUPPORTED_FORMAT";
        case B24_PNG_ERR_BAD_ZLIB: return "BAD_ZLIB";
        case B24_PNG_ERR_BAD_DEFLATE: return "BAD_DEFLATE";
        case B24_PNG_ERR_ADLER32: return "ADLER32_MISMATCH";
        case B24_PNG_ERR_BAD_FILTER: return "BAD_FILTER";
        case B24_PNG_ERR_OOM: return "OUT_OF_MEMORY";
        case B24_PNG_ERR_IO: return "IO_ERROR";
    }
    return "UNKNOWN";
}

void b24_png_image_free(B24PngImage *img) {
    if (!img) return;
    free(img->rgba);
    img->rgba = NULL;
    img->width = 0;
    img->height = 0;
}

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    uint32_t c = crc ^ 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        c ^= buf[i];
        for (int k = 0; k < 8; k++) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
    }
    return c ^ 0xFFFFFFFFu;
}

static uint32_t adler32_compute(const uint8_t *buf, size_t len) {
    uint32_t s1 = 1u;
    uint32_t s2 = 0u;
    for (size_t i = 0; i < len; i++) {
        s1 += buf[i];
        if (s1 >= 65521u) s1 -= 65521u;
        s2 += s1;
        if (s2 >= 65521u) s2 -= 65521u;
    }
    return (s2 << 16) | s1;
}

/* -------------------------------------------------------------------------
 * RFC 1951 DEFLATE Inflate
 * ------------------------------------------------------------------------- */

#define HUFF_MAX_BITS 15
#define HUFF_MAX_SYMS 288

typedef struct {
    uint16_t count[HUFF_MAX_BITS + 1];
    uint16_t symbol[HUFF_MAX_SYMS];
    uint16_t num_syms;
} HuffTable;

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t byte_pos;
    uint32_t bit_buf;
    int bit_cnt;
} BitReader;

static void br_init(BitReader *br, const uint8_t *data, size_t len) {
    br->data = data;
    br->len = len;
    br->byte_pos = 0;
    br->bit_buf = 0;
    br->bit_cnt = 0;
}

static bool br_read_bits(BitReader *br, int nbits, uint32_t *out) {
    while (br->bit_cnt < nbits) {
        if (br->byte_pos >= br->len) {
            return false;
        }
        br->bit_buf |= ((uint32_t)br->data[br->byte_pos++]) << br->bit_cnt;
        br->bit_cnt += 8;
    }
    *out = br->bit_buf & ((1u << nbits) - 1u);
    br->bit_buf >>= nbits;
    br->bit_cnt -= nbits;
    return true;
}

static void br_align_byte(BitReader *br) {
    int discard = br->bit_cnt & 7;
    br->bit_buf >>= discard;
    br->bit_cnt -= discard;
    /* Rewind whole buffered bytes back into byte_pos so byte reads stay exact */
    while (br->bit_cnt >= 8) {
        br->byte_pos--;
        br->bit_cnt -= 8;
    }
    br->bit_buf = 0;
    br->bit_cnt = 0;
}

static bool huff_build(HuffTable *t, const uint8_t *lengths, int num_syms) {
    if (num_syms <= 0 || num_syms > HUFF_MAX_SYMS) return false;
    memset(t, 0, sizeof(*t));
    t->num_syms = (uint16_t)num_syms;

    for (int i = 0; i < num_syms; i++) {
        if (lengths[i] > HUFF_MAX_BITS) return false;
        t->count[lengths[i]]++;
    }
    if (t->count[0] == num_syms) {
        return true; /* empty alphabet allowed in some edge trees (e.g., unused dist) */
    }

    int left = 1;
    for (int len = 1; len <= HUFF_MAX_BITS; len++) {
        left <<= 1;
        left -= t->count[len];
        if (left < 0) return false; /* over-subscribed */
    }

    uint16_t offs[HUFF_MAX_BITS + 1];
    offs[1] = 0;
    for (int len = 1; len < HUFF_MAX_BITS; len++) {
        offs[len + 1] = (uint16_t)(offs[len] + t->count[len]);
    }
    for (int sym = 0; sym < num_syms; sym++) {
        if (lengths[sym] != 0) {
            t->symbol[offs[lengths[sym]]++] = (uint16_t)sym;
        }
    }
    return true;
}

static bool huff_decode(BitReader *br, const HuffTable *t, uint16_t *out_sym) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= HUFF_MAX_BITS; len++) {
        uint32_t bit = 0;
        if (!br_read_bits(br, 1, &bit)) return false;
        code |= (int)bit;
        int count = (int)t->count[len];
        if (code - count < first) {
            int pos = index + (code - first);
            if (pos < 0 || pos >= (int)t->num_syms) return false;
            *out_sym = t->symbol[pos];
            return true;
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return false;
}

static void build_fixed_tables(HuffTable *litlen, HuffTable *dist) {
    uint8_t ll[288];
    for (int i = 0; i <= 143; i++) ll[i] = 8;
    for (int i = 144; i <= 255; i++) ll[i] = 9;
    for (int i = 256; i <= 279; i++) ll[i] = 7;
    for (int i = 280; i <= 287; i++) ll[i] = 8;
    huff_build(litlen, ll, 288);

    uint8_t dl[32];
    for (int i = 0; i < 32; i++) dl[i] = 5;
    huff_build(dist, dl, 32);
}

static bool decode_dynamic_tables(BitReader *br, HuffTable *litlen, HuffTable *dist) {
    static const uint8_t cl_order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    uint32_t hlit_raw = 0, hdist_raw = 0, hclen_raw = 0;
    if (!br_read_bits(br, 5, &hlit_raw) ||
        !br_read_bits(br, 5, &hdist_raw) ||
        !br_read_bits(br, 4, &hclen_raw)) {
        return false;
    }
    int hlit = (int)hlit_raw + 257;
    int hdist = (int)hdist_raw + 1;
    int hclen = (int)hclen_raw + 4;
    if (hlit > 286 || hdist > 30) return false;

    uint8_t cl_lens[19];
    memset(cl_lens, 0, sizeof(cl_lens));
    for (int i = 0; i < hclen; i++) {
        uint32_t v = 0;
        if (!br_read_bits(br, 3, &v)) return false;
        cl_lens[cl_order[i]] = (uint8_t)v;
    }

    HuffTable cl_table;
    if (!huff_build(&cl_table, cl_lens, 19)) return false;

    uint8_t lengths[286 + 30];
    memset(lengths, 0, sizeof(lengths));
    int total = hlit + hdist;
    int idx = 0;
    while (idx < total) {
        uint16_t sym = 0;
        if (!huff_decode(br, &cl_table, &sym)) return false;
        if (sym < 16) {
            lengths[idx++] = (uint8_t)sym;
        } else {
            uint32_t extra = 0;
            int rep = 0;
            uint8_t val = 0;
            if (sym == 16) {
                if (idx == 0) return false;
                if (!br_read_bits(br, 2, &extra)) return false;
                val = lengths[idx - 1];
                rep = 3 + (int)extra;
            } else if (sym == 17) {
                if (!br_read_bits(br, 3, &extra)) return false;
                val = 0;
                rep = 3 + (int)extra;
            } else if (sym == 18) {
                if (!br_read_bits(br, 7, &extra)) return false;
                val = 0;
                rep = 11 + (int)extra;
            } else {
                return false;
            }
            if (idx + rep > total) return false;
            for (int r = 0; r < rep; r++) {
                lengths[idx++] = val;
            }
        }
    }

    /* Symbol 256 (EOB) must have non-zero code length in valid DEFLATE */
    if (lengths[256] == 0) return false;
    if (!huff_build(litlen, lengths, hlit)) return false;
    if (!huff_build(dist, lengths + hlit, hdist)) return false;
    return true;
}

static bool inflate_huffman_block(
    BitReader *br,
    const HuffTable *litlen,
    const HuffTable *dist,
    uint8_t *out,
    size_t expected_out_len,
    size_t *out_pos
) {
    static const uint16_t len_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13,
        15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
        67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const uint8_t len_extra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
        1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
        4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const uint16_t dist_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25,
        33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static const uint8_t dist_extra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3,
        4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
        9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    while (1) {
        uint16_t sym = 0;
        if (!huff_decode(br, litlen, &sym)) return false;
        if (sym < 256) {
            if (*out_pos >= expected_out_len) return false;
            out[(*out_pos)++] = (uint8_t)sym;
        } else if (sym == 256) {
            return true;
        } else {
            if (sym > 285) return false;
            int lidx = (int)sym - 257;
            uint32_t lex = 0;
            if (len_extra[lidx] > 0 && !br_read_bits(br, len_extra[lidx], &lex)) {
                return false;
            }
            size_t match_len = (size_t)len_base[lidx] + (size_t)lex;

            uint16_t dsym = 0;
            if (!huff_decode(br, dist, &dsym)) return false;
            if (dsym >= 30) return false;
            uint32_t dex = 0;
            if (dist_extra[dsym] > 0 && !br_read_bits(br, dist_extra[dsym], &dex)) {
                return false;
            }
            size_t distance = (size_t)dist_base[dsym] + (size_t)dex;
            if (distance == 0 || distance > *out_pos) return false;
            if (match_len > expected_out_len - *out_pos) return false;

            for (size_t k = 0; k < match_len; k++) {
                out[*out_pos] = out[*out_pos - distance];
                (*out_pos)++;
            }
        }
    }
}

static B24PngError zlib_inflate_exact(
    const uint8_t *zdata,
    size_t zlen,
    uint8_t *out,
    size_t expected_out_len
) {
    if (zlen < 6) return B24_PNG_ERR_BAD_ZLIB;

    uint8_t cmf = zdata[0];
    uint8_t flg = zdata[1];
    if ((cmf & 0x0Fu) != 8u || ((cmf >> 4) > 7u)) {
        return B24_PNG_ERR_BAD_ZLIB;
    }
    if (((((uint32_t)cmf << 8) | (uint32_t)flg) % 31u) != 0u) {
        return B24_PNG_ERR_BAD_ZLIB;
    }
    if ((flg & 0x20u) != 0u) {
        return B24_PNG_ERR_BAD_ZLIB; /* FDICT preset dict not allowed */
    }

    BitReader br;
    br_init(&br, zdata + 2, zlen - 2);
    size_t out_pos = 0;
    uint32_t bfinal = 0;

    do {
        uint32_t btype = 0;
        if (!br_read_bits(&br, 1, &bfinal) || !br_read_bits(&br, 2, &btype)) {
            return B24_PNG_ERR_BAD_DEFLATE;
        }
        if (btype == 0) {
            br_align_byte(&br);
            if (br.byte_pos + 4 > br.len) return B24_PNG_ERR_BAD_DEFLATE;
            uint16_t len = (uint16_t)br.data[br.byte_pos] |
                           ((uint16_t)br.data[br.byte_pos + 1] << 8);
            uint16_t nlen = (uint16_t)br.data[br.byte_pos + 2] |
                            ((uint16_t)br.data[br.byte_pos + 3] << 8);
            br.byte_pos += 4;
            if ((uint16_t)(len ^ 0xFFFFu) != nlen) return B24_PNG_ERR_BAD_DEFLATE;
            if (br.byte_pos + len > br.len) return B24_PNG_ERR_BAD_DEFLATE;
            if (len > expected_out_len - out_pos) return B24_PNG_ERR_BAD_DEFLATE;
            if (len > 0) {
                memcpy(out + out_pos, br.data + br.byte_pos, len);
                out_pos += len;
                br.byte_pos += len;
            }
        } else if (btype == 1) {
            HuffTable litlen, dist;
            build_fixed_tables(&litlen, &dist);
            if (!inflate_huffman_block(&br, &litlen, &dist, out, expected_out_len, &out_pos)) {
                return B24_PNG_ERR_BAD_DEFLATE;
            }
        } else if (btype == 2) {
            HuffTable litlen, dist;
            if (!decode_dynamic_tables(&br, &litlen, &dist)) {
                return B24_PNG_ERR_BAD_DEFLATE;
            }
            if (!inflate_huffman_block(&br, &litlen, &dist, out, expected_out_len, &out_pos)) {
                return B24_PNG_ERR_BAD_DEFLATE;
            }
        } else {
            return B24_PNG_ERR_BAD_DEFLATE;
        }
    } while (!bfinal);

    if (out_pos != expected_out_len) {
        return B24_PNG_ERR_BAD_DEFLATE;
    }

    br_align_byte(&br);
    if (br.len - br.byte_pos != 4) {
        return B24_PNG_ERR_BAD_ZLIB;
    }
    uint32_t expected_adler = read_be32(br.data + br.byte_pos);
    uint32_t actual_adler = adler32_compute(out, expected_out_len);
    if (expected_adler != actual_adler) {
        return B24_PNG_ERR_ADLER32;
    }
    return B24_PNG_OK;
}

/* -------------------------------------------------------------------------
 * PNG Decode (RGBA8, Non-Interlaced, Bounded)
 * ------------------------------------------------------------------------- */

static uint8_t paeth_predictor(int a, int b, int c) {
    int p = a + b - c;
    int pa = abs(p - a);
    int pb = abs(p - b);
    int pc = abs(p - c);
    if (pa <= pb && pa <= pc) return (uint8_t)a;
    if (pb <= pc) return (uint8_t)b;
    return (uint8_t)c;
}

B24PngError b24_png_decode_rgba8(const uint8_t *data, size_t len, B24PngImage *out) {
    if (!out) return B24_PNG_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!data) return B24_PNG_ERR_INVALID_ARG;
    if ((uint64_t)len > B24_PNG_MAX_INPUT_BYTES) {
        return B24_PNG_ERR_TOO_LARGE;
    }
    static const uint8_t sig[8] = {0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n'};
    if (len < 8 || memcmp(data, sig, 8) != 0) {
        return B24_PNG_ERR_BAD_SIG;
    }

    size_t pos = 8;
    uint32_t chunk_count = 0;
    bool saw_ihdr = false;
    bool saw_idat = false;
    bool in_idat = false;
    bool saw_iend = false;

    uint32_t width = 0, height = 0;
    uint8_t *idat_buf = NULL;
    size_t idat_len = 0;
    size_t idat_cap = 0;

    while (pos < len) {
        chunk_count++;
        if (chunk_count > B24_PNG_MAX_CHUNKS) {
            free(idat_buf);
            return B24_PNG_ERR_TOO_LARGE;
        }
        if (len - pos < 12) {
            free(idat_buf);
            return B24_PNG_ERR_TRUNCATED;
        }
        uint32_t clen = read_be32(data + pos);
        const uint8_t *ctype = data + pos + 4;
        pos += 8;
        if ((uint64_t)clen > (uint64_t)(len - pos - 4)) {
            free(idat_buf);
            return B24_PNG_ERR_TRUNCATED;
        }
        const uint8_t *payload = data + pos;
        uint32_t expected_crc = read_be32(data + pos + clen);
        uint32_t actual_crc = crc32_update(0u, ctype, (size_t)clen + 4u);
        if (actual_crc != expected_crc) {
            free(idat_buf);
            return B24_PNG_ERR_CRC;
        }
        pos += (size_t)clen + 4u;

        bool is_ihdr = (memcmp(ctype, "IHDR", 4) == 0);
        bool is_idat = (memcmp(ctype, "IDAT", 4) == 0);
        bool is_iend = (memcmp(ctype, "IEND", 4) == 0);
        bool is_ancillary = ((ctype[0] & 0x20u) != 0u);

        if (!saw_ihdr) {
            if (!is_ihdr || clen != 13u) {
                free(idat_buf);
                return B24_PNG_ERR_BAD_CHUNK_ORDER;
            }
            width = read_be32(payload);
            height = read_be32(payload + 4);
            uint8_t bit_depth = payload[8];
            uint8_t color_type = payload[9];
            uint8_t comp = payload[10];
            uint8_t filt = payload[11];
            uint8_t interlace = payload[12];

            if (width < 1u || width > B24_PNG_MAX_DIM ||
                height < 1u || height > B24_PNG_MAX_DIM ||
                ((uint64_t)width * (uint64_t)height) > B24_PNG_MAX_PIXELS) {
                free(idat_buf);
                return B24_PNG_ERR_TOO_LARGE;
            }
            if (bit_depth != 8u || color_type != 6u || comp != 0u || filt != 0u || interlace != 0u) {
                free(idat_buf);
                return B24_PNG_ERR_UNSUPPORTED_FORMAT;
            }
            saw_ihdr = true;
            continue;
        }

        if (is_ihdr) {
            free(idat_buf);
            return B24_PNG_ERR_BAD_CHUNK_ORDER;
        }

        if (is_idat) {
            if (saw_idat && !in_idat) {
                free(idat_buf);
                return B24_PNG_ERR_BAD_CHUNK_ORDER; /* Non-contiguous IDAT */
            }
            saw_idat = true;
            in_idat = true;
            if (clen > 0) {
                if ((uint64_t)idat_len + (uint64_t)clen > B24_PNG_MAX_INPUT_BYTES) {
                    free(idat_buf);
                    return B24_PNG_ERR_TOO_LARGE;
                }
                if (idat_len + clen > idat_cap) {
                    size_t nc = idat_cap == 0 ? 4096 : idat_cap;
                    while (nc < idat_len + clen) {
                        nc = (nc > B24_PNG_MAX_INPUT_BYTES / 2) ? (size_t)B24_PNG_MAX_INPUT_BYTES : nc * 2;
                    }
                    uint8_t *nb = (uint8_t *)realloc(idat_buf, nc);
                    if (!nb) {
                        free(idat_buf);
                        return B24_PNG_ERR_OOM;
                    }
                    idat_buf = nb;
                    idat_cap = nc;
                }
                memcpy(idat_buf + idat_len, payload, clen);
                idat_len += clen;
            }
        } else if (is_iend) {
            if (clen != 0u || !saw_idat) {
                free(idat_buf);
                return B24_PNG_ERR_BAD_CHUNK_ORDER;
            }
            in_idat = false;
            saw_iend = true;
            if (pos != len) {
                free(idat_buf);
                return B24_PNG_ERR_BAD_CHUNK_ORDER; /* Trailing bytes after IEND */
            }
            break;
        } else if (is_ancillary) {
            /* Bounded ancillary skip (including bKGD, pHYs, tEXt, etc.); CRC already verified */
            if (in_idat) in_idat = false;
        } else {
            free(idat_buf);
            return B24_PNG_ERR_UNKNOWN_CRITICAL_CHUNK;
        }
    }

    if (!saw_ihdr || !saw_idat || !saw_iend) {
        free(idat_buf);
        return B24_PNG_ERR_TRUNCATED;
    }

    /* Overflow-safe output sizing */
    uint64_t stride64 = (uint64_t)width * 4ULL;
    uint64_t scanline64 = stride64 + 1ULL;
    if (scanline64 > UINT64_MAX / (uint64_t)height) {
        free(idat_buf);
        return B24_PNG_ERR_TOO_LARGE;
    }
    uint64_t raw_size64 = scanline64 * (uint64_t)height;
    uint64_t rgba_size64 = stride64 * (uint64_t)height;
    if (raw_size64 > SIZE_MAX || rgba_size64 > SIZE_MAX) {
        free(idat_buf);
        return B24_PNG_ERR_TOO_LARGE;
    }

    uint8_t *raw = (uint8_t *)malloc((size_t)raw_size64);
    if (!raw) {
        free(idat_buf);
        return B24_PNG_ERR_OOM;
    }

    B24PngError zerr = zlib_inflate_exact(idat_buf, idat_len, raw, (size_t)raw_size64);
    free(idat_buf);
    if (zerr != B24_PNG_OK) {
        free(raw);
        return zerr;
    }

    uint8_t *rgba = (uint8_t *)malloc((size_t)rgba_size64);
    if (!rgba) {
        free(raw);
        return B24_PNG_ERR_OOM;
    }

    size_t stride = (size_t)stride64;
    const size_t bpp = 4;
    for (uint32_t y = 0; y < height; y++) {
        const uint8_t *src = raw + (size_t)y * (stride + 1u);
        uint8_t ftype = src[0];
        const uint8_t *row = src + 1;
        uint8_t *dst = rgba + (size_t)y * stride;
        const uint8_t *prev = (y > 0) ? (rgba + (size_t)(y - 1) * stride) : NULL;

        if (ftype == 0) {
            memcpy(dst, row, stride);
        } else if (ftype == 1) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t a = (i >= bpp) ? dst[i - bpp] : 0;
                dst[i] = (uint8_t)(row[i] + a);
            }
        } else if (ftype == 2) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t b = prev ? prev[i] : 0;
                dst[i] = (uint8_t)(row[i] + b);
            }
        } else if (ftype == 3) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t a = (i >= bpp) ? dst[i - bpp] : 0;
                uint8_t b = prev ? prev[i] : 0;
                dst[i] = (uint8_t)(row[i] + (((int)a + (int)b) >> 1));
            }
        } else if (ftype == 4) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t a = (i >= bpp) ? dst[i - bpp] : 0;
                uint8_t b = prev ? prev[i] : 0;
                uint8_t c = (prev && i >= bpp) ? prev[i - bpp] : 0;
                dst[i] = (uint8_t)(row[i] + paeth_predictor(a, b, c));
            }
        } else {
            free(raw);
            free(rgba);
            return B24_PNG_ERR_BAD_FILTER;
        }
    }

    free(raw);
    out->width = width;
    out->height = height;
    out->rgba = rgba;
    return B24_PNG_OK;
}

B24PngError b24_png_load_rgba8(const char *path, B24PngImage *out) {
    if (!path || !out) return B24_PNG_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    FILE *fp = fopen(path, "rb");
    if (!fp) return B24_PNG_ERR_IO;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return B24_PNG_ERR_IO;
    }
    long fsize = ftell(fp);
    if (fsize < 0) {
        fclose(fp);
        return B24_PNG_ERR_IO;
    }
    if ((uint64_t)fsize > B24_PNG_MAX_INPUT_BYTES) {
        fclose(fp);
        return B24_PNG_ERR_TOO_LARGE;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return B24_PNG_ERR_IO;
    }
    size_t sz = (size_t)fsize;
    uint8_t *buf = (uint8_t *)malloc(sz == 0 ? 1 : sz);
    if (!buf) {
        fclose(fp);
        return B24_PNG_ERR_OOM;
    }
    if (sz > 0 && fread(buf, 1, sz, fp) != sz) {
        free(buf);
        fclose(fp);
        return B24_PNG_ERR_IO;
    }
    fclose(fp);
    B24PngError err = b24_png_decode_rgba8(buf, sz, out);
    free(buf);
    return err;
}

/* -------------------------------------------------------------------------
 * Stored-DEFLATE RGBA8 PNG Encoder (for --smoke-test screenshots)
 * ------------------------------------------------------------------------- */

static void write_chunk(uint8_t **dst, const char type[4], const uint8_t *payload, uint32_t plen) {
    uint8_t *p = *dst;
    write_be32(p, plen);
    memcpy(p + 4, type, 4);
    if (plen > 0) memcpy(p + 8, payload, plen);
    uint32_t crc = crc32_update(0u, p + 4, (size_t)plen + 4u);
    write_be32(p + 8 + plen, crc);
    *dst = p + 12 + plen;
}

B24PngError b24_png_encode_rgba8(
    uint32_t width,
    uint32_t height,
    const uint8_t *rgba,
    uint8_t **out_data,
    size_t *out_len
) {
    if (!rgba || !out_data || !out_len) return B24_PNG_ERR_INVALID_ARG;
    *out_data = NULL;
    *out_len = 0;

    if (width < 1u || width > B24_PNG_MAX_DIM ||
        height < 1u || height > B24_PNG_MAX_DIM ||
        ((uint64_t)width * (uint64_t)height) > B24_PNG_MAX_PIXELS) {
        return B24_PNG_ERR_TOO_LARGE;
    }

    uint64_t stride64 = (uint64_t)width * 4ULL;
    uint64_t raw_len64 = (stride64 + 1ULL) * (uint64_t)height;
    if (raw_len64 > SIZE_MAX) return B24_PNG_ERR_TOO_LARGE;
    size_t raw_len = (size_t)raw_len64;

    uint8_t *raw = (uint8_t *)malloc(raw_len);
    if (!raw) return B24_PNG_ERR_OOM;

    size_t stride = (size_t)stride64;
    for (uint32_t y = 0; y < height; y++) {
        uint8_t *d = raw + (size_t)y * (stride + 1u);
        d[0] = 0; /* Filter 0 None */
        memcpy(d + 1, rgba + (size_t)y * stride, stride);
    }

    uint32_t adler = adler32_compute(raw, raw_len);
    size_t num_blocks = (raw_len + 65534u) / 65535u;
    if (num_blocks == 0) num_blocks = 1;
    size_t zstream_len = 2u + raw_len + num_blocks * 5u + 4u;
    if (zstream_len > UINT32_MAX) {
        free(raw);
        return B24_PNG_ERR_TOO_LARGE;
    }

    /* Total PNG: 8 (sig) + 25 (IHDR) + (12 + zstream_len) (IDAT) + 12 (IEND) */
    size_t total_len = 8u + 25u + 12u + zstream_len + 12u;
    if ((uint64_t)total_len > B24_PNG_MAX_INPUT_BYTES) {
        free(raw);
        return B24_PNG_ERR_TOO_LARGE;
    }

    uint8_t *idat_payload = (uint8_t *)malloc(zstream_len);
    if (!idat_payload) {
        free(raw);
        return B24_PNG_ERR_OOM;
    }

    size_t zpos = 0;
    idat_payload[zpos++] = 0x78u; /* CMF: deflate 32K window */
    idat_payload[zpos++] = 0x01u; /* FLG: no dict, fastest, 0x7801 % 31 == 0 */

    size_t rem = raw_len;
    size_t roff = 0;
    while (rem > 0) {
        uint16_t blen = (rem > 65535u) ? 65535u : (uint16_t)rem;
        uint16_t nlen = (uint16_t)(blen ^ 0xFFFFu);
        uint8_t bfinal = (rem == blen) ? 1u : 0u;
        idat_payload[zpos++] = bfinal; /* BFINAL | BTYPE=00 */
        idat_payload[zpos++] = (uint8_t)(blen & 0xFFu);
        idat_payload[zpos++] = (uint8_t)((blen >> 8) & 0xFFu);
        idat_payload[zpos++] = (uint8_t)(nlen & 0xFFu);
        idat_payload[zpos++] = (uint8_t)((nlen >> 8) & 0xFFu);
        memcpy(idat_payload + zpos, raw + roff, blen);
        zpos += blen;
        roff += blen;
        rem -= blen;
    }
    write_be32(idat_payload + zpos, adler);
    zpos += 4;
    free(raw);

    uint8_t *png = (uint8_t *)malloc(total_len);
    if (!png) {
        free(idat_payload);
        return B24_PNG_ERR_OOM;
    }

    static const uint8_t sig[8] = {0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n'};
    memcpy(png, sig, 8);
    uint8_t *wp = png + 8;

    uint8_t ihdr[13];
    write_be32(ihdr, width);
    write_be32(ihdr + 4, height);
    ihdr[8] = 8u;
    ihdr[9] = 6u;
    ihdr[10] = 0u;
    ihdr[11] = 0u;
    ihdr[12] = 0u;
    write_chunk(&wp, "IHDR", ihdr, 13u);
    write_chunk(&wp, "IDAT", idat_payload, (uint32_t)zpos);
    write_chunk(&wp, "IEND", NULL, 0u);
    free(idat_payload);

    *out_data = png;
    *out_len = (size_t)(wp - png);
    return B24_PNG_OK;
}

B24PngError b24_png_save_rgba8(
    const char *path,
    uint32_t width,
    uint32_t height,
    const uint8_t *rgba
) {
    if (!path) return B24_PNG_ERR_INVALID_ARG;
    uint8_t *png = NULL;
    size_t len = 0;
    B24PngError err = b24_png_encode_rgba8(width, height, rgba, &png, &len);
    if (err != B24_PNG_OK) return err;

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        free(png);
        return B24_PNG_ERR_IO;
    }
    size_t written = fwrite(png, 1, len, fp);
    int rc = fclose(fp);
    free(png);
    if (written != len || rc != 0) {
        return B24_PNG_ERR_IO;
    }
    return B24_PNG_OK;
}
