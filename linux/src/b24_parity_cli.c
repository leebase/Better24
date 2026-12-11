#include "b24_engine.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Minimal RFC 8259 JSON DOM + Canonical JSON Serializer (Pure C11)
 * ------------------------------------------------------------------------- */

typedef enum {
    J_NULL = 0,
    J_BOOL,
    J_NUMBER,
    J_STRING,
    J_ARRAY,
    J_OBJECT
} JType;

typedef struct JVal JVal;
typedef struct {
    char *key;
    size_t key_len;
    JVal *val;
} JMember;

struct JVal {
    JType type;
    bool bval;
    struct {
        bool is_int64;
        int64_t i64;
    } num;
    struct {
        char *data;
        size_t len;
    } str;
    struct {
        JVal **items;
        size_t len;
        size_t cap;
    } arr;
    struct {
        JMember *members;
        size_t len;
        size_t cap;
    } obj;
};

static void jval_free(JVal *v) {
    if (!v) return;
    switch (v->type) {
        case J_STRING:
            free(v->str.data);
            break;
        case J_ARRAY:
            for (size_t i = 0; i < v->arr.len; i++) {
                jval_free(v->arr.items[i]);
            }
            free(v->arr.items);
            break;
        case J_OBJECT:
            for (size_t i = 0; i < v->obj.len; i++) {
                free(v->obj.members[i].key);
                jval_free(v->obj.members[i].val);
            }
            free(v->obj.members);
            break;
        default:
            break;
    }
    free(v);
}

static const JVal *jobj_get(const JVal *obj, const char *key) {
    if (!obj || obj->type != J_OBJECT) return NULL;
    size_t klen = strlen(key);
    for (size_t i = 0; i < obj->obj.len; i++) {
        if (obj->obj.members[i].key_len == klen &&
            memcmp(obj->obj.members[i].key, key, klen) == 0) {
            return obj->obj.members[i].val;
        }
    }
    return NULL;
}

static bool jstr_ok(const JVal *v, const char **out_s) {
    if (!v || v->type != J_STRING || !v->str.data) return false;
    if (memchr(v->str.data, '\0', v->str.len) != NULL) return false;
    if (out_s) *out_s = v->str.data;
    return true;
}

#define MAX_JSON_DEPTH 256

typedef struct {
    const char *p;
    const char *end;
} JParser;

static void jskip_ws(JParser *jp) {
    while (jp->p < jp->end) {
        char c = *jp->p;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            jp->p++;
        } else {
            break;
        }
    }
}

static bool hex4(const char *p, uint32_t *out) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        uint32_t d = 0;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else return false;
        v = (v << 4) | d;
    }
    *out = v;
    return true;
}

static bool append_utf8_cp(char **buf, size_t *len, size_t *cap, uint32_t cp) {
    char tmp[4];
    size_t n = 0;
    if (cp <= 0x7F) {
        tmp[0] = (char)cp;
        n = 1;
    } else if (cp <= 0x7FF) {
        tmp[0] = (char)(0xC0 | (cp >> 6));
        tmp[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp <= 0xFFFF) {
        tmp[0] = (char)(0xE0 | (cp >> 12));
        tmp[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        tmp[0] = (char)(0xF0 | (cp >> 18));
        tmp[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        tmp[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    if (*len + n + 1 > *cap) {
        size_t nc = (*cap == 0) ? 64 : (*cap * 2);
        while (nc < *len + n + 1) nc *= 2;
        char *nb = (char *)realloc(*buf, nc);
        if (!nb) return false;
        *buf = nb;
        *cap = nc;
    }
    memcpy(*buf + *len, tmp, n);
    *len += n;
    (*buf)[*len] = '\0';
    return true;
}

static bool jparse_raw_string(JParser *jp, char **out_data, size_t *out_len) {
    if (jp->p >= jp->end || *jp->p != '"') return false;
    jp->p++;
    char *buf = (char *)malloc(32);
    if (!buf) return false;
    size_t len = 0, cap = 32;
    buf[0] = '\0';

    while (jp->p < jp->end) {
        unsigned char c = (unsigned char)*jp->p++;
        if (c == '"') {
            *out_data = buf;
            *out_len = len;
            return true;
        }
        if (c == '\\') {
            if (jp->p >= jp->end) goto fail;
            char esc = *jp->p++;
            switch (esc) {
                case '"': if (!append_utf8_cp(&buf, &len, &cap, '"')) goto fail; break;
                case '\\': if (!append_utf8_cp(&buf, &len, &cap, '\\')) goto fail; break;
                case '/': if (!append_utf8_cp(&buf, &len, &cap, '/')) goto fail; break;
                case 'b': if (!append_utf8_cp(&buf, &len, &cap, '\b')) goto fail; break;
                case 'f': if (!append_utf8_cp(&buf, &len, &cap, '\f')) goto fail; break;
                case 'n': if (!append_utf8_cp(&buf, &len, &cap, '\n')) goto fail; break;
                case 'r': if (!append_utf8_cp(&buf, &len, &cap, '\r')) goto fail; break;
                case 't': if (!append_utf8_cp(&buf, &len, &cap, '\t')) goto fail; break;
                case 'u': {
                    if (jp->p + 4 > jp->end) goto fail;
                    uint32_t u1 = 0;
                    if (!hex4(jp->p, &u1)) goto fail;
                    jp->p += 4;
                    if (u1 >= 0xD800 && u1 <= 0xDBFF && jp->p + 6 <= jp->end &&
                        jp->p[0] == '\\' && jp->p[1] == 'u') {
                        uint32_t u2 = 0;
                        if (hex4(jp->p + 2, &u2) && u2 >= 0xDC00 && u2 <= 0xDFFF) {
                            jp->p += 6;
                            uint32_t cp = 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00));
                            if (!append_utf8_cp(&buf, &len, &cap, cp)) goto fail;
                            break;
                        }
                    }
                    if (!append_utf8_cp(&buf, &len, &cap, u1)) goto fail;
                    break;
                }
                default: goto fail;
            }
        } else {
            if (len + 2 > cap) {
                size_t nc = cap * 2;
                char *nb = (char *)realloc(buf, nc);
                if (!nb) goto fail;
                buf = nb;
                cap = nc;
            }
            buf[len++] = (char)c;
            buf[len] = '\0';
        }
    }
fail:
    free(buf);
    return false;
}

static JVal *jparse_value(JParser *jp, int depth);

static JVal *jparse_number(JParser *jp) {
    const char *start = jp->p;
    bool neg = false;
    if (jp->p < jp->end && *jp->p == '-') {
        neg = true;
        jp->p++;
    }
    if (jp->p >= jp->end || !isdigit((unsigned char)*jp->p)) return NULL;
    if (*jp->p == '0') {
        jp->p++;
    } else {
        while (jp->p < jp->end && isdigit((unsigned char)*jp->p)) jp->p++;
    }
    bool has_frac = false;
    if (jp->p < jp->end && *jp->p == '.') {
        has_frac = true;
        jp->p++;
        if (jp->p >= jp->end || !isdigit((unsigned char)*jp->p)) return NULL;
        while (jp->p < jp->end && isdigit((unsigned char)*jp->p)) jp->p++;
    }
    if (jp->p < jp->end && (*jp->p == 'e' || *jp->p == 'E')) {
        has_frac = true;
        jp->p++;
        if (jp->p < jp->end && (*jp->p == '+' || *jp->p == '-')) jp->p++;
        if (jp->p >= jp->end || !isdigit((unsigned char)*jp->p)) return NULL;
        while (jp->p < jp->end && isdigit((unsigned char)*jp->p)) jp->p++;
    }

    JVal *v = (JVal *)calloc(1, sizeof(JVal));
    if (!v) return NULL;
    v->type = J_NUMBER;

    if (!has_frac) {
        const char *d = start + (neg ? 1 : 0);
        size_t dlen = (size_t)(jp->p - d);
        uint64_t limit = neg ? ((uint64_t)INT64_MAX + 1ULL) : (uint64_t)INT64_MAX;
        uint64_t mag = 0;
        bool ok = true;
        for (size_t i = 0; i < dlen; i++) {
            uint64_t dig = (uint64_t)(d[i] - '0');
            if (mag > (limit - dig) / 10ULL) {
                ok = false;
                break;
            }
            mag = mag * 10ULL + dig;
        }
        if (ok) {
            v->num.is_int64 = true;
            if (neg) {
                v->num.i64 = (mag == (uint64_t)INT64_MAX + 1ULL) ? INT64_MIN : -(int64_t)mag;
            } else {
                v->num.i64 = (int64_t)mag;
            }
        }
    }
    return v;
}

static JVal *jparse_value(JParser *jp, int depth) {
    if (depth > MAX_JSON_DEPTH) return NULL;
    jskip_ws(jp);
    if (jp->p >= jp->end) return NULL;
    char c = *jp->p;
    if (c == 'n' && jp->p + 4 <= jp->end && memcmp(jp->p, "null", 4) == 0) {
        jp->p += 4;
        JVal *v = (JVal *)calloc(1, sizeof(JVal));
        if (v) v->type = J_NULL;
        return v;
    }
    if (c == 't' && jp->p + 4 <= jp->end && memcmp(jp->p, "true", 4) == 0) {
        jp->p += 4;
        JVal *v = (JVal *)calloc(1, sizeof(JVal));
        if (v) { v->type = J_BOOL; v->bval = true; }
        return v;
    }
    if (c == 'f' && jp->p + 5 <= jp->end && memcmp(jp->p, "false", 5) == 0) {
        jp->p += 5;
        JVal *v = (JVal *)calloc(1, sizeof(JVal));
        if (v) { v->type = J_BOOL; v->bval = false; }
        return v;
    }
    if (c == '"') {
        char *s = NULL;
        size_t slen = 0;
        if (!jparse_raw_string(jp, &s, &slen)) return NULL;
        JVal *v = (JVal *)calloc(1, sizeof(JVal));
        if (!v) { free(s); return NULL; }
        v->type = J_STRING;
        v->str.data = s;
        v->str.len = slen;
        return v;
    }
    if (c == '[') {
        jp->p++;
        JVal *v = (JVal *)calloc(1, sizeof(JVal));
        if (!v) return NULL;
        v->type = J_ARRAY;
        jskip_ws(jp);
        if (jp->p < jp->end && *jp->p == ']') {
            jp->p++;
            return v;
        }
        while (1) {
            JVal *item = jparse_value(jp, depth + 1);
            if (!item) { jval_free(v); return NULL; }
            if (v->arr.len == v->arr.cap) {
                size_t nc = v->arr.cap == 0 ? 8 : v->arr.cap * 2;
                JVal **ni = (JVal **)realloc(v->arr.items, nc * sizeof(JVal *));
                if (!ni) { jval_free(item); jval_free(v); return NULL; }
                v->arr.items = ni;
                v->arr.cap = nc;
            }
            v->arr.items[v->arr.len++] = item;
            jskip_ws(jp);
            if (jp->p >= jp->end) { jval_free(v); return NULL; }
            if (*jp->p == ']') { jp->p++; return v; }
            if (*jp->p != ',') { jval_free(v); return NULL; }
            jp->p++;
        }
    }
    if (c == '{') {
        jp->p++;
        JVal *v = (JVal *)calloc(1, sizeof(JVal));
        if (!v) return NULL;
        v->type = J_OBJECT;
        jskip_ws(jp);
        if (jp->p < jp->end && *jp->p == '}') {
            jp->p++;
            return v;
        }
        while (1) {
            jskip_ws(jp);
            char *key = NULL;
            size_t klen = 0;
            if (!jparse_raw_string(jp, &key, &klen)) { jval_free(v); return NULL; }
            jskip_ws(jp);
            if (jp->p >= jp->end || *jp->p != ':') { free(key); jval_free(v); return NULL; }
            jp->p++;
            JVal *val = jparse_value(jp, depth + 1);
            if (!val) { free(key); jval_free(v); return NULL; }
            if (v->obj.len == v->obj.cap) {
                size_t nc = v->obj.cap == 0 ? 8 : v->obj.cap * 2;
                JMember *nm = (JMember *)realloc(v->obj.members, nc * sizeof(JMember));
                if (!nm) { free(key); jval_free(val); jval_free(v); return NULL; }
                v->obj.members = nm;
                v->obj.cap = nc;
            }
            v->obj.members[v->obj.len].key = key;
            v->obj.members[v->obj.len].key_len = klen;
            v->obj.members[v->obj.len].val = val;
            v->obj.len++;
            jskip_ws(jp);
            if (jp->p >= jp->end) { jval_free(v); return NULL; }
            if (*jp->p == '}') { jp->p++; return v; }
            if (*jp->p != ',') { jval_free(v); return NULL; }
            jp->p++;
        }
    }
    if (c == '-' || isdigit((unsigned char)c)) {
        return jparse_number(jp);
    }
    return NULL;
}

static JVal *jparse_line(const char *line, size_t len) {
    JParser jp = {line, line + len};
    JVal *v = jparse_value(&jp, 0);
    if (!v) return NULL;
    jskip_ws(&jp);
    if (jp.p != jp.end) {
        jval_free(v);
        return NULL;
    }
    return v;
}

/* -------------------------------------------------------------------------
 * Canonical JSON Output Helpers (A10)
 * ------------------------------------------------------------------------- */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} OutBuf;

static void out_init(OutBuf *b) {
    b->cap = 256;
    b->data = (char *)malloc(b->cap);
    b->len = 0;
    if (b->data) b->data[0] = '\0';
}

static void out_ensure(OutBuf *b, size_t extra) {
    if (!b->data) return;
    if (b->len + extra + 1 <= b->cap) return;
    size_t nc = b->cap;
    while (nc < b->len + extra + 1) nc *= 2;
    char *nd = (char *)realloc(b->data, nc);
    if (!nd) {
        free(b->data);
        b->data = NULL;
        return;
    }
    b->data = nd;
    b->cap = nc;
}

static void out_raw(OutBuf *b, const char *s) {
    size_t n = strlen(s);
    out_ensure(b, n);
    if (!b->data) return;
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void out_ch(OutBuf *b, char c) {
    out_ensure(b, 1);
    if (!b->data) return;
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
}

static void out_i64(OutBuf *b, int64_t v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%" PRId64, v);
    out_raw(b, buf);
}

static void out_u64(OutBuf *b, uint64_t v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%" PRIu64, v);
    out_raw(b, buf);
}

static void out_bool(OutBuf *b, bool v) {
    out_raw(b, v ? "true" : "false");
}

static void out_json_str(OutBuf *b, const char *s) {
    if (!s) s = "";
    out_ch(b, '"');
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        switch (c) {
            case '"': out_raw(b, "\\\""); break;
            case '\\': out_raw(b, "\\\\"); break;
            case '\b': out_raw(b, "\\b"); break;
            case '\f': out_raw(b, "\\f"); break;
            case '\n': out_raw(b, "\\n"); break;
            case '\r': out_raw(b, "\\r"); break;
            case '\t': out_raw(b, "\\t"); break;
            default:
                if (c < 0x20) {
                    char esc[8];
                    snprintf(esc, sizeof(esc), "\\u%04x", (unsigned int)c);
                    out_raw(b, esc);
                } else {
                    out_ch(b, (char)c);
                }
                break;
        }
    }
    out_ch(b, '"');
}

static void out_rational(OutBuf *b, B24Rational r) {
    char nb[32], db[32];
    snprintf(nb, sizeof(nb), "%" PRId64, r.num);
    snprintf(db, sizeof(db), "%" PRId64, r.den);
    out_raw(b, "{\"num\":");
    out_json_str(b, nb);
    out_raw(b, ",\"den\":");
    out_json_str(b, db);
    out_ch(b, '}');
}

static void out_solution_summary(OutBuf *b, const B24SolutionSummary *s) {
    out_raw(b, "{\"canonicalKey\":");
    out_json_str(b, s->canonical_key);
    out_raw(b, ",\"expr\":");
    out_json_str(b, s->expr);
    out_raw(b, ",\"complexityScore\":");
    out_i64(b, s->complexity_score);
    out_raw(b, ",\"hasFraction\":");
    out_bool(b, s->has_fraction);
    out_raw(b, ",\"hasNegative\":");
    out_bool(b, s->has_negative);
    out_raw(b, ",\"usesDiv\":");
    out_bool(b, s->uses_div);
    out_raw(b, ",\"addMulOnly\":");
    out_bool(b, s->add_mul_only);
    out_ch(b, '}');
}

static void out_hand_analysis(OutBuf *b, const B24HandAnalysis *a) {
    out_raw(b, "{\"hand\":[");
    for (int i = 0; i < 4; i++) {
        if (i > 0) out_ch(b, ',');
        out_i64(b, a->hand[i]);
    }
    out_raw(b, "],\"handKey\":");
    out_json_str(b, a->hand_key);
    out_raw(b, ",\"solvable\":");
    out_bool(b, a->solvable);
    out_raw(b, ",\"distinctSolutionCount\":");
    out_u64(b, (uint64_t)a->distinct_solution_count);
    out_raw(b, ",\"requiresFraction\":");
    if (a->has_requires_fraction) out_bool(b, a->requires_fraction); else out_raw(b, "null");
    out_raw(b, ",\"requiresNegative\":");
    if (a->has_requires_negative) out_bool(b, a->requires_negative); else out_raw(b, "null");
    out_raw(b, ",\"addMulOnlySolvable\":");
    out_bool(b, a->add_mul_only_solvable);
    out_raw(b, ",\"minComplexityScore\":");
    if (a->has_min_complexity_score) out_i64(b, a->min_complexity_score); else out_raw(b, "null");
    out_raw(b, ",\"difficultyDots\":");
    if (a->has_difficulty_dots) out_i64(b, a->difficulty_dots); else out_raw(b, "null");
    out_raw(b, ",\"preferredSolution\":");
    if (a->has_preferred_solution) out_solution_summary(b, &a->preferred_solution); else out_raw(b, "null");
    out_raw(b, ",\"solutions\":[");
    for (size_t i = 0; i < a->distinct_solution_count; i++) {
        if (i > 0) out_ch(b, ',');
        out_solution_summary(b, &a->solutions[i]);
    }
    out_raw(b, "]}");
}

static void out_hint(OutBuf *b, const B24Hint *h) {
    const char *msg = h->message ? h->message : "";
    if (!h->solvable) {
        out_raw(b, "{\"solvable\":false,\"tier\":");
        out_i64(b, h->tier);
        out_raw(b, ",\"kind\":\"unsolvable\",\"message\":");
        out_json_str(b, msg);
        out_ch(b, '}');
        return;
    }
    if (h->kind == B24_HINT_LAST_STEP_OP) {
        out_raw(b, "{\"solvable\":true,\"tier\":1,\"kind\":\"last_step_op\",\"op\":");
        out_json_str(b, b24_op_str(h->op));
        out_raw(b, ",\"message\":");
        out_json_str(b, msg);
        out_ch(b, '}');
        return;
    }
    if (h->kind == B24_HINT_FIRST_STEP) {
        out_raw(b, "{\"solvable\":true,\"tier\":2,\"kind\":\"first_step\",\"left\":");
        out_rational(b, h->left);
        out_raw(b, ",\"op\":");
        out_json_str(b, b24_op_str(h->op));
        out_raw(b, ",\"right\":");
        out_rational(b, h->right);
        out_raw(b, ",\"result\":");
        out_rational(b, h->result);
        out_raw(b, ",\"message\":");
        out_json_str(b, msg);
        out_ch(b, '}');
        return;
    }
    out_raw(b, "{\"solvable\":true,\"tier\":3,\"kind\":\"full_solution\",\"expr\":");
    out_json_str(b, h->expr ? h->expr : "");
    out_raw(b, ",\"distinctSolutionCount\":");
    out_u64(b, (uint64_t)h->distinct_solution_count);
    out_raw(b, ",\"message\":");
    out_json_str(b, msg);
    out_ch(b, '}');
}

static void out_tile(OutBuf *b, const B24Tile *t) {
    out_raw(b, "{\"id\":");
    out_i64(b, t->id);
    out_raw(b, ",\"value\":");
    out_rational(b, t->value);
    out_raw(b, ",\"expr\":");
    out_json_str(b, t->expr);
    out_raw(b, ",\"prec\":");
    out_i64(b, t->prec);
    out_raw(b, ",\"isDerived\":");
    out_bool(b, t->is_derived);
    out_ch(b, '}');
}

static void out_reducer_state(OutBuf *b, const B24ReducerState *s) {
    out_raw(b, "{\"tiles\":[");
    for (size_t i = 0; i < s->tile_count; i++) {
        if (i > 0) out_ch(b, ',');
        out_tile(b, &s->tiles[i]);
    }
    out_raw(b, "],\"nextTileId\":");
    out_i64(b, s->next_tile_id);
    out_raw(b, ",\"history\":[");
    for (size_t i = 0; i < s->history_count; i++) {
        const B24HistoryEntry *h = &s->history[i];
        if (i > 0) out_ch(b, ',');
        out_raw(b, "{\"leftTileId\":");
        out_i64(b, h->left_tile_id);
        out_raw(b, ",\"rightTileId\":");
        out_i64(b, h->right_tile_id);
        out_raw(b, ",\"op\":");
        out_json_str(b, b24_op_str(h->op));
        out_raw(b, ",\"resultTile\":");
        out_tile(b, &h->result_tile);
        out_raw(b, ",\"previousTiles\":[");
        for (size_t k = 0; k < h->previous_tile_count; k++) {
            if (k > 0) out_ch(b, ',');
            out_tile(b, &h->previous_tiles[k]);
        }
        out_raw(b, "]}");
    }
    out_raw(b, "],\"revision\":");
    out_i64(b, s->revision);
    out_raw(b, ",\"status\":");
    out_json_str(b, b24_reducer_status_str(s->status));
    out_ch(b, '}');
}

static void out_error(OutBuf *b, B24Error err) {
    out_raw(b, "{\"ok\":false,\"error\":");
    out_json_str(b, b24_error_code_str(err));
    out_ch(b, '}');
}

/* -------------------------------------------------------------------------
 * Command Dispatch
 * ------------------------------------------------------------------------- */

static bool extract_hand_array(const JVal *arr, int32_t out_hand[4], bool *out_valid_ints) {
    if (!arr || arr->type != J_ARRAY || arr->arr.len != 4) {
        *out_valid_ints = false;
        return false;
    }
    for (int i = 0; i < 4; i++) {
        const JVal *el = arr->arr.items[i];
        if (!el || el->type != J_NUMBER || !el->num.is_int64 ||
            el->num.i64 < INT32_MIN || el->num.i64 > INT32_MAX) {
            *out_valid_ints = false;
            return false;
        }
        out_hand[i] = (int32_t)el->num.i64;
    }
    *out_valid_ints = true;
    return true;
}

static void exec_command(const JVal *cmd_obj, OutBuf *b) {
    const JVal *jcmd = jobj_get(cmd_obj, "cmd");
    const char *cmd = NULL;
    if (!jstr_ok(jcmd, &cmd)) {
        out_error(b, B24_ERR_INVALID_ARGUMENT);
        return;
    }

    if (strcmp(cmd, "rational_op") == 0) {
        const JVal *ja = jobj_get(cmd_obj, "a");
        const JVal *jb = jobj_get(cmd_obj, "b");
        const JVal *jop = jobj_get(cmd_obj, "op");
        const JVal *jan = jobj_get(ja, "num"), *jad = jobj_get(ja, "den");
        const JVal *jbn = jobj_get(jb, "num"), *jbd = jobj_get(jb, "den");
        const char *an = NULL, *ad = NULL, *bn = NULL, *bd = NULL, *ops = NULL;
        B24Op op;
        if (!jstr_ok(jan, &an) || !jstr_ok(jad, &ad) ||
            !jstr_ok(jbn, &bn) || !jstr_ok(jbd, &bd) ||
            !jstr_ok(jop, &ops) || !b24_op_from_str(ops, &op)) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24Rational ra, rb, res;
        B24Error err = b24_rational_parse_strings(an, ad, &ra);
        if (err != B24_OK) { out_error(b, err); return; }
        err = b24_rational_parse_strings(bn, bd, &rb);
        if (err != B24_OK) { out_error(b, err); return; }
        err = b24_rational_eval_op(ra, op, rb, &res);
        if (err != B24_OK) { out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"result\":");
        out_rational(b, res);
        out_ch(b, '}');
        return;
    }

    if (strcmp(cmd, "rational_norm") == 0) {
        const JVal *jn = jobj_get(cmd_obj, "num");
        const JVal *jd = jobj_get(cmd_obj, "den");
        const char *ns = NULL, *ds = NULL;
        if (!jstr_ok(jn, &ns) || !jstr_ok(jd, &ds)) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24Rational res;
        B24Error err = b24_rational_parse_strings(ns, ds, &res);
        if (err != B24_OK) { out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"result\":");
        out_rational(b, res);
        out_ch(b, '}');
        return;
    }

    if (strcmp(cmd, "canonical_ast") == 0) {
        const JVal *jexpr = jobj_get(cmd_obj, "expr");
        if (!jexpr || jexpr->type != J_STRING) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24AstNode *ast = NULL;
        B24Error err = b24_parse_normalized_expr(jexpr->str.data, jexpr->str.len, &ast);
        if (err != B24_OK) { out_error(b, err); return; }
        B24Rational val;
        int sign = 0;
        char *ckey = NULL;
        err = b24_ast_canonicalize(ast, &val, &sign, &ckey);
        if (err != B24_OK) { b24_ast_free(ast); out_error(b, err); return; }
        char *norm_expr = NULL;
        err = b24_ast_format(ast, &norm_expr);
        b24_ast_free(ast);
        if (err != B24_OK) { free(ckey); out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"value\":");
        out_rational(b, val);
        out_raw(b, ",\"canonicalKey\":");
        out_json_str(b, ckey);
        out_raw(b, ",\"normalizedExpr\":");
        out_json_str(b, norm_expr);
        out_ch(b, '}');
        free(ckey);
        free(norm_expr);
        return;
    }

    if (strcmp(cmd, "solve_hand") == 0) {
        int32_t hand[4];
        bool ok_ints = false;
        if (!extract_hand_array(jobj_get(cmd_obj, "hand"), hand, &ok_ints)) {
            out_error(b, B24_ERR_INVALID_HAND);
            return;
        }
        B24HandAnalysis an;
        B24Error err = b24_solve_hand(hand, &an);
        if (err != B24_OK) { out_error(b, err); return; }
        const JVal *jwh = jobj_get(cmd_obj, "withHints");
        bool with_hints = (jwh && jwh->type == J_BOOL && jwh->bval);
        if (with_hints) {
            B24Hint h1 = {0}, h2 = {0}, h3 = {0};
            if (b24_get_hint(&an, 1, &h1) != B24_OK ||
                b24_get_hint(&an, 2, &h2) != B24_OK ||
                b24_get_hint(&an, 3, &h3) != B24_OK) {
                b24_hint_free(&h1);
                b24_hint_free(&h2);
                b24_hint_free(&h3);
                b24_hand_analysis_free(&an);
                out_error(b, B24_ERR_OUT_OF_MEMORY);
                return;
            }
            out_raw(b, "{\"ok\":true,\"analysis\":");
            out_hand_analysis(b, &an);
            out_raw(b, ",\"hints\":[");
            out_hint(b, &h1); out_ch(b, ',');
            out_hint(b, &h2); out_ch(b, ',');
            out_hint(b, &h3);
            out_raw(b, "]}");
            b24_hint_free(&h1);
            b24_hint_free(&h2);
            b24_hint_free(&h3);
        } else {
            out_raw(b, "{\"ok\":true,\"analysis\":");
            out_hand_analysis(b, &an);
            out_ch(b, '}');
        }
        b24_hand_analysis_free(&an);
        return;
    }

    if (strcmp(cmd, "solve_all_495") == 0) {
        const JVal *jwh = jobj_get(cmd_obj, "withHints");
        bool with_hints = (jwh && jwh->type == J_BOOL && jwh->bval);
        out_raw(b, "{\"ok\":true,\"count\":495,\"items\":[");
        size_t idx = 0;
        for (int32_t a = 1; a <= 9; a++) {
            for (int32_t c_b = a; c_b <= 9; c_b++) {
                for (int32_t c_c = c_b; c_c <= 9; c_c++) {
                    for (int32_t d = c_c; d <= 9; d++) {
                        int32_t h[4] = {a, c_b, c_c, d};
                        B24HandAnalysis an;
                        B24Error err = b24_solve_hand(h, &an);
                        if (err != B24_OK) {
                            /* Shouldn't happen; reset output to error */
                            b->len = 0;
                            out_error(b, err);
                            return;
                        }
                        if (idx > 0) out_ch(b, ',');
                        if (with_hints) {
                            B24Hint h1 = {0}, h2 = {0}, h3 = {0};
                            if (b24_get_hint(&an, 1, &h1) != B24_OK ||
                                b24_get_hint(&an, 2, &h2) != B24_OK ||
                                b24_get_hint(&an, 3, &h3) != B24_OK) {
                                b24_hint_free(&h1);
                                b24_hint_free(&h2);
                                b24_hint_free(&h3);
                                b24_hand_analysis_free(&an);
                                b->len = 0;
                                out_error(b, B24_ERR_OUT_OF_MEMORY);
                                return;
                            }
                            out_raw(b, "{\"analysis\":");
                            out_hand_analysis(b, &an);
                            out_raw(b, ",\"hints\":[");
                            out_hint(b, &h1); out_ch(b, ',');
                            out_hint(b, &h2); out_ch(b, ',');
                            out_hint(b, &h3);
                            out_raw(b, "]}");
                            b24_hint_free(&h1);
                            b24_hint_free(&h2);
                            b24_hint_free(&h3);
                        } else {
                            out_hand_analysis(b, &an);
                        }
                        b24_hand_analysis_free(&an);
                        idx++;
                    }
                }
            }
        }
        out_raw(b, "]}");
        return;
    }

    if (strcmp(cmd, "deal_classic") == 0) {
        const JVal *jseed = jobj_get(cmd_obj, "seed");
        const JVal *jdf = jobj_get(cmd_obj, "difficultyFilter");
        const JVal *jlim = jobj_get(cmd_obj, "limit");
        const char *seed_s = NULL;
        if (!jstr_ok(jseed, &seed_s)) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        uint64_t seed = 0;
        if (b24_parse_u64_decimal(seed_s, &seed) != B24_OK) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        int32_t df = 0;
        const char *df_s = NULL;
        if (jstr_ok(jdf, &df_s) && strcmp(df_s, "all") == 0) {
            df = 0;
        } else if (jdf && jdf->type == J_NUMBER && jdf->num.is_int64 &&
                   jdf->num.i64 >= 1 && jdf->num.i64 <= 3) {
            df = (int32_t)jdf->num.i64;
        } else {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        int64_t limit = -1;
        if (jlim && jlim->type != J_NULL) {
            if (jlim->type != J_NUMBER || !jlim->num.is_int64 || jlim->num.i64 < 0) {
                out_error(b, B24_ERR_INVALID_ARGUMENT);
                return;
            }
            limit = jlim->num.i64;
        }
        B24ClassicDealResult res;
        B24Error err = b24_deal_classic(seed, df, limit, &res);
        if (err != B24_OK) { out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"result\":{\"hands\":[");
        for (size_t i = 0; i < res.hand_count; i++) {
            const B24ClassicDealtHand *dh = &res.hands[i];
            if (i > 0) out_ch(b, ',');
            out_raw(b, "{\"hand\":[");
            for (int k = 0; k < 4; k++) {
                if (k > 0) out_ch(b, ',');
                out_i64(b, dh->hand[k]);
            }
            out_raw(b, "],\"handKey\":");
            out_json_str(b, dh->hand_key);
            out_raw(b, ",\"slots\":[");
            for (int k = 0; k < 4; k++) {
                if (k > 0) out_ch(b, ',');
                out_raw(b, "{\"value\":");
                out_i64(b, dh->slots[k].value);
                out_raw(b, ",\"redHighlight\":");
                out_bool(b, dh->slots[k].red_highlight);
                out_raw(b, ",\"rotationDeg\":");
                out_i64(b, dh->slots[k].rotation_deg);
                out_ch(b, '}');
            }
            out_raw(b, "],\"analysis\":");
            out_hand_analysis(b, &dh->analysis);
            out_ch(b, '}');
        }
        out_raw(b, "],\"exhausted\":");
        out_bool(b, res.exhausted);
        out_raw(b, "}}");
        b24_classic_deal_free(&res);
        return;
    }

    if (strcmp(cmd, "deal_playing_cards") == 0) {
        const JVal *jdt = jobj_get(cmd_obj, "deckType");
        const JVal *jseed = jobj_get(cmd_obj, "seed");
        const JVal *jgs = jobj_get(cmd_obj, "guaranteedSolvable");
        const JVal *jlim = jobj_get(cmd_obj, "limit");
        const char *dt_s = NULL, *seed_s = NULL;
        B24DeckType dt;
        if (!jstr_ok(jdt, &dt_s) || !b24_deck_type_from_str(dt_s, &dt) ||
            dt == B24_DECK_CLASSIC_1_9 || !jstr_ok(jseed, &seed_s) ||
            !jgs || jgs->type != J_BOOL) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        uint64_t seed = 0;
        if (b24_parse_u64_decimal(seed_s, &seed) != B24_OK) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        int64_t limit = -1;
        if (jlim && jlim->type != J_NULL) {
            if (jlim->type != J_NUMBER || !jlim->num.is_int64 || jlim->num.i64 < 0) {
                out_error(b, B24_ERR_INVALID_ARGUMENT);
                return;
            }
            limit = jlim->num.i64;
        }
        B24PlayingCardDealResult res;
        B24Error err = b24_deal_playing_cards(dt, seed, jgs->bval, limit, &res);
        if (err != B24_OK) { out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"result\":{\"hands\":[");
        for (size_t i = 0; i < res.hand_count; i++) {
            const B24PlayingCardDealtHand *dh = &res.hands[i];
            if (i > 0) out_ch(b, ',');
            out_raw(b, "{\"cards\":[");
            for (int k = 0; k < 4; k++) {
                if (k > 0) out_ch(b, ',');
                out_raw(b, "{\"id\":");
                out_json_str(b, dh->cards[k].id);
                out_raw(b, ",\"rank\":");
                out_i64(b, dh->cards[k].rank);
                out_raw(b, ",\"suit\":");
                out_json_str(b, b24_suit_str(dh->cards[k].suit));
                out_ch(b, '}');
            }
            out_raw(b, "],\"hand\":[");
            for (int k = 0; k < 4; k++) {
                if (k > 0) out_ch(b, ',');
                out_i64(b, dh->hand[k]);
            }
            out_raw(b, "],\"handKey\":");
            out_json_str(b, dh->hand_key);
            out_raw(b, ",\"analysis\":");
            out_hand_analysis(b, &dh->analysis);
            out_ch(b, '}');
        }
        out_raw(b, "],\"exhausted\":");
        out_bool(b, res.exhausted);
        out_raw(b, "}}");
        b24_playing_deal_free(&res);
        return;
    }

    if (strcmp(cmd, "reducer_sequence") == 0) {
        int32_t hand[4];
        bool ok_ints = false;
        if (!extract_hand_array(jobj_get(cmd_obj, "hand"), hand, &ok_ints)) {
            out_error(b, B24_ERR_INVALID_HAND);
            return;
        }
        const JVal *jacts = jobj_get(cmd_obj, "actions");
        if (!jacts || jacts->type != J_ARRAY) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24ReducerState state;
        B24Error err = b24_reducer_init(&state, hand);
        if (err != B24_OK) { out_error(b, err); return; }

        out_raw(b, "{\"ok\":true,\"steps\":[{\"ok\":true,\"state\":");
        out_reducer_state(b, &state);
        out_ch(b, '}');

        for (size_t i = 0; i < jacts->arr.len; i++) {
            const JVal *act = jacts->arr.items[i];
            const JVal *jtype = jobj_get(act, "type");
            const char *type_s = NULL;
            if (!jstr_ok(jtype, &type_s)) {
                b24_reducer_free(&state);
                b->len = 0;
                out_error(b, B24_ERR_INVALID_ARGUMENT);
                return;
            }
            B24Error step_err = B24_OK;
            if (strcmp(type_s, "step") == 0) {
                const JVal *jl = jobj_get(act, "left");
                const JVal *jop = jobj_get(act, "op");
                const JVal *jr = jobj_get(act, "right");
                B24Op op = B24_OP_ADD;
                if (!jl || jl->type != J_NUMBER || !jl->num.is_int64 ||
                    !jr || jr->type != J_NUMBER || !jr->num.is_int64 ||
                    !jop || jop->type != J_STRING) {
                    b24_reducer_free(&state);
                    b->len = 0;
                    out_error(b, B24_ERR_INVALID_ARGUMENT);
                    return;
                }
                const char *op_s = NULL;
                if (!jstr_ok(jop, &op_s) || !b24_op_from_str(op_s, &op)) {
                    step_err = B24_ERR_INVALID_OP;
                } else {
                    step_err = b24_reducer_step(&state, (int32_t)jl->num.i64, op, (int32_t)jr->num.i64);
                }
            } else if (strcmp(type_s, "undo") == 0) {
                step_err = b24_reducer_undo(&state);
            } else if (strcmp(type_s, "reset") == 0) {
                step_err = b24_reducer_reset(&state);
            } else {
                b24_reducer_free(&state);
                b->len = 0;
                out_error(b, B24_ERR_INVALID_ARGUMENT);
                return;
            }

            if (step_err == B24_OK) {
                out_raw(b, ",{\"ok\":true,\"state\":");
                out_reducer_state(b, &state);
                out_ch(b, '}');
            } else {
                out_raw(b, ",{\"ok\":false,\"error\":");
                out_json_str(b, b24_error_code_str(step_err));
                out_raw(b, ",\"state\":");
                out_reducer_state(b, &state);
                out_ch(b, '}');
            }
        }
        out_raw(b, "]}");
        b24_reducer_free(&state);
        return;
    }

    if (strcmp(cmd, "verify_expr") == 0) {
        int32_t hand[4];
        bool ok_ints = false;
        if (!extract_hand_array(jobj_get(cmd_obj, "hand"), hand, &ok_ints)) {
            out_error(b, B24_ERR_INVALID_HAND);
            return;
        }
        const JVal *jinp = jobj_get(cmd_obj, "input");
        if (!jinp || jinp->type != J_STRING) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24VerifyResult res;
        B24Error err = b24_verify_expression(hand, jinp->str.data, jinp->str.len, &res);
        if (err != B24_OK) { out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"value\":");
        out_rational(b, res.value);
        out_raw(b, ",\"equals24\":");
        out_bool(b, res.equals24);
        out_raw(b, ",\"canonicalKey\":");
        out_json_str(b, res.canonical_key);
        out_raw(b, ",\"normalizedExpr\":");
        out_json_str(b, res.normalized_expr);
        out_ch(b, '}');
        b24_verify_result_free(&res);
        return;
    }

    if (strcmp(cmd, "splitmix_draws") == 0) {
        const JVal *jseed = jobj_get(cmd_obj, "seed");
        const JVal *jcnt = jobj_get(cmd_obj, "count");
        const char *seed_s = NULL;
        if (!jstr_ok(jseed, &seed_s) || !jcnt || jcnt->type != J_NUMBER ||
            !jcnt->num.is_int64 || jcnt->num.i64 < 0) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        uint64_t seed = 0;
        if (b24_parse_u64_decimal(seed_s, &seed) != B24_OK) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24SplitMix64 rng;
        b24_splitmix64_init(&rng, seed);
        out_raw(b, "{\"ok\":true,\"draws\":[");
        for (int64_t i = 0; i < jcnt->num.i64; i++) {
            if (i > 0) out_ch(b, ',');
            char buf[32];
            snprintf(buf, sizeof(buf), "%" PRIu64, b24_splitmix64_next(&rng));
            out_json_str(b, buf);
        }
        out_raw(b, "]}");
        return;
    }

    if (strcmp(cmd, "splitmix_next_below") == 0) {
        const JVal *jseed = jobj_get(cmd_obj, "seed");
        const JVal *jbnds = jobj_get(cmd_obj, "bounds");
        const char *seed_s = NULL;
        if (!jstr_ok(jseed, &seed_s) || !jbnds || jbnds->type != J_ARRAY) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        uint64_t seed = 0;
        if (b24_parse_u64_decimal(seed_s, &seed) != B24_OK) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24SplitMix64 rng;
        b24_splitmix64_init(&rng, seed);
        out_raw(b, "{\"ok\":true,\"values\":[");
        for (size_t i = 0; i < jbnds->arr.len; i++) {
            const JVal *jb = jbnds->arr.items[i];
            const char *bnd_s = NULL;
            if (!jstr_ok(jb, &bnd_s)) {
                b->len = 0;
                out_error(b, B24_ERR_INVALID_ARGUMENT);
                return;
            }
            uint64_t bound = 0;
            if (b24_parse_u64_decimal(bnd_s, &bound) != B24_OK) {
                b->len = 0;
                out_error(b, B24_ERR_INVALID_ARGUMENT);
                return;
            }
            uint64_t val = 0;
            B24Error err = b24_splitmix64_next_below(&rng, bound, &val);
            if (err != B24_OK) {
                b->len = 0;
                out_error(b, err);
                return;
            }
            if (i > 0) out_ch(b, ',');
            char buf[32];
            snprintf(buf, sizeof(buf), "%" PRIu64, val);
            out_json_str(b, buf);
        }
        out_raw(b, "]}");
        return;
    }

    if (strcmp(cmd, "bot_decision") == 0) {
        const JVal *jseed = jobj_get(cmd_obj, "seed");
        const JVal *jskill = jobj_get(cmd_obj, "skillLevel");
        int32_t hand[4];
        bool ok_ints = false;
        if (!extract_hand_array(jobj_get(cmd_obj, "hand"), hand, &ok_ints)) {
            out_error(b, B24_ERR_INVALID_HAND);
            return;
        }
        B24SkillLevel skill;
        const char *seed_s = NULL, *skill_s = NULL;
        if (!jstr_ok(jseed, &seed_s) || !jstr_ok(jskill, &skill_s) ||
            !b24_skill_from_str(skill_s, &skill)) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        uint64_t seed = 0;
        if (b24_parse_u64_decimal(seed_s, &seed) != B24_OK) {
            out_error(b, B24_ERR_INVALID_ARGUMENT);
            return;
        }
        B24BotDecision dec;
        B24Error err = b24_simulate_bot_decision(seed, hand, skill, &dec);
        if (err != B24_OK) { out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"decision\":{\"willSolve\":");
        out_bool(b, dec.will_solve);
        out_raw(b, ",\"claimTimeMs\":");
        out_i64(b, dec.claim_time_ms);
        out_raw(b, ",\"solveDurationMs\":");
        out_i64(b, dec.solve_duration_ms);
        out_raw(b, ",\"chosenSolution\":");
        if (dec.has_chosen_solution) out_solution_summary(b, &dec.chosen_solution);
        else out_raw(b, "null");
        out_raw(b, ",\"executionSteps\":[");
        for (size_t i = 0; i < dec.execution_step_count; i++) {
            if (i > 0) out_ch(b, ',');
            out_raw(b, "{\"leftTileId\":");
            out_i64(b, dec.execution_steps[i].left_tile_id);
            out_raw(b, ",\"op\":");
            out_json_str(b, b24_op_str(dec.execution_steps[i].op));
            out_raw(b, ",\"rightTileId\":");
            out_i64(b, dec.execution_steps[i].right_tile_id);
            out_ch(b, '}');
        }
        out_raw(b, "]}}");
        b24_bot_decision_free(&dec);
        return;
    }

    if (strcmp(cmd, "telemetry_summarize") == 0) {
        const JVal *jrecs = jobj_get(cmd_obj, "records");
        if (!jrecs || jrecs->type != J_ARRAY) {
            out_error(b, B24_ERR_INVALID_TELEMETRY_RECORD);
            return;
        }
        size_t n = jrecs->arr.len;
        B24SolveRecord *recs = n > 0 ? (B24SolveRecord *)calloc(n, sizeof(B24SolveRecord)) : NULL;
        if (n > 0 && !recs) {
            out_error(b, B24_ERR_OUT_OF_MEMORY);
            return;
        }
        for (size_t i = 0; i < n; i++) {
            const JVal *jr = jrecs->arr.items[i];
            if (!jr || jr->type != J_OBJECT) {
                free(recs);
                out_error(b, B24_ERR_INVALID_TELEMETRY_RECORD);
                return;
            }
            const JVal *jhk = jobj_get(jr, "handKey");
            const JVal *jdt = jobj_get(jr, "deckType");
            const JVal *jmd = jobj_get(jr, "mathDots");
            const JVal *jsm = jobj_get(jr, "solveMs");
            const JVal *jhu = jobj_get(jr, "hintsUsed");
            const JVal *jsv = jobj_get(jr, "solved");
            B24DeckType dt;
            const char *hk_s = NULL, *dt_s = NULL;
            if (!jstr_ok(jhk, &hk_s) || jhk->str.len >= sizeof(recs[i].hand_key) ||
                !jstr_ok(jdt, &dt_s) || !b24_deck_type_from_str(dt_s, &dt) ||
                !jmd || jmd->type != J_NUMBER || !jmd->num.is_int64 ||
                !jsm || jsm->type != J_NUMBER || !jsm->num.is_int64 ||
                !jhu || jhu->type != J_NUMBER || !jhu->num.is_int64 ||
                !jsv || jsv->type != J_BOOL) {
                free(recs);
                out_error(b, B24_ERR_INVALID_TELEMETRY_RECORD);
                return;
            }
            memcpy(recs[i].hand_key, hk_s, jhk->str.len + 1);
            recs[i].deck_type = dt;
            recs[i].math_dots = (jmd->num.i64 >= INT32_MIN && jmd->num.i64 <= INT32_MAX)
                                    ? (int32_t)jmd->num.i64
                                    : -1;
            recs[i].solve_ms = jsm->num.i64;
            recs[i].hints_used = (jhu->num.i64 >= INT32_MIN && jhu->num.i64 <= INT32_MAX)
                                     ? (int32_t)jhu->num.i64
                                     : -1;
            recs[i].solved = jsv->bval;
        }
        B24TelemetrySummary sum;
        B24Error err = b24_telemetry_summarize(recs, n, &sum);
        free(recs);
        if (err != B24_OK) { out_error(b, err); return; }
        out_raw(b, "{\"ok\":true,\"summary\":{\"tiers\":[");
        for (size_t i = 0; i < sum.tier_count; i++) {
            const B24TierSummary *t = &sum.tiers[i];
            if (i > 0) out_ch(b, ',');
            out_raw(b, "{\"deckType\":");
            out_json_str(b, b24_deck_type_str(t->deck_type));
            out_raw(b, ",\"mathDots\":");
            out_i64(b, t->math_dots);
            out_raw(b, ",\"attempts\":");
            out_u64(b, (uint64_t)t->attempts);
            out_raw(b, ",\"solvedCount\":");
            out_u64(b, (uint64_t)t->solved_count);
            out_raw(b, ",\"solveRate\":{\"solved\":");
            out_u64(b, (uint64_t)t->solved_count);
            out_raw(b, ",\"attempts\":");
            out_u64(b, (uint64_t)t->attempts);
            out_raw(b, "},\"medianSolveMs\":");
            if (t->has_median_solve_ms) out_i64(b, t->median_solve_ms); else out_raw(b, "null");
            out_ch(b, '}');
        }
        out_raw(b, "],\"hands\":[");
        for (size_t i = 0; i < sum.hand_count; i++) {
            const B24HandSummary *h = &sum.hands[i];
            if (i > 0) out_ch(b, ',');
            out_raw(b, "{\"deckType\":");
            out_json_str(b, b24_deck_type_str(h->deck_type));
            out_raw(b, ",\"mathDots\":");
            out_i64(b, h->math_dots);
            out_raw(b, ",\"handKey\":");
            out_json_str(b, h->hand_key);
            out_raw(b, ",\"attempts\":");
            out_u64(b, (uint64_t)h->attempts);
            out_raw(b, ",\"solvedCount\":");
            out_u64(b, (uint64_t)h->solved_count);
            out_raw(b, ",\"solveRate\":{\"solved\":");
            out_u64(b, (uint64_t)h->solved_count);
            out_raw(b, ",\"attempts\":");
            out_u64(b, (uint64_t)h->attempts);
            out_raw(b, "},\"medianSolveMs\":");
            if (h->has_median_solve_ms) out_i64(b, h->median_solve_ms); else out_raw(b, "null");
            out_raw(b, ",\"drift\":");
            out_json_str(b, b24_drift_str(h->drift));
            out_ch(b, '}');
        }
        out_raw(b, "]}}");
        b24_telemetry_summary_free(&sum);
        return;
    }

    out_error(b, B24_ERR_INVALID_ARGUMENT);
}

/* -------------------------------------------------------------------------
 * Self-Test Suite (N1-N7, Repeated Requests, Partial-Allocation Failures)
 * ------------------------------------------------------------------------- */

static int run_self_test(void) {
    /* N1: syntax -> DIV_BY_ZERO -> raw |x| <= Int64.max */
    B24Rational r;
    if (b24_rational_parse_strings("+5", "0", &r) != B24_ERR_INVALID_ARGUMENT) return 1;
    if (b24_rational_parse_strings("340282366920938463463374607431768211456", "0", &r) != B24_ERR_DIV_BY_ZERO) return 2;
    if (b24_rational_parse_strings("18446744073709551614", "2", &r) != B24_ERR_OVERFLOW) return 3;
    if (b24_rational_parse_strings("9223372036854775807", "2", &r) != B24_OK) return 4;
    B24Rational sum;
    if (b24_rational_eval_op(r, B24_OP_ADD, r, &sum) != B24_OK || sum.num != INT64_MAX || sum.den != 1) return 5;
    B24Rational one = {1, 1};
    if (b24_rational_eval_op(sum, B24_OP_ADD, one, &r) != B24_ERR_OVERFLOW) return 6;

    /* N2 & N3: unsigned ASCII seed & nextBelow(UINT64_MAX) */
    uint64_t u64 = 0;
    if (b24_parse_u64_decimal("18446744073709551615", &u64) != B24_OK || u64 != UINT64_MAX) return 7;
    if (b24_parse_u64_decimal("18446744073709551616", &u64) != B24_ERR_INVALID_ARGUMENT) return 8;
    if (b24_parse_u64_decimal("-0", &u64) != B24_ERR_INVALID_ARGUMENT) return 9;
    B24SplitMix64 rng;
    b24_splitmix64_init(&rng, 42);
    uint64_t nb = 0;
    if (b24_splitmix64_next_below(&rng, 0, &nb) != B24_ERR_INVALID_ARGUMENT) return 10;
    if (b24_splitmix64_next_below(&rng, UINT64_MAX, &nb) != B24_OK) return 11;

    /* N6: Kelvin sign U+212A (E2 84 AA) vs 'K' (4B) both orders */
    const char *kelvin = "\xE2\x84\xAA";
    const char *ascii_k = "K";
    if (!(b24_cmp_utf8_bytes(ascii_k, kelvin) < 0 && b24_cmp_utf8_bytes(kelvin, ascii_k) > 0)) return 12;

    /* N7: Negative additive full-bag swap with zero term */
    const char *e1 = "((3 - 3) * 4 + 2) - 8";
    const char *e2 = "8 - ((3 - 3) * 4 + 2)";
    B24AstNode *a1 = NULL, *a2 = NULL;
    if (b24_parse_normalized_expr(e1, strlen(e1), &a1) != B24_OK) return 13;
    if (b24_parse_normalized_expr(e2, strlen(e2), &a2) != B24_OK) return 14;
    B24Rational v1, v2;
    int s1 = 0, s2 = 0;
    char *k1 = NULL, *k2 = NULL;
    if (b24_ast_canonicalize(a1, &v1, &s1, &k1) != B24_OK) return 15;
    if (b24_ast_canonicalize(a2, &v2, &s2, &k2) != B24_OK) return 16;
    if (strcmp(k1, "-:S([L(8)]|[L(2),P([L(4),S([L(3)]|[L(3)])]|[])])") != 0) return 17;
    if (strcmp(k2, "+:S([L(8),P([L(4),S([L(3)]|[L(3)])]|[])]|[L(2)])") != 0) return 18;
    free(k1);
    free(k2);
    b24_ast_free(a1);
    b24_ast_free(a2);

    /* Repeated requests leak check */
    int32_t h3388[4] = {3, 3, 8, 8};
    for (int iter = 0; iter < 5; iter++) {
        B24HandAnalysis an;
        if (b24_solve_hand(h3388, &an) != B24_OK) return 19;
        for (int tier = 1; tier <= 3; tier++) {
            B24Hint hint;
            if (b24_get_hint(&an, tier, &hint) != B24_OK) return 20;
            b24_hint_free(&hint);
        }
        b24_hand_analysis_free(&an);

        B24VerifyResult vr;
        const char *expr = "8 / (3 - 8 / 3)";
        if (b24_verify_expression(h3388, expr, strlen(expr), &vr) != B24_OK || !vr.equals24) return 21;
        b24_verify_result_free(&vr);

        B24ClassicDealResult cdr;
        if (b24_deal_classic(42, 0, 5, &cdr) != B24_OK) return 22;
        b24_classic_deal_free(&cdr);

        B24PlayingCardDealResult pdr;
        if (b24_deal_playing_cards(B24_DECK_PLAYING_AK, 42, true, 5, &pdr) != B24_OK) return 23;
        b24_playing_deal_free(&pdr);

        B24BotDecision bd;
        if (b24_simulate_bot_decision(17, h3388, B24_SKILL_MASTER, &bd) != B24_OK) return 24;
        b24_bot_decision_free(&bd);
    }

    /* Partial-allocation failure tests across solver, reducer, verify, deals, telemetry (0 leaks!) */
    for (int64_t fail_at = 0; fail_at < 40; fail_at++) {
        b24_test_set_alloc_fail_countdown(fail_at);
        B24HandAnalysis an;
        if (b24_solve_hand(h3388, &an) == B24_OK) {
            b24_hand_analysis_free(&an);
        }

        b24_test_set_alloc_fail_countdown(fail_at);
        B24ReducerState rs;
        if (b24_reducer_init(&rs, h3388) == B24_OK) {
            b24_reducer_step(&rs, 2, B24_OP_DIV, 0);
            b24_reducer_step(&rs, 1, B24_OP_SUB, 4);
            b24_reducer_undo(&rs);
            b24_reducer_reset(&rs);
            b24_reducer_free(&rs);
        }

        b24_test_set_alloc_fail_countdown(fail_at);
        B24VerifyResult vr;
        const char *expr = "8 / (3 - 8 / 3)";
        if (b24_verify_expression(h3388, expr, strlen(expr), &vr) == B24_OK) {
            b24_verify_result_free(&vr);
        }

        b24_test_set_alloc_fail_countdown(fail_at);
        B24SolveRecord recs[3] = {
            {"1,2,3,4", B24_DECK_CLASSIC_1_9, 1, 800, 0, true},
            {"1,2,3,4", B24_DECK_CLASSIC_1_9, 1, 900, 1, true},
            {"2,2,2,3", B24_DECK_CLASSIC_1_9, 1, 1200, 0, false},
        };
        B24TelemetrySummary ts;
        if (b24_telemetry_summarize(recs, 3, &ts) == B24_OK) {
            b24_telemetry_summary_free(&ts);
        }
    }
    b24_test_set_alloc_fail_countdown(-1);

    /* Separate deal partial-alloc failure check */
    for (int64_t fail_at = 0; fail_at < 20; fail_at++) {
        b24_test_set_alloc_fail_countdown(fail_at);
        B24PlayingCardDealResult pdr;
        if (b24_deal_playing_cards(B24_DECK_PLAYING_A10, 42, true, 3, &pdr) == B24_OK) {
            b24_playing_deal_free(&pdr);
        }
    }
    b24_test_set_alloc_fail_countdown(-1);

    /* B2: Bounded JSON nesting depth & bounded canonical_ast input/recursion */
    {
        size_t deep_len = 100000;
        char *deep_json = (char *)malloc(deep_len + 1);
        if (!deep_json) return 25;
        memset(deep_json, '[', deep_len);
        deep_json[deep_len] = '\0';
        if (jparse_line(deep_json, deep_len) != NULL) { free(deep_json); return 26; }
        free(deep_json);

        /* 60,000-term canonical_ast ("1+1+...") -> INPUT_TOO_LONG, zero stack overflow */
        size_t term_count = 60000;
        size_t long_len = term_count * 2 - 1;
        char *long_expr = (char *)malloc(long_len + 1);
        if (!long_expr) return 27;
        for (size_t i = 0; i < term_count; i++) {
            long_expr[i * 2] = '1';
            if (i + 1 < term_count) long_expr[i * 2 + 1] = '+';
        }
        long_expr[long_len] = '\0';
        B24AstNode *long_ast = NULL;
        if (b24_parse_normalized_expr(long_expr, long_len, &long_ast) != B24_ERR_INPUT_TOO_LONG ||
            long_ast != NULL) {
            b24_ast_free(long_ast);
            free(long_expr);
            return 28;
        }
        free(long_expr);

        /* > 64 nested parens within 128 bytes -> SYNTAX_ERROR */
        char paren_expr[67];
        memset(paren_expr, '(', 65);
        paren_expr[65] = '1';
        paren_expr[66] = '\0';
        B24AstNode *paren_ast = NULL;
        if (b24_parse_normalized_expr(paren_expr, 66, &paren_ast) != B24_ERR_SYNTAX_ERROR ||
            paren_ast != NULL) {
            b24_ast_free(paren_ast);
            return 29;
        }
    }

    printf("C11 engine self-test PASS (N1-N7 + repeated + partial-alloc + depth/length bounds)\n");
    return 0;
}

/* -------------------------------------------------------------------------
 * NDJSON Line Reader & Main
 * ------------------------------------------------------------------------- */

static char *read_line_dyn(FILE *fp, size_t *out_len) {
    size_t cap = 256, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    int ch;
    while ((ch = fgetc(fp)) != EOF) {
        if (ch == '\n') break;
        if (len + 2 > cap) {
            size_t nc = cap * 2;
            char *nb = (char *)realloc(buf, nc);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
            cap = nc;
        }
        buf[len++] = (char)ch;
    }
    if (ch == EOF && len == 0) {
        free(buf);
        return NULL;
    }
    if (len > 0 && buf[len - 1] == '\r') len--;
    buf[len] = '\0';
    *out_len = len;
    return buf;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--self-test") == 0) {
        return run_self_test();
    }

    FILE *fp = stdin;
    if (argc >= 2) {
        fp = fopen(argv[1], "rb");
        if (!fp) {
            fprintf(stderr, "Failed to open %s\n", argv[1]);
            return 1;
        }
    }

    size_t line_len = 0;
    char *line = NULL;
    while ((line = read_line_dyn(fp, &line_len)) != NULL) {
        bool only_ws = true;
        for (size_t i = 0; i < line_len; i++) {
            if (line[i] != ' ' && line[i] != '\t' && line[i] != '\r') {
                only_ws = false;
                break;
            }
        }
        if (only_ws) {
            free(line);
            continue;
        }
        JVal *cmd_obj = jparse_line(line, line_len);
        free(line);
        OutBuf ob;
        out_init(&ob);
        if (!cmd_obj || cmd_obj->type != J_OBJECT) {
            jval_free(cmd_obj);
            out_error(&ob, B24_ERR_INVALID_ARGUMENT);
        } else {
            exec_command(cmd_obj, &ob);
            jval_free(cmd_obj);
        }
        if (!ob.data) {
            fprintf(stderr, "Out of memory writing JSON response\n");
            if (fp != stdin) fclose(fp);
            return 1;
        }
        fwrite(ob.data, 1, ob.len, stdout);
        fputc('\n', stdout);
        free(ob.data);
    }

    if (fp != stdin) fclose(fp);
    return 0;
}
