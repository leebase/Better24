#include "b24_engine.h"

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef __SIZEOF_INT128__
#error "__int128 compiler extension is required for exact 128-bit rational arithmetic"
#endif
_Static_assert(__SIZEOF_INT128__ == 16, "__int128 must be 16 bytes");

typedef __int128 b24_i128;

#define B24_RATIONAL_MAX INT64_MAX

/* -------------------------------------------------------------------------
 * Testable Memory Allocation Helpers
 * ------------------------------------------------------------------------- */

static int64_t g_alloc_fail_countdown = -1;

void b24_test_set_alloc_fail_countdown(int64_t countdown) {
    g_alloc_fail_countdown = countdown;
}

static bool should_fail_alloc(void) {
    if (g_alloc_fail_countdown < 0) {
        return false;
    }
    if (g_alloc_fail_countdown == 0) {
        return true;
    }
    g_alloc_fail_countdown--;
    return false;
}

static void *b24_malloc(size_t size) {
    if (should_fail_alloc()) {
        return NULL;
    }
    return malloc(size == 0 ? 1 : size);
}

static void *b24_calloc(size_t count, size_t elem_size) {
    if (should_fail_alloc()) {
        return NULL;
    }
    if (count > 0 && elem_size > SIZE_MAX / count) {
        return NULL;
    }
    return calloc(count == 0 ? 1 : count, elem_size == 0 ? 1 : elem_size);
}

static void *b24_realloc_array(void *ptr, size_t count, size_t elem_size) {
    if (should_fail_alloc()) {
        return NULL;
    }
    if (count > 0 && elem_size > SIZE_MAX / count) {
        return NULL;
    }
    size_t total = count * elem_size;
    return realloc(ptr, total == 0 ? 1 : total);
}

static char *b24_strdup_len(const char *s, size_t len) {
    char *copy = (char *)b24_malloc(len + 1);
    if (!copy) {
        return NULL;
    }
    if (len > 0) {
        memcpy(copy, s, len);
    }
    copy[len] = '\0';
    return copy;
}

static char *b24_strdup(const char *s) {
    return b24_strdup_len(s, strlen(s));
}

/* -------------------------------------------------------------------------
 * String / Enum Helpers
 * ------------------------------------------------------------------------- */

const char *b24_error_code_str(B24Error err) {
    switch (err) {
        case B24_OK: return "OK";
        case B24_ERR_DIV_BY_ZERO: return "DIV_BY_ZERO";
        case B24_ERR_OVERFLOW: return "OVERFLOW";
        case B24_ERR_INVALID_HAND: return "INVALID_HAND";
        case B24_ERR_INVALID_OP: return "INVALID_OP";
        case B24_ERR_TERMINAL_STATE: return "TERMINAL_STATE";
        case B24_ERR_SAME_TILE: return "SAME_TILE";
        case B24_ERR_UNKNOWN_TILE: return "UNKNOWN_TILE";
        case B24_ERR_INPUT_TOO_LONG: return "INPUT_TOO_LONG";
        case B24_ERR_EMPTY_INPUT: return "EMPTY_INPUT";
        case B24_ERR_SYNTAX_ERROR: return "SYNTAX_ERROR";
        case B24_ERR_WRONG_NUMBERS: return "WRONG_NUMBERS";
        case B24_ERR_INVALID_TELEMETRY_RECORD: return "INVALID_TELEMETRY_RECORD";
        case B24_ERR_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
        case B24_ERR_OUT_OF_MEMORY: return "OUT_OF_MEMORY";
    }
    return "INVALID_ARGUMENT";
}

const char *b24_op_str(B24Op op) {
    switch (op) {
        case B24_OP_ADD: return "add";
        case B24_OP_SUB: return "sub";
        case B24_OP_MUL: return "mul";
        case B24_OP_DIV: return "div";
    }
    return "add";
}

bool b24_op_from_str(const char *s, B24Op *out_op) {
    if (!s || !out_op) return false;
    if (strcmp(s, "add") == 0) { *out_op = B24_OP_ADD; return true; }
    if (strcmp(s, "sub") == 0) { *out_op = B24_OP_SUB; return true; }
    if (strcmp(s, "mul") == 0) { *out_op = B24_OP_MUL; return true; }
    if (strcmp(s, "div") == 0) { *out_op = B24_OP_DIV; return true; }
    return false;
}

int b24_cmp_utf8_bytes(const char *a, const char *b) {
    const unsigned char *ua = (const unsigned char *)a;
    const unsigned char *ub = (const unsigned char *)b;
    while (*ua && *ua == *ub) {
        ua++;
        ub++;
    }
    if (*ua == *ub) {
        return 0;
    }
    return (*ua < *ub) ? -1 : 1;
}

static int cmp_str_ptr(const void *pa, const void *pb) {
    const char *const *a = (const char *const *)pa;
    const char *const *b = (const char *const *)pb;
    return b24_cmp_utf8_bytes(*a, *b);
}

const char *b24_reducer_status_str(B24ReducerStatus status) {
    switch (status) {
        case B24_STATUS_IN_PROGRESS: return "in_progress";
        case B24_STATUS_SOLVED: return "solved";
        case B24_STATUS_DEAD_END: return "dead_end";
    }
    return "in_progress";
}

const char *b24_deck_type_str(B24DeckType dt) {
    switch (dt) {
        case B24_DECK_CLASSIC_1_9: return "classic_1_9";
        case B24_DECK_PLAYING_A10: return "playing_cards_a10";
        case B24_DECK_PLAYING_AK: return "playing_cards_ak";
    }
    return "classic_1_9";
}

bool b24_deck_type_from_str(const char *s, B24DeckType *out) {
    if (!s || !out) return false;
    if (strcmp(s, "classic_1_9") == 0) { *out = B24_DECK_CLASSIC_1_9; return true; }
    if (strcmp(s, "playing_cards_a10") == 0) { *out = B24_DECK_PLAYING_A10; return true; }
    if (strcmp(s, "playing_cards_ak") == 0) { *out = B24_DECK_PLAYING_AK; return true; }
    return false;
}

const char *b24_suit_str(B24Suit suit) {
    switch (suit) {
        case B24_SUIT_SPADES: return "spades";
        case B24_SUIT_HEARTS: return "hearts";
        case B24_SUIT_DIAMONDS: return "diamonds";
        case B24_SUIT_CLUBS: return "clubs";
    }
    return "spades";
}

const char *b24_skill_str(B24SkillLevel skill) {
    switch (skill) {
        case B24_SKILL_EASY: return "easy";
        case B24_SKILL_MEDIUM: return "medium";
        case B24_SKILL_HARD: return "hard";
        case B24_SKILL_MASTER: return "master";
    }
    return "easy";
}

bool b24_skill_from_str(const char *s, B24SkillLevel *out) {
    if (!s || !out) return false;
    if (strcmp(s, "easy") == 0) { *out = B24_SKILL_EASY; return true; }
    if (strcmp(s, "medium") == 0) { *out = B24_SKILL_MEDIUM; return true; }
    if (strcmp(s, "hard") == 0) { *out = B24_SKILL_HARD; return true; }
    if (strcmp(s, "master") == 0) { *out = B24_SKILL_MASTER; return true; }
    return false;
}

const char *b24_drift_str(B24Drift drift) {
    switch (drift) {
        case B24_DRIFT_INSUFFICIENT_DATA: return "insufficient_data";
        case B24_DRIFT_EASIER_THAN_MATH: return "easier_than_math";
        case B24_DRIFT_HARDER_THAN_MATH: return "harder_than_math";
        case B24_DRIFT_MATCHES: return "matches";
    }
    return "insufficient_data";
}

/* -------------------------------------------------------------------------
 * Dynamic String Builder (Pure C11, Checked Allocations)
 * ------------------------------------------------------------------------- */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
    bool oom;
} B24StrBuf;

static void sb_init(B24StrBuf *sb) {
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
    sb->oom = false;
}

static void sb_free(B24StrBuf *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

static bool sb_reserve(B24StrBuf *sb, size_t extra) {
    if (sb->oom) return false;
    if (extra > SIZE_MAX - sb->len - 1) {
        sb->oom = true;
        return false;
    }
    size_t needed = sb->len + extra + 1;
    if (needed <= sb->cap) return true;
    size_t new_cap = sb->cap == 0 ? 64 : sb->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2) {
            new_cap = needed;
            break;
        }
        new_cap *= 2;
    }
    char *next = (char *)b24_realloc_array(sb->data, new_cap, 1);
    if (!next) {
        sb->oom = true;
        return false;
    }
    sb->data = next;
    sb->cap = new_cap;
    return true;
}

static void sb_append_len(B24StrBuf *sb, const char *s, size_t n) {
    if (!sb_reserve(sb, n)) return;
    if (n > 0) {
        memcpy(sb->data + sb->len, s, n);
        sb->len += n;
    }
    sb->data[sb->len] = '\0';
}

static void sb_append(B24StrBuf *sb, const char *s) {
    sb_append_len(sb, s, strlen(s));
}

static void sb_append_char(B24StrBuf *sb, char c) {
    sb_append_len(sb, &c, 1);
}

static char *sb_take(B24StrBuf *sb) {
    if (sb->oom) {
        sb_free(sb);
        return NULL;
    }
    if (!sb->data) {
        return b24_strdup("");
    }
    char *res = sb->data;
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
    return res;
}

/* -------------------------------------------------------------------------
 * Exact 128-bit Rational Arithmetic (A1, N1)
 * ------------------------------------------------------------------------- */

static b24_i128 abs_i128(b24_i128 x) {
    return x < 0 ? -x : x;
}

static b24_i128 gcd_i128(b24_i128 a, b24_i128 b) {
    b24_i128 x = abs_i128(a);
    b24_i128 y = abs_i128(b);
    while (y != 0) {
        b24_i128 t = x % y;
        x = y;
        y = t;
    }
    return x;
}

static B24Error make_rational_i128(b24_i128 num, b24_i128 den, B24Rational *out) {
    if (den == 0) {
        return B24_ERR_DIV_BY_ZERO;
    }
    if (num == 0) {
        out->num = 0;
        out->den = 1;
        return B24_OK;
    }
    b24_i128 n = num;
    b24_i128 d = den;
    if (d < 0) {
        n = -n;
        d = -d;
    }
    b24_i128 g = gcd_i128(n, d);
    n /= g;
    d /= g;
    b24_i128 abs_n = abs_i128(n);
    if (abs_n > (b24_i128)B24_RATIONAL_MAX || d < 1 || d > (b24_i128)B24_RATIONAL_MAX) {
        return B24_ERR_OVERFLOW;
    }
    out->num = (int64_t)n;
    out->den = (int64_t)d;
    return B24_OK;
}

B24Error b24_rational_make(int64_t num, int64_t den, B24Rational *out) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    return make_rational_i128((b24_i128)num, (b24_i128)den, out);
}

static bool parse_signed_decimal_str(
    const char *s,
    bool *out_is_zero,
    bool *out_in_range,
    int64_t *out_val
) {
    if (!s || s[0] == '\0') {
        return false;
    }
    size_t idx = 0;
    bool neg = false;
    if (s[idx] == '-') {
        neg = true;
        idx++;
        if (s[idx] == '\0') {
            return false;
        }
    }
    if (s[idx] == '0') {
        if (s[idx + 1] != '\0') {
            return false;
        }
        *out_is_zero = true;
        *out_in_range = true;
        *out_val = 0;
        return true;
    }
    if (s[idx] < '1' || s[idx] > '9') {
        return false;
    }
    uint64_t mag = 0;
    bool in_range = true;
    for (; s[idx] != '\0'; idx++) {
        char ch = s[idx];
        if (ch < '0' || ch > '9') {
            return false;
        }
        if (in_range) {
            uint64_t digit = (uint64_t)(ch - '0');
            if (mag > ((uint64_t)B24_RATIONAL_MAX - digit) / 10ULL) {
                in_range = false;
            } else {
                mag = mag * 10ULL + digit;
            }
        }
    }
    *out_is_zero = false;
    *out_in_range = in_range;
    if (in_range) {
        int64_t signed_val = (int64_t)mag;
        *out_val = neg ? -signed_val : signed_val;
    } else {
        *out_val = 0;
    }
    return true;
}

B24Error b24_rational_parse_strings(const char *num_str, const char *den_str, B24Rational *out) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    bool num_zero = false, num_ok = false;
    bool den_zero = false, den_ok = false;
    int64_t num_val = 0, den_val = 0;

    /* N1: syntax -> DIV_BY_ZERO -> raw |x| <= Int64.max -> GCD reduce */
    if (!parse_signed_decimal_str(num_str, &num_zero, &num_ok, &num_val) ||
        !parse_signed_decimal_str(den_str, &den_zero, &den_ok, &den_val)) {
        return B24_ERR_INVALID_ARGUMENT;
    }
    if (den_zero) {
        return B24_ERR_DIV_BY_ZERO;
    }
    if (!num_ok || !den_ok) {
        return B24_ERR_OVERFLOW;
    }
    return make_rational_i128((b24_i128)num_val, (b24_i128)den_val, out);
}

B24Error b24_rational_eval_op(B24Rational a, B24Op op, B24Rational b, B24Rational *out) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    if (abs_i128((b24_i128)a.num) > B24_RATIONAL_MAX || a.den < 1 || a.den > B24_RATIONAL_MAX ||
        abs_i128((b24_i128)b.num) > B24_RATIONAL_MAX || b.den < 1 || b.den > B24_RATIONAL_MAX) {
        return B24_ERR_OVERFLOW;
    }
    b24_i128 an = (b24_i128)a.num;
    b24_i128 ad = (b24_i128)a.den;
    b24_i128 bn = (b24_i128)b.num;
    b24_i128 bd = (b24_i128)b.den;

    switch (op) {
        case B24_OP_ADD:
            return make_rational_i128(an * bd + bn * ad, ad * bd, out);
        case B24_OP_SUB:
            return make_rational_i128(an * bd - bn * ad, ad * bd, out);
        case B24_OP_MUL:
            return make_rational_i128(an * bn, ad * bd, out);
        case B24_OP_DIV:
            if (bn == 0) {
                return B24_ERR_DIV_BY_ZERO;
            }
            return make_rational_i128(an * bd, ad * bn, out);
    }
    return B24_ERR_INVALID_OP;
}

bool b24_rational_equal(B24Rational a, B24Rational b) {
    return a.num == b.num && a.den == b.den;
}

bool b24_rational_is_target24(B24Rational r) {
    return r.num == 24 && r.den == 1;
}

void b24_rational_format_display(B24Rational r, char *buf, size_t buf_size) {
    if (!buf || buf_size == 0) return;
    if (r.den == 1) {
        snprintf(buf, buf_size, "%" PRId64, r.num);
    } else {
        snprintf(buf, buf_size, "%" PRId64 "/%" PRId64, r.num, r.den);
    }
}

/* -------------------------------------------------------------------------
 * AST Formatting, Evaluation & Signed Structural Normal Form (A2, A3, N6, N7)
 * ------------------------------------------------------------------------- */

void b24_ast_free(B24AstNode *node) {
    if (!node) return;
    if (!node->is_leaf) {
        b24_ast_free(node->left);
        b24_ast_free(node->right);
    }
    free(node);
}

static int op_prec(B24Op op) {
    return (op == B24_OP_ADD || op == B24_OP_SUB) ? 1 : 2;
}

static int node_prec(const B24AstNode *node) {
    return node->is_leaf ? 3 : op_prec(node->op);
}

static void format_ast_sb(const B24AstNode *node, B24StrBuf *sb) {
    if (sb->oom) return;
    if (node->is_leaf) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%" PRId64, node->leaf_value);
        sb_append(sb, buf);
        return;
    }
    int p = op_prec(node->op);
    bool wrap_left = node_prec(node->left) < p;
    bool wrap_right = !node->right->is_leaf && node_prec(node->right) <= p;

    if (wrap_left) sb_append_char(sb, '(');
    format_ast_sb(node->left, sb);
    if (wrap_left) sb_append_char(sb, ')');

    switch (node->op) {
        case B24_OP_ADD: sb_append(sb, " + "); break;
        case B24_OP_SUB: sb_append(sb, " - "); break;
        case B24_OP_MUL: sb_append(sb, " * "); break;
        case B24_OP_DIV: sb_append(sb, " / "); break;
    }

    if (wrap_right) sb_append_char(sb, '(');
    format_ast_sb(node->right, sb);
    if (wrap_right) sb_append_char(sb, ')');
}

B24Error b24_ast_format(const B24AstNode *node, char **out_str) {
    if (!node || !out_str) return B24_ERR_INVALID_ARGUMENT;
    B24StrBuf sb;
    sb_init(&sb);
    format_ast_sb(node, &sb);
    char *res = sb_take(&sb);
    if (!res) return B24_ERR_OUT_OF_MEMORY;
    *out_str = res;
    return B24_OK;
}

static B24Error eval_ast_checked(const B24AstNode *node, B24Rational *out) {
    if (node->is_leaf) {
        return b24_rational_make(node->leaf_value, 1, out);
    }
    B24Rational lv, rv;
    B24Error err = eval_ast_checked(node->left, &lv);
    if (err != B24_OK) return err;
    err = eval_ast_checked(node->right, &rv);
    if (err != B24_OK) return err;
    return b24_rational_eval_op(lv, node->op, rv, out);
}

typedef struct {
    const B24AstNode *node;
    int polarity;
} BoundaryItem;

typedef struct {
    BoundaryItem *items;
    size_t len;
    size_t cap;
} BoundaryVec;

static void boundary_free(BoundaryVec *v) {
    free(v->items);
    v->items = NULL;
    v->len = 0;
    v->cap = 0;
}

static bool boundary_push(BoundaryVec *v, const B24AstNode *node, int polarity) {
    if (v->len == v->cap) {
        size_t next_cap = v->cap == 0 ? 8 : v->cap * 2;
        BoundaryItem *next = (BoundaryItem *)b24_realloc_array(v->items, next_cap, sizeof(BoundaryItem));
        if (!next) return false;
        v->items = next;
        v->cap = next_cap;
    }
    v->items[v->len].node = node;
    v->items[v->len].polarity = polarity;
    v->len++;
    return true;
}

static bool collect_additive(const B24AstNode *node, int polarity, BoundaryVec *out) {
    if (!node->is_leaf && (node->op == B24_OP_ADD || node->op == B24_OP_SUB)) {
        if (!collect_additive(node->left, polarity, out)) return false;
        int right_pol = (node->op == B24_OP_ADD) ? polarity : -polarity;
        return collect_additive(node->right, right_pol, out);
    }
    return boundary_push(out, node, polarity);
}

static bool collect_multiplicative(const B24AstNode *node, int polarity, BoundaryVec *out) {
    if (!node->is_leaf && (node->op == B24_OP_MUL || node->op == B24_OP_DIV)) {
        if (!collect_multiplicative(node->left, polarity, out)) return false;
        int right_pol = (node->op == B24_OP_MUL) ? polarity : -polarity;
        return collect_multiplicative(node->right, right_pol, out);
    }
    return boundary_push(out, node, polarity);
}

typedef struct {
    char **items;
    size_t len;
    size_t cap;
} StrVec;

static void strvec_free(StrVec *v) {
    for (size_t i = 0; i < v->len; i++) {
        free(v->items[i]);
    }
    free(v->items);
    v->items = NULL;
    v->len = 0;
    v->cap = 0;
}

static void strvec_free_shallow(StrVec *v) {
    free(v->items);
    v->items = NULL;
    v->len = 0;
    v->cap = 0;
}

static bool strvec_push_owned(StrVec *v, char *s) {
    if (!s) return false;
    if (v->len == v->cap) {
        size_t next_cap = v->cap == 0 ? 8 : v->cap * 2;
        char **next = (char **)b24_realloc_array(v->items, next_cap, sizeof(char *));
        if (!next) {
            return false;
        }
        v->items = next;
        v->cap = next_cap;
    }
    v->items[v->len++] = s;
    return true;
}

static char *format_bag_pair(char prefix, StrVec *left, StrVec *right) {
    if (left->len > 1) {
        qsort(left->items, left->len, sizeof(char *), cmp_str_ptr);
    }
    if (right->len > 1) {
        qsort(right->items, right->len, sizeof(char *), cmp_str_ptr);
    }
    B24StrBuf sb;
    sb_init(&sb);
    sb_append_char(&sb, prefix);
    sb_append(&sb, "([");
    for (size_t i = 0; i < left->len; i++) {
        if (i > 0) sb_append_char(&sb, ',');
        sb_append(&sb, left->items[i]);
    }
    sb_append(&sb, "]|[");
    for (size_t i = 0; i < right->len; i++) {
        if (i > 0) sb_append_char(&sb, ',');
        sb_append(&sb, right->items[i]);
    }
    sb_append(&sb, "])");
    return sb_take(&sb);
}

static B24Error normalize_node(
    const B24AstNode *node,
    B24Rational *out_val,
    int *out_sign,
    char **out_key
) {
    if (node->is_leaf) {
        B24Rational val;
        B24Error err = b24_rational_make(node->leaf_value, 1, &val);
        if (err != B24_OK) return err;
        char buf[40];
        snprintf(buf, sizeof(buf), "L(%" PRId64 ")", node->leaf_value);
        char *key = b24_strdup(buf);
        if (!key) return B24_ERR_OUT_OF_MEMORY;
        *out_val = val;
        *out_sign = (val.num > 0) ? 1 : (val.num < 0 ? -1 : 0);
        *out_key = key;
        return B24_OK;
    }

    B24Rational val;
    B24Error err = eval_ast_checked(node, &val);
    if (err != B24_OK) return err;

    if (node->op == B24_OP_ADD || node->op == B24_OP_SUB) {
        BoundaryVec boundary = {NULL, 0, 0};
        if (!collect_additive(node, 1, &boundary)) {
            boundary_free(&boundary);
            return B24_ERR_OUT_OF_MEMORY;
        }

        StrVec all_owned = {NULL, 0, 0};
        StrVec pos_terms = {NULL, 0, 0};
        StrVec neg_terms = {NULL, 0, 0};
        StrVec pos_zero = {NULL, 0, 0};
        StrVec pos_nz = {NULL, 0, 0};
        StrVec neg_nz = {NULL, 0, 0};

        for (size_t i = 0; i < boundary.len; i++) {
            B24Rational cv;
            int cs = 0;
            char *ck = NULL;
            err = normalize_node(boundary.items[i].node, &cv, &cs, &ck);
            if (err != B24_OK) {
                strvec_free(&all_owned);
                strvec_free_shallow(&pos_terms);
                strvec_free_shallow(&neg_terms);
                strvec_free_shallow(&pos_zero);
                strvec_free_shallow(&pos_nz);
                strvec_free_shallow(&neg_nz);
                boundary_free(&boundary);
                return err;
            }
            if (!strvec_push_owned(&all_owned, ck)) {
                free(ck);
                err = B24_ERR_OUT_OF_MEMORY;
                goto add_cleanup_err;
            }
            if (cs == 0) {
                if (!strvec_push_owned(&pos_terms, ck) || !strvec_push_owned(&pos_zero, ck)) {
                    err = B24_ERR_OUT_OF_MEMORY;
                    goto add_cleanup_err;
                }
            } else {
                int eff = boundary.items[i].polarity * cs;
                if (eff == 1) {
                    if (!strvec_push_owned(&pos_terms, ck) || !strvec_push_owned(&pos_nz, ck)) {
                        err = B24_ERR_OUT_OF_MEMORY;
                        goto add_cleanup_err;
                    }
                } else {
                    if (!strvec_push_owned(&neg_terms, ck) || !strvec_push_owned(&neg_nz, ck)) {
                        err = B24_ERR_OUT_OF_MEMORY;
                        goto add_cleanup_err;
                    }
                }
            }
        }

        char *key = NULL;
        int sign = 0;
        if (val.num > 0) {
            key = format_bag_pair('S', &pos_terms, &neg_terms);
            sign = 1;
        } else if (val.num < 0) {
            /* N7: swap full bags including zero terms */
            key = format_bag_pair('S', &neg_terms, &pos_terms);
            sign = -1;
        } else {
            StrVec p1 = {NULL, 0, 0};
            StrVec p2 = {NULL, 0, 0};
            bool ok = true;
            for (size_t i = 0; i < pos_zero.len && ok; i++) {
                ok = strvec_push_owned(&p1, pos_zero.items[i]) &&
                     strvec_push_owned(&p2, pos_zero.items[i]);
            }
            for (size_t i = 0; i < pos_nz.len && ok; i++) {
                ok = strvec_push_owned(&p1, pos_nz.items[i]);
            }
            for (size_t i = 0; i < neg_nz.len && ok; i++) {
                ok = strvec_push_owned(&p2, neg_nz.items[i]);
            }
            if (ok) {
                char *k1 = format_bag_pair('S', &p1, &neg_nz);
                char *k2 = format_bag_pair('S', &p2, &pos_nz);
                if (k1 && k2) {
                    if (b24_cmp_utf8_bytes(k1, k2) <= 0) {
                        key = k1;
                        free(k2);
                    } else {
                        key = k2;
                        free(k1);
                    }
                } else {
                    free(k1);
                    free(k2);
                }
            }
            strvec_free_shallow(&p1);
            strvec_free_shallow(&p2);
            sign = 0;
        }

        strvec_free(&all_owned);
        strvec_free_shallow(&pos_terms);
        strvec_free_shallow(&neg_terms);
        strvec_free_shallow(&pos_zero);
        strvec_free_shallow(&pos_nz);
        strvec_free_shallow(&neg_nz);
        boundary_free(&boundary);

        if (!key) return B24_ERR_OUT_OF_MEMORY;
        *out_val = val;
        *out_sign = sign;
        *out_key = key;
        return B24_OK;

add_cleanup_err:
        strvec_free(&all_owned);
        strvec_free_shallow(&pos_terms);
        strvec_free_shallow(&neg_terms);
        strvec_free_shallow(&pos_zero);
        strvec_free_shallow(&pos_nz);
        strvec_free_shallow(&neg_nz);
        boundary_free(&boundary);
        return err;
    }

    /* Multiplicative (* or /) */
    BoundaryVec boundary = {NULL, 0, 0};
    if (!collect_multiplicative(node, 1, &boundary)) {
        boundary_free(&boundary);
        return B24_ERR_OUT_OF_MEMORY;
    }
    StrVec num_factors = {NULL, 0, 0};
    StrVec den_factors = {NULL, 0, 0};
    size_t neg_count = 0;
    bool has_zero_num = false;

    for (size_t i = 0; i < boundary.len; i++) {
        B24Rational cv;
        int cs = 0;
        char *ck = NULL;
        err = normalize_node(boundary.items[i].node, &cv, &cs, &ck);
        if (err != B24_OK) {
            strvec_free(&num_factors);
            strvec_free(&den_factors);
            boundary_free(&boundary);
            return err;
        }
        if (boundary.items[i].polarity == 1) {
            if (!strvec_push_owned(&num_factors, ck)) {
                free(ck);
                strvec_free(&num_factors);
                strvec_free(&den_factors);
                boundary_free(&boundary);
                return B24_ERR_OUT_OF_MEMORY;
            }
            if (cs == 0) {
                has_zero_num = true;
            }
        } else {
            if (!strvec_push_owned(&den_factors, ck)) {
                free(ck);
                strvec_free(&num_factors);
                strvec_free(&den_factors);
                boundary_free(&boundary);
                return B24_ERR_OUT_OF_MEMORY;
            }
        }
        if (cs == -1) {
            neg_count++;
        }
    }

    char *key = format_bag_pair('P', &num_factors, &den_factors);
    strvec_free(&num_factors);
    strvec_free(&den_factors);
    boundary_free(&boundary);
    if (!key) return B24_ERR_OUT_OF_MEMORY;

    *out_val = val;
    *out_sign = has_zero_num ? 0 : ((neg_count % 2 == 0) ? 1 : -1);
    *out_key = key;
    return B24_OK;
}

B24Error b24_ast_canonicalize(
    const B24AstNode *node,
    B24Rational *out_value,
    int *out_sign,
    char **out_canonical_key
) {
    if (!node || !out_value || !out_sign || !out_canonical_key) {
        return B24_ERR_INVALID_ARGUMENT;
    }
    B24Rational val;
    B24Error err = eval_ast_checked(node, &val);
    if (err != B24_OK) {
        return err;
    }
    B24Rational norm_val;
    int sign = 0;
    char *inner_key = NULL;
    err = normalize_node(node, &norm_val, &sign, &inner_key);
    if (err != B24_OK) {
        return err;
    }
    size_t klen = strlen(inner_key);
    char *full_key = (char *)b24_malloc(klen + 3);
    if (!full_key) {
        free(inner_key);
        return B24_ERR_OUT_OF_MEMORY;
    }
    full_key[0] = (sign == 1) ? '+' : (sign == -1 ? '-' : '0');
    full_key[1] = ':';
    memcpy(full_key + 2, inner_key, klen + 1);
    free(inner_key);

    *out_value = val;
    *out_sign = sign;
    *out_canonical_key = full_key;
    return B24_OK;
}

/* -------------------------------------------------------------------------
 * Exhaustive 4-Card Solver & Difficulty Classification (A3)
 * ------------------------------------------------------------------------- */

bool b24_validate_hand(const int32_t hand[4]) {
    if (!hand) return false;
    for (int i = 0; i < 4; i++) {
        if (hand[i] < 1 || hand[i] > 24) return false;
    }
    return true;
}

void b24_format_hand_key(const int32_t hand[4], char out_key[16]) {
    int32_t s[4] = {hand[0], hand[1], hand[2], hand[3]};
    for (int i = 0; i < 4; i++) {
        for (int j = i + 1; j < 4; j++) {
            if (s[j] < s[i]) {
                int32_t t = s[i];
                s[i] = s[j];
                s[j] = t;
            }
        }
    }
    snprintf(out_key, 16, "%d,%d,%d,%d", s[0], s[1], s[2], s[3]);
}

/* Compact 7-node value-type tree for zero-allocation DFS over 4-card hands. */
typedef struct {
    bool is_leaf;
    int32_t leaf_value;
    B24Op op;
    int8_t left;
    int8_t right;
} CompactNode;

typedef struct {
    CompactNode nodes[7];
    uint8_t count;
    int8_t root;
} CompactTree;

typedef struct {
    B24Rational value;
    bool has_fraction;
    bool has_negative;
    bool uses_div;
    bool add_mul_only;
    int32_t complexity_score;
    bool is_binary;
    CompactTree tree;
} DerivItem;

static CompactTree compact_leaf(int32_t val) {
    CompactTree t;
    memset(&t, 0, sizeof(t));
    t.count = 1;
    t.root = 0;
    t.nodes[0].is_leaf = true;
    t.nodes[0].leaf_value = val;
    t.nodes[0].left = -1;
    t.nodes[0].right = -1;
    return t;
}

static CompactTree compact_merge(B24Op op, const CompactTree *lt, const CompactTree *rt) {
    CompactTree t;
    memset(&t, 0, sizeof(t));
    for (uint8_t i = 0; i < lt->count; i++) {
        t.nodes[i] = lt->nodes[i];
    }
    uint8_t offset = lt->count;
    for (uint8_t i = 0; i < rt->count; i++) {
        CompactNode cn = rt->nodes[i];
        if (!cn.is_leaf) {
            cn.left = (int8_t)(cn.left + offset);
            cn.right = (int8_t)(cn.right + offset);
        }
        t.nodes[offset + i] = cn;
    }
    uint8_t root_idx = (uint8_t)(offset + rt->count);
    t.nodes[root_idx].is_leaf = false;
    t.nodes[root_idx].op = op;
    t.nodes[root_idx].left = lt->root;
    t.nodes[root_idx].right = (int8_t)(rt->root + offset);
    t.count = (uint8_t)(root_idx + 1);
    t.root = (int8_t)root_idx;
    return t;
}

static void compact_to_stack_ast(const CompactTree *ct, B24AstNode nodes[7], const B24AstNode **out_root) {
    for (uint8_t i = 0; i < ct->count; i++) {
        nodes[i].is_leaf = ct->nodes[i].is_leaf;
        nodes[i].leaf_value = ct->nodes[i].leaf_value;
        nodes[i].op = ct->nodes[i].op;
        nodes[i].left = ct->nodes[i].left >= 0 ? &nodes[ct->nodes[i].left] : NULL;
        nodes[i].right = ct->nodes[i].right >= 0 ? &nodes[ct->nodes[i].right] : NULL;
    }
    *out_root = &nodes[ct->root];
}

static B24AstNode *compact_to_heap_ast(const CompactTree *ct, int8_t idx) {
    const CompactNode *cn = &ct->nodes[idx];
    B24AstNode *node = (B24AstNode *)b24_calloc(1, sizeof(B24AstNode));
    if (!node) return NULL;
    node->is_leaf = cn->is_leaf;
    node->leaf_value = cn->leaf_value;
    node->op = cn->op;
    if (!cn->is_leaf) {
        node->left = compact_to_heap_ast(ct, cn->left);
        if (!node->left) {
            b24_ast_free(node);
            return NULL;
        }
        node->right = compact_to_heap_ast(ct, cn->right);
        if (!node->right) {
            b24_ast_free(node);
            return NULL;
        }
    }
    return node;
}

static int compare_solution_summaries(const B24SolutionSummary *a, const B24SolutionSummary *b) {
    if (a->complexity_score != b->complexity_score) {
        return (a->complexity_score < b->complexity_score) ? -1 : 1;
    }
    if (a->has_fraction != b->has_fraction) {
        return a->has_fraction ? 1 : -1;
    }
    if (a->has_negative != b->has_negative) {
        return a->has_negative ? 1 : -1;
    }
    if (a->uses_div != b->uses_div) {
        return a->uses_div ? 1 : -1;
    }
    return b24_cmp_utf8_bytes(a->expr, b->expr);
}

static int cmp_solution_by_key(const void *pa, const void *pb) {
    const B24SolutionSummary *a = (const B24SolutionSummary *)pa;
    const B24SolutionSummary *b = (const B24SolutionSummary *)pb;
    return b24_cmp_utf8_bytes(a->canonical_key, b->canonical_key);
}

static void solution_summary_free(B24SolutionSummary *s) {
    free(s->canonical_key);
    free(s->expr);
    s->canonical_key = NULL;
    s->expr = NULL;
}

static bool solution_summary_clone(const B24SolutionSummary *src, B24SolutionSummary *dst) {
    memset(dst, 0, sizeof(*dst));
    dst->canonical_key = b24_strdup(src->canonical_key);
    if (!dst->canonical_key) return false;
    dst->expr = b24_strdup(src->expr);
    if (!dst->expr) {
        free(dst->canonical_key);
        dst->canonical_key = NULL;
        return false;
    }
    dst->complexity_score = src->complexity_score;
    dst->has_fraction = src->has_fraction;
    dst->has_negative = src->has_negative;
    dst->uses_div = src->uses_div;
    dst->add_mul_only = src->add_mul_only;
    return true;
}

typedef struct {
    bool any_solution;
    bool requires_fraction;
    bool requires_negative;
    bool add_mul_only_solvable;
    int32_t min_complexity_score;

    B24SolutionSummary *sols;
    size_t sol_count;
    size_t sol_cap;

    bool has_best_overall;
    B24SolutionSummary best_overall;
    CompactTree best_overall_tree;

    bool has_best_add_mul;
    B24SolutionSummary best_add_mul;
    CompactTree best_add_mul_tree;

    bool has_best_no_frac;
    B24SolutionSummary best_no_frac;
    CompactTree best_no_frac_tree;

    B24Error err;
} SolveAccumulator;

static void solve_acc_free(SolveAccumulator *acc) {
    for (size_t i = 0; i < acc->sol_count; i++) {
        solution_summary_free(&acc->sols[i]);
    }
    free(acc->sols);
    acc->sols = NULL;
    acc->sol_count = 0;
    acc->sol_cap = 0;
    if (acc->has_best_overall) solution_summary_free(&acc->best_overall);
    if (acc->has_best_add_mul) solution_summary_free(&acc->best_add_mul);
    if (acc->has_best_no_frac) solution_summary_free(&acc->best_no_frac);
}

static void solve_acc_record(SolveAccumulator *acc, const DerivItem *item) {
    if (acc->err != B24_OK) return;

    B24AstNode stack_nodes[7];
    const B24AstNode *root = NULL;
    compact_to_stack_ast(&item->tree, stack_nodes, &root);

    B24Rational cval;
    int csign = 0;
    char *ckey = NULL;
    B24Error err = b24_ast_canonicalize(root, &cval, &csign, &ckey);
    if (err != B24_OK) {
        acc->err = err;
        return;
    }
    char *expr = NULL;
    err = b24_ast_format(root, &expr);
    if (err != B24_OK) {
        free(ckey);
        acc->err = err;
        return;
    }

    B24SolutionSummary summary;
    summary.canonical_key = ckey;
    summary.expr = expr;
    summary.complexity_score = item->complexity_score;
    summary.has_fraction = item->has_fraction;
    summary.has_negative = item->has_negative;
    summary.uses_div = item->uses_div;
    summary.add_mul_only = item->add_mul_only;

    acc->any_solution = true;
    if (!item->has_fraction) acc->requires_fraction = false;
    if (!item->has_negative) acc->requires_negative = false;
    if (item->add_mul_only) acc->add_mul_only_solvable = true;
    if (item->complexity_score < acc->min_complexity_score) {
        acc->min_complexity_score = item->complexity_score;
    }

    if (!acc->has_best_overall || compare_solution_summaries(&summary, &acc->best_overall) < 0) {
        B24SolutionSummary cloned;
        if (!solution_summary_clone(&summary, &cloned)) {
            solution_summary_free(&summary);
            acc->err = B24_ERR_OUT_OF_MEMORY;
            return;
        }
        if (acc->has_best_overall) solution_summary_free(&acc->best_overall);
        acc->best_overall = cloned;
        acc->best_overall_tree = item->tree;
        acc->has_best_overall = true;
    }
    if (item->add_mul_only &&
        (!acc->has_best_add_mul || compare_solution_summaries(&summary, &acc->best_add_mul) < 0)) {
        B24SolutionSummary cloned;
        if (!solution_summary_clone(&summary, &cloned)) {
            solution_summary_free(&summary);
            acc->err = B24_ERR_OUT_OF_MEMORY;
            return;
        }
        if (acc->has_best_add_mul) solution_summary_free(&acc->best_add_mul);
        acc->best_add_mul = cloned;
        acc->best_add_mul_tree = item->tree;
        acc->has_best_add_mul = true;
    }
    if (!item->has_fraction &&
        (!acc->has_best_no_frac || compare_solution_summaries(&summary, &acc->best_no_frac) < 0)) {
        B24SolutionSummary cloned;
        if (!solution_summary_clone(&summary, &cloned)) {
            solution_summary_free(&summary);
            acc->err = B24_ERR_OUT_OF_MEMORY;
            return;
        }
        if (acc->has_best_no_frac) solution_summary_free(&acc->best_no_frac);
        acc->best_no_frac = cloned;
        acc->best_no_frac_tree = item->tree;
        acc->has_best_no_frac = true;
    }

    /* Group by canonical_key */
    size_t found = SIZE_MAX;
    for (size_t i = 0; i < acc->sol_count; i++) {
        if (b24_cmp_utf8_bytes(acc->sols[i].canonical_key, summary.canonical_key) == 0) {
            found = i;
            break;
        }
    }
    if (found != SIZE_MAX) {
        if (compare_solution_summaries(&summary, &acc->sols[found]) < 0) {
            solution_summary_free(&acc->sols[found]);
            acc->sols[found] = summary;
        } else {
            solution_summary_free(&summary);
        }
    } else {
        if (acc->sol_count == acc->sol_cap) {
            size_t next_cap = acc->sol_cap == 0 ? 16 : acc->sol_cap * 2;
            B24SolutionSummary *next = (B24SolutionSummary *)b24_realloc_array(
                acc->sols, next_cap, sizeof(B24SolutionSummary)
            );
            if (!next) {
                solution_summary_free(&summary);
                acc->err = B24_ERR_OUT_OF_MEMORY;
                return;
            }
            acc->sols = next;
            acc->sol_cap = next_cap;
        }
        acc->sols[acc->sol_count++] = summary;
    }
}

static void solve_dfs(const DerivItem *pool, size_t n, SolveAccumulator *acc) {
    if (acc->err != B24_OK) return;
    if (n == 1) {
        if (b24_rational_is_target24(pool[0].value)) {
            solve_acc_record(acc, &pool[0]);
        }
        return;
    }

    DerivItem next_pool[4];
    for (size_t i = 0; i < n; i++) {
        for (size_t j = 0; j < n; j++) {
            if (i == j) continue;
            const DerivItem *left = &pool[i];
            const DerivItem *right = &pool[j];
            size_t idx = 0;
            for (size_t k = 0; k < n; k++) {
                if (k != i && k != j) {
                    next_pool[idx++] = pool[k];
                }
            }

            static const B24Op ops[4] = {B24_OP_ADD, B24_OP_SUB, B24_OP_MUL, B24_OP_DIV};
            for (int oi = 0; oi < 4; oi++) {
                B24Op op = ops[oi];
                B24Rational val;
                if (b24_rational_eval_op(left->value, op, right->value, &val) != B24_OK) {
                    continue;
                }
                int32_t step_cost = 0;
                switch (op) {
                    case B24_OP_ADD: step_cost = 1; break;
                    case B24_OP_MUL: step_cost = 1; break;
                    case B24_OP_SUB: step_cost = 2 + (val.num < 0 ? 4 : 0); break;
                    case B24_OP_DIV: step_cost = 3 + (val.den > 1 ? 6 : 0); break;
                }
                int32_t nest = ((op == B24_OP_SUB || op == B24_OP_DIV) && right->is_binary) ? 2 : 0;

                DerivItem merged;
                merged.value = val;
                merged.has_fraction = left->has_fraction || right->has_fraction || (val.den > 1);
                merged.has_negative = left->has_negative || right->has_negative || (val.num < 0);
                merged.uses_div = left->uses_div || right->uses_div || (op == B24_OP_DIV);
                merged.add_mul_only = left->add_mul_only && right->add_mul_only &&
                                      (op == B24_OP_ADD || op == B24_OP_MUL);
                merged.complexity_score = left->complexity_score + right->complexity_score + step_cost + nest;
                merged.is_binary = true;
                merged.tree = compact_merge(op, &left->tree, &right->tree);

                next_pool[idx] = merged;
                solve_dfs(next_pool, idx + 1, acc);
                if (acc->err != B24_OK) return;
            }
        }
    }
}

B24Error b24_solve_hand(const int32_t hand[4], B24HandAnalysis *out) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!b24_validate_hand(hand)) {
        return B24_ERR_INVALID_HAND;
    }

    for (int i = 0; i < 4; i++) out->hand[i] = hand[i];
    b24_format_hand_key(hand, out->hand_key);

    DerivItem init_pool[4];
    for (int i = 0; i < 4; i++) {
        init_pool[i].value.num = hand[i];
        init_pool[i].value.den = 1;
        init_pool[i].has_fraction = false;
        init_pool[i].has_negative = false;
        init_pool[i].uses_div = false;
        init_pool[i].add_mul_only = true;
        init_pool[i].complexity_score = 0;
        init_pool[i].is_binary = false;
        init_pool[i].tree = compact_leaf(hand[i]);
    }

    SolveAccumulator acc;
    memset(&acc, 0, sizeof(acc));
    acc.requires_fraction = true;
    acc.requires_negative = true;
    acc.min_complexity_score = INT32_MAX;
    acc.err = B24_OK;

    solve_dfs(init_pool, 4, &acc);
    if (acc.err != B24_OK) {
        solve_acc_free(&acc);
        return acc.err;
    }

    if (!acc.any_solution || !acc.has_best_overall) {
        solve_acc_free(&acc);
        out->solvable = false;
        out->distinct_solution_count = 0;
        out->has_requires_fraction = false;
        out->has_requires_negative = false;
        out->add_mul_only_solvable = false;
        out->has_min_complexity_score = false;
        out->has_difficulty_dots = false;
        out->has_preferred_solution = false;
        out->solutions = NULL;
        return B24_OK;
    }

    if (acc.sol_count > 1) {
        qsort(acc.sols, acc.sol_count, sizeof(B24SolutionSummary), cmp_solution_by_key);
    }

    int32_t dots = 2;
    size_t cnt = acc.sol_count;
    if (acc.requires_fraction || acc.requires_negative ||
        (cnt == 1 && acc.min_complexity_score >= 7) || acc.min_complexity_score >= 9) {
        dots = 3;
    } else if (acc.add_mul_only_solvable || (cnt >= 5 && acc.min_complexity_score <= 5)) {
        dots = 1;
    }

    B24AstNode *pref_tree = compact_to_heap_ast(&acc.best_overall_tree, acc.best_overall_tree.root);
    if (!pref_tree) {
        solve_acc_free(&acc);
        return B24_ERR_OUT_OF_MEMORY;
    }

    const CompactTree *em_compact = &acc.best_overall_tree;
    if (acc.has_best_add_mul) {
        em_compact = &acc.best_add_mul_tree;
    } else if (acc.has_best_no_frac) {
        em_compact = &acc.best_no_frac_tree;
    }
    B24AstNode *em_tree = compact_to_heap_ast(em_compact, em_compact->root);
    if (!em_tree) {
        b24_ast_free(pref_tree);
        solve_acc_free(&acc);
        return B24_ERR_OUT_OF_MEMORY;
    }

    out->solvable = true;
    out->distinct_solution_count = cnt;
    out->has_requires_fraction = true;
    out->requires_fraction = acc.requires_fraction;
    out->has_requires_negative = true;
    out->requires_negative = acc.requires_negative;
    out->add_mul_only_solvable = acc.add_mul_only_solvable;
    out->has_min_complexity_score = true;
    out->min_complexity_score = acc.min_complexity_score;
    out->has_difficulty_dots = true;
    out->difficulty_dots = dots;
    out->has_preferred_solution = true;
    out->preferred_solution = acc.best_overall;
    acc.has_best_overall = false; /* moved */
    out->solutions = acc.sols;
    acc.sols = NULL;
    acc.sol_count = 0;
    acc.sol_cap = 0;
    out->preferred_tree = pref_tree;
    out->easy_medium_tree = em_tree;

    solve_acc_free(&acc);
    return B24_OK;
}

void b24_hand_analysis_free(B24HandAnalysis *analysis) {
    if (!analysis) return;
    if (analysis->has_preferred_solution) {
        solution_summary_free(&analysis->preferred_solution);
    }
    for (size_t i = 0; i < analysis->distinct_solution_count; i++) {
        solution_summary_free(&analysis->solutions[i]);
    }
    free(analysis->solutions);
    b24_ast_free(analysis->preferred_tree);
    b24_ast_free(analysis->easy_medium_tree);
    memset(analysis, 0, sizeof(*analysis));
}

/* -------------------------------------------------------------------------
 * Interactive Tile-Merging Reducer State Machine (A4)
 * ------------------------------------------------------------------------- */

static void tile_free(B24Tile *t) {
    free(t->expr);
    t->expr = NULL;
}

static bool tile_clone(const B24Tile *src, B24Tile *dst) {
    *dst = *src;
    dst->expr = b24_strdup(src->expr);
    return dst->expr != NULL;
}

static B24Tile *tiles_clone_array(const B24Tile *src, size_t count) {
    B24Tile *arr = (B24Tile *)b24_calloc(count, sizeof(B24Tile));
    if (!arr) return NULL;
    for (size_t i = 0; i < count; i++) {
        if (!tile_clone(&src[i], &arr[i])) {
            for (size_t j = 0; j < i; j++) tile_free(&arr[j]);
            free(arr);
            return NULL;
        }
    }
    return arr;
}

static void tiles_free_array(B24Tile *arr, size_t count) {
    if (!arr) return;
    for (size_t i = 0; i < count; i++) tile_free(&arr[i]);
    free(arr);
}

static B24ReducerStatus compute_reducer_status(const B24Tile *tiles, size_t count) {
    if (count == 1) {
        return b24_rational_is_target24(tiles[0].value) ? B24_STATUS_SOLVED : B24_STATUS_DEAD_END;
    }
    return B24_STATUS_IN_PROGRESS;
}

B24Error b24_reducer_init(B24ReducerState *state, const int32_t hand[4]) {
    if (!state) return B24_ERR_INVALID_ARGUMENT;
    memset(state, 0, sizeof(*state));
    if (!b24_validate_hand(hand)) {
        return B24_ERR_INVALID_HAND;
    }
    state->tiles = (B24Tile *)b24_calloc(4, sizeof(B24Tile));
    if (!state->tiles) return B24_ERR_OUT_OF_MEMORY;
    state->tile_count = 4;
    for (int i = 0; i < 4; i++) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", hand[i]);
        state->tiles[i].id = i;
        state->tiles[i].value.num = hand[i];
        state->tiles[i].value.den = 1;
        state->tiles[i].expr = b24_strdup(buf);
        state->tiles[i].prec = 3;
        state->tiles[i].is_derived = false;
        if (!state->tiles[i].expr) {
            tiles_free_array(state->tiles, 4);
            state->tiles = NULL;
            state->tile_count = 0;
            return B24_ERR_OUT_OF_MEMORY;
        }
    }
    state->next_tile_id = 4;
    state->history = NULL;
    state->history_count = 0;
    state->history_cap = 0;
    state->revision = 0;
    state->status = B24_STATUS_IN_PROGRESS;
    return B24_OK;
}

void b24_reducer_free(B24ReducerState *state) {
    if (!state) return;
    tiles_free_array(state->tiles, state->tile_count);
    for (size_t i = 0; i < state->history_count; i++) {
        tile_free(&state->history[i].result_tile);
        tiles_free_array(state->history[i].previous_tiles, state->history[i].previous_tile_count);
    }
    free(state->history);
    memset(state, 0, sizeof(*state));
}

B24Error b24_reducer_step(
    B24ReducerState *state,
    int32_t left_tile_id,
    B24Op op,
    int32_t right_tile_id
) {
    if (!state) return B24_ERR_INVALID_ARGUMENT;
    if ((int)op < B24_OP_ADD || (int)op > B24_OP_DIV) {
        return B24_ERR_INVALID_OP;
    }
    if (state->tile_count < 2) {
        return B24_ERR_TERMINAL_STATE;
    }
    if (left_tile_id == right_tile_id) {
        return B24_ERR_SAME_TILE;
    }

    size_t left_idx = SIZE_MAX;
    size_t right_idx = SIZE_MAX;
    for (size_t i = 0; i < state->tile_count; i++) {
        if (state->tiles[i].id == left_tile_id) left_idx = i;
        if (state->tiles[i].id == right_tile_id) right_idx = i;
    }
    if (left_idx == SIZE_MAX || right_idx == SIZE_MAX) {
        return B24_ERR_UNKNOWN_TILE;
    }

    const B24Tile *left = &state->tiles[left_idx];
    const B24Tile *right = &state->tiles[right_idx];

    B24Rational value;
    B24Error err = b24_rational_eval_op(left->value, op, right->value, &value);
    if (err != B24_OK) {
        return err;
    }

    int32_t parent_prec = (op == B24_OP_ADD || op == B24_OP_SUB) ? 1 : 2;
    bool wrap_left = left->prec < parent_prec;
    bool wrap_right = right->is_derived && right->prec <= parent_prec;

    B24StrBuf sb;
    sb_init(&sb);
    if (wrap_left) sb_append_char(&sb, '(');
    sb_append(&sb, left->expr);
    if (wrap_left) sb_append_char(&sb, ')');

    switch (op) {
        case B24_OP_ADD: sb_append(&sb, " + "); break;
        case B24_OP_SUB: sb_append(&sb, " - "); break;
        case B24_OP_MUL: sb_append(&sb, " * "); break;
        case B24_OP_DIV: sb_append(&sb, " / "); break;
    }

    if (wrap_right) sb_append_char(&sb, '(');
    sb_append(&sb, right->expr);
    if (wrap_right) sb_append_char(&sb, ')');

    char *res_expr = sb_take(&sb);
    if (!res_expr) return B24_ERR_OUT_OF_MEMORY;

    B24Tile res_tile;
    res_tile.id = state->next_tile_id;
    res_tile.value = value;
    res_tile.expr = res_expr;
    res_tile.prec = parent_prec;
    res_tile.is_derived = true;

    B24Tile hist_res_copy;
    if (!tile_clone(&res_tile, &hist_res_copy)) {
        tile_free(&res_tile);
        return B24_ERR_OUT_OF_MEMORY;
    }

    B24Tile *prev_tiles = tiles_clone_array(state->tiles, state->tile_count);
    if (!prev_tiles) {
        tile_free(&res_tile);
        tile_free(&hist_res_copy);
        return B24_ERR_OUT_OF_MEMORY;
    }

    size_t next_count = state->tile_count - 1;
    B24Tile *next_tiles = (B24Tile *)b24_calloc(next_count, sizeof(B24Tile));
    if (!next_tiles) {
        tile_free(&res_tile);
        tile_free(&hist_res_copy);
        tiles_free_array(prev_tiles, state->tile_count);
        return B24_ERR_OUT_OF_MEMORY;
    }

    if (state->history_count == state->history_cap) {
        size_t next_cap = state->history_cap == 0 ? 4 : state->history_cap * 2;
        B24HistoryEntry *next_hist = (B24HistoryEntry *)b24_realloc_array(
            state->history, next_cap, sizeof(B24HistoryEntry)
        );
        if (!next_hist) {
            tile_free(&res_tile);
            tile_free(&hist_res_copy);
            tiles_free_array(prev_tiles, state->tile_count);
            free(next_tiles);
            return B24_ERR_OUT_OF_MEMORY;
        }
        state->history = next_hist;
        state->history_cap = next_cap;
    }

    size_t insert_idx = left_idx < right_idx ? left_idx : right_idx;
    size_t out_i = 0;
    for (size_t i = 0; i < state->tile_count; i++) {
        if (i == insert_idx) {
            next_tiles[out_i++] = res_tile;
        }
        if (i != left_idx && i != right_idx) {
            /* move ownership from state->tiles[i] */
            next_tiles[out_i++] = state->tiles[i];
        } else {
            tile_free(&state->tiles[i]);
        }
    }
    free(state->tiles);

    size_t old_count = state->tile_count;
    state->tiles = next_tiles;
    state->tile_count = next_count;
    state->next_tile_id += 1;
    state->revision += 1;
    state->status = compute_reducer_status(next_tiles, next_count);

    B24HistoryEntry *entry = &state->history[state->history_count++];
    entry->left_tile_id = left_tile_id;
    entry->right_tile_id = right_tile_id;
    entry->op = op;
    entry->result_tile = hist_res_copy;
    entry->previous_tiles = prev_tiles;
    entry->previous_tile_count = old_count;
    return B24_OK;
}

B24Error b24_reducer_undo(B24ReducerState *state) {
    if (!state) return B24_ERR_INVALID_ARGUMENT;
    if (state->history_count == 0) {
        return B24_OK;
    }
    B24HistoryEntry *last = &state->history[state->history_count - 1];
    tiles_free_array(state->tiles, state->tile_count);
    state->tiles = last->previous_tiles;
    state->tile_count = last->previous_tile_count;
    tile_free(&last->result_tile);
    state->history_count--;
    state->next_tile_id -= 1;
    state->revision += 1;
    state->status = compute_reducer_status(state->tiles, state->tile_count);
    return B24_OK;
}

B24Error b24_reducer_reset(B24ReducerState *state) {
    if (!state) return B24_ERR_INVALID_ARGUMENT;
    if (state->history_count > 0) {
        B24Tile *init_tiles = tiles_clone_array(
            state->history[0].previous_tiles, state->history[0].previous_tile_count
        );
        if (!init_tiles) {
            return B24_ERR_OUT_OF_MEMORY;
        }
        size_t init_count = state->history[0].previous_tile_count;
        tiles_free_array(state->tiles, state->tile_count);
        for (size_t i = 0; i < state->history_count; i++) {
            tile_free(&state->history[i].result_tile);
            tiles_free_array(state->history[i].previous_tiles, state->history[i].previous_tile_count);
        }
        state->history_count = 0;
        state->tiles = init_tiles;
        state->tile_count = init_count;
    }
    state->next_tile_id = 4;
    state->revision += 1;
    state->status = B24_STATUS_IN_PROGRESS;
    return B24_OK;
}

/* -------------------------------------------------------------------------
 * Strict Expression Parser & Verifier (A5)
 * ------------------------------------------------------------------------- */

typedef enum {
    TOK_INT = 0,
    TOK_OP,
    TOK_LPAREN,
    TOK_RPAREN
} ExprTokKind;

typedef struct {
    ExprTokKind kind;
    B24Op op;
    char *text;
} ExprTok;

typedef struct {
    ExprTok *items;
    size_t len;
    size_t cap;
} ExprTokVec;

static void expr_tok_vec_free(ExprTokVec *v) {
    for (size_t i = 0; i < v->len; i++) {
        free(v->items[i].text);
    }
    free(v->items);
    v->items = NULL;
    v->len = 0;
    v->cap = 0;
}

static bool expr_tok_push(ExprTokVec *v, ExprTokKind kind, B24Op op, char *text) {
    if (v->len == v->cap) {
        size_t next_cap = v->cap == 0 ? 16 : v->cap * 2;
        ExprTok *next = (ExprTok *)b24_realloc_array(v->items, next_cap, sizeof(ExprTok));
        if (!next) return false;
        v->items = next;
        v->cap = next_cap;
    }
    v->items[v->len].kind = kind;
    v->items[v->len].op = op;
    v->items[v->len].text = text;
    v->len++;
    return true;
}

static B24Error tokenize_expr(const char *input, size_t input_len, ExprTokVec *out) {
    memset(out, 0, sizeof(*out));
    const unsigned char *u = (const unsigned char *)input;
    size_t i = 0;

    while (i < input_len) {
        unsigned char c = u[i];
        if (c == 0x20) {
            i++;
            continue;
        }
        if (c >= '0' && c <= '9') {
            size_t start = i;
            while (i < input_len && u[i] >= '0' && u[i] <= '9') {
                i++;
            }
            size_t dlen = i - start;
            if (dlen > 1 && u[start] == '0') {
                expr_tok_vec_free(out);
                return B24_ERR_SYNTAX_ERROR;
            }
            char *txt = b24_strdup_len(input + start, dlen);
            if (!txt || !expr_tok_push(out, TOK_INT, B24_OP_ADD, txt)) {
                free(txt);
                expr_tok_vec_free(out);
                return B24_ERR_OUT_OF_MEMORY;
            }
            continue;
        }
        if (c == '(') {
            if (!expr_tok_push(out, TOK_LPAREN, B24_OP_ADD, NULL)) goto oom;
            i++;
        } else if (c == ')') {
            if (!expr_tok_push(out, TOK_RPAREN, B24_OP_ADD, NULL)) goto oom;
            i++;
        } else if (c == '+') {
            if (!expr_tok_push(out, TOK_OP, B24_OP_ADD, NULL)) goto oom;
            i++;
        } else if (c == '-') {
            if (!expr_tok_push(out, TOK_OP, B24_OP_SUB, NULL)) goto oom;
            i++;
        } else if (c == '*') {
            if (!expr_tok_push(out, TOK_OP, B24_OP_MUL, NULL)) goto oom;
            i++;
        } else if (c == '/') {
            if (!expr_tok_push(out, TOK_OP, B24_OP_DIV, NULL)) goto oom;
            i++;
        } else if (c == 0xC3 && i + 1 < input_len && u[i + 1] == 0x97) {
            /* U+00D7 × */
            if (!expr_tok_push(out, TOK_OP, B24_OP_MUL, NULL)) goto oom;
            i += 2;
        } else if (c == 0xC3 && i + 1 < input_len && u[i + 1] == 0xB7) {
            /* U+00F7 ÷ */
            if (!expr_tok_push(out, TOK_OP, B24_OP_DIV, NULL)) goto oom;
            i += 2;
        } else if (c == 0xE2 && i + 2 < input_len && u[i + 1] == 0x88 && u[i + 2] == 0x92) {
            /* U+2212 − */
            if (!expr_tok_push(out, TOK_OP, B24_OP_SUB, NULL)) goto oom;
            i += 3;
        } else {
            expr_tok_vec_free(out);
            return B24_ERR_SYNTAX_ERROR;
        }
    }
    return B24_OK;

oom:
    expr_tok_vec_free(out);
    return B24_ERR_OUT_OF_MEMORY;
}

typedef struct ParsedNode ParsedNode;
struct ParsedNode {
    bool is_leaf;
    const char *leaf_text;
    B24Op op;
    ParsedNode *left;
    ParsedNode *right;
};

static void parsed_node_free(ParsedNode *n) {
    if (!n) return;
    if (!n->is_leaf) {
        parsed_node_free(n->left);
        parsed_node_free(n->right);
    }
    free(n);
}

typedef struct {
    const ExprTokVec *tokens;
    size_t pos;
    int depth;
    StrVec leaf_texts;
    B24Error err;
} ExprParser;

#define B24_MAX_EXPR_DEPTH 64

static ParsedNode *parse_expr(ExprParser *p);

static ParsedNode *parse_factor(ExprParser *p) {
    if (p->err != B24_OK) return NULL;
    if (p->depth > B24_MAX_EXPR_DEPTH) {
        p->err = B24_ERR_SYNTAX_ERROR;
        return NULL;
    }
    if (p->pos >= p->tokens->len) {
        p->err = B24_ERR_SYNTAX_ERROR;
        return NULL;
    }
    const ExprTok *tok = &p->tokens->items[p->pos];
    if (tok->kind == TOK_INT) {
        p->pos++;
        char *dup = b24_strdup(tok->text);
        if (!dup || !strvec_push_owned(&p->leaf_texts, dup)) {
            free(dup);
            p->err = B24_ERR_OUT_OF_MEMORY;
            return NULL;
        }
        ParsedNode *node = (ParsedNode *)b24_calloc(1, sizeof(ParsedNode));
        if (!node) {
            p->err = B24_ERR_OUT_OF_MEMORY;
            return NULL;
        }
        node->is_leaf = true;
        node->leaf_text = dup;
        return node;
    }
    if (tok->kind == TOK_LPAREN) {
        p->pos++;
        p->depth++;
        ParsedNode *inner = parse_expr(p);
        p->depth--;
        if (!inner) return NULL;
        if (p->pos >= p->tokens->len || p->tokens->items[p->pos].kind != TOK_RPAREN) {
            parsed_node_free(inner);
            p->err = B24_ERR_SYNTAX_ERROR;
            return NULL;
        }
        p->pos++;
        return inner;
    }
    p->err = B24_ERR_SYNTAX_ERROR;
    return NULL;
}

static ParsedNode *parse_term(ExprParser *p) {
    ParsedNode *left = parse_factor(p);
    if (!left) return NULL;
    while (p->pos < p->tokens->len && p->tokens->items[p->pos].kind == TOK_OP &&
           (p->tokens->items[p->pos].op == B24_OP_MUL ||
            p->tokens->items[p->pos].op == B24_OP_DIV)) {
        B24Op op = p->tokens->items[p->pos].op;
        p->pos++;
        ParsedNode *right = parse_factor(p);
        if (!right) {
            parsed_node_free(left);
            return NULL;
        }
        ParsedNode *bin = (ParsedNode *)b24_calloc(1, sizeof(ParsedNode));
        if (!bin) {
            parsed_node_free(left);
            parsed_node_free(right);
            p->err = B24_ERR_OUT_OF_MEMORY;
            return NULL;
        }
        bin->is_leaf = false;
        bin->op = op;
        bin->left = left;
        bin->right = right;
        left = bin;
    }
    return left;
}

static ParsedNode *parse_expr(ExprParser *p) {
    ParsedNode *left = parse_term(p);
    if (!left) return NULL;
    while (p->pos < p->tokens->len && p->tokens->items[p->pos].kind == TOK_OP &&
           (p->tokens->items[p->pos].op == B24_OP_ADD ||
            p->tokens->items[p->pos].op == B24_OP_SUB)) {
        B24Op op = p->tokens->items[p->pos].op;
        p->pos++;
        ParsedNode *right = parse_term(p);
        if (!right) {
            parsed_node_free(left);
            return NULL;
        }
        ParsedNode *bin = (ParsedNode *)b24_calloc(1, sizeof(ParsedNode));
        if (!bin) {
            parsed_node_free(left);
            parsed_node_free(right);
            p->err = B24_ERR_OUT_OF_MEMORY;
            return NULL;
        }
        bin->is_leaf = false;
        bin->op = op;
        bin->left = left;
        bin->right = right;
        left = bin;
    }
    return left;
}

static B24Error parsed_to_ast(const ParsedNode *pnode, B24AstNode **out_ast) {
    B24AstNode *node = (B24AstNode *)b24_calloc(1, sizeof(B24AstNode));
    if (!node) return B24_ERR_OUT_OF_MEMORY;
    if (pnode->is_leaf) {
        bool zero = false, ok = false;
        int64_t val = 0;
        if (!parse_signed_decimal_str(pnode->leaf_text, &zero, &ok, &val) || !ok) {
            free(node);
            return B24_ERR_OVERFLOW;
        }
        node->is_leaf = true;
        node->leaf_value = val;
        *out_ast = node;
        return B24_OK;
    }
    node->is_leaf = false;
    node->op = pnode->op;
    B24Error err = parsed_to_ast(pnode->left, &node->left);
    if (err != B24_OK) {
        b24_ast_free(node);
        return err;
    }
    err = parsed_to_ast(pnode->right, &node->right);
    if (err != B24_OK) {
        b24_ast_free(node);
        return err;
    }
    *out_ast = node;
    return B24_OK;
}

B24Error b24_parse_normalized_expr(const char *input, size_t input_len, B24AstNode **out_ast) {
    if (!out_ast || (!input && input_len > 0)) return B24_ERR_INVALID_ARGUMENT;
    *out_ast = NULL;
    if (input_len > 128) return B24_ERR_INPUT_TOO_LONG;
    if (!input) return B24_ERR_SYNTAX_ERROR;
    ExprTokVec tokens;
    B24Error err = tokenize_expr(input, input_len, &tokens);
    if (err != B24_OK) return err;

    ExprParser parser;
    memset(&parser, 0, sizeof(parser));
    parser.tokens = &tokens;
    parser.err = B24_OK;

    ParsedNode *pnode = parse_expr(&parser);
    if (!pnode) {
        err = parser.err;
        strvec_free(&parser.leaf_texts);
        expr_tok_vec_free(&tokens);
        return err;
    }
    if (parser.pos != tokens.len) {
        parsed_node_free(pnode);
        strvec_free(&parser.leaf_texts);
        expr_tok_vec_free(&tokens);
        return B24_ERR_SYNTAX_ERROR;
    }

    B24AstNode *ast = NULL;
    err = parsed_to_ast(pnode, &ast);
    parsed_node_free(pnode);
    strvec_free(&parser.leaf_texts);
    expr_tok_vec_free(&tokens);
    if (err != B24_OK) return err;
    *out_ast = ast;
    return B24_OK;
}

B24Error b24_verify_expression(
    const int32_t hand[4],
    const char *input,
    size_t input_len,
    B24VerifyResult *out
) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));

    /* 1. INVALID_HAND */
    if (!b24_validate_hand(hand)) {
        return B24_ERR_INVALID_HAND;
    }
    if (!input && input_len > 0) {
        return B24_ERR_INVALID_ARGUMENT;
    }
    /* 2. INPUT_TOO_LONG (128 UTF-8 bytes) */
    if (input_len > 128) {
        return B24_ERR_INPUT_TOO_LONG;
    }
    /* 3. EMPTY_INPUT (empty or ASCII spaces U+0020 only) */
    bool only_spaces = true;
    for (size_t i = 0; i < input_len; i++) {
        if (input[i] != ' ') {
            only_spaces = false;
            break;
        }
    }
    if (only_spaces) {
        return B24_ERR_EMPTY_INPUT;
    }

    /* 4. SYNTAX_ERROR */
    ExprTokVec tokens;
    B24Error err = tokenize_expr(input, input_len, &tokens);
    if (err != B24_OK) return err;

    ExprParser parser;
    memset(&parser, 0, sizeof(parser));
    parser.tokens = &tokens;
    parser.err = B24_OK;

    ParsedNode *pnode = parse_expr(&parser);
    if (!pnode) {
        err = parser.err;
        strvec_free(&parser.leaf_texts);
        expr_tok_vec_free(&tokens);
        return err;
    }
    if (parser.pos != tokens.len) {
        parsed_node_free(pnode);
        strvec_free(&parser.leaf_texts);
        expr_tok_vec_free(&tokens);
        return B24_ERR_SYNTAX_ERROR;
    }

    /* 5. WRONG_NUMBERS (checked via canonical decimal strings BEFORE integer conversion) */
    if (parser.leaf_texts.len != 4) {
        parsed_node_free(pnode);
        strvec_free(&parser.leaf_texts);
        expr_tok_vec_free(&tokens);
        return B24_ERR_WRONG_NUMBERS;
    }

    char hand_bufs[4][16];
    const char *hand_strs[4];
    for (int i = 0; i < 4; i++) {
        snprintf(hand_bufs[i], sizeof(hand_bufs[i]), "%d", hand[i]);
        hand_strs[i] = hand_bufs[i];
    }
    qsort(hand_strs, 4, sizeof(const char *), cmp_str_ptr);
    qsort(parser.leaf_texts.items, 4, sizeof(char *), cmp_str_ptr);

    for (int i = 0; i < 4; i++) {
        if (b24_cmp_utf8_bytes(parser.leaf_texts.items[i], hand_strs[i]) != 0) {
            parsed_node_free(pnode);
            strvec_free(&parser.leaf_texts);
            expr_tok_vec_free(&tokens);
            return B24_ERR_WRONG_NUMBERS;
        }
    }

    /* 6. Arithmetic evaluation (DIV_BY_ZERO, OVERFLOW) in strict left-first postorder */
    B24AstNode *ast = NULL;
    err = parsed_to_ast(pnode, &ast);
    parsed_node_free(pnode);
    strvec_free(&parser.leaf_texts);
    expr_tok_vec_free(&tokens);
    if (err != B24_OK) return err;

    B24Rational val;
    int sign = 0;
    char *canon_key = NULL;
    err = b24_ast_canonicalize(ast, &val, &sign, &canon_key);
    if (err != B24_OK) {
        b24_ast_free(ast);
        return err;
    }
    char *norm_expr = NULL;
    err = b24_ast_format(ast, &norm_expr);
    b24_ast_free(ast);
    if (err != B24_OK) {
        free(canon_key);
        return err;
    }

    out->value = val;
    out->equals24 = b24_rational_is_target24(val);
    out->canonical_key = canon_key;
    out->normalized_expr = norm_expr;
    return B24_OK;
}

void b24_verify_result_free(B24VerifyResult *res) {
    if (!res) return;
    free(res->canonical_key);
    free(res->normalized_expr);
    memset(res, 0, sizeof(*res));
}

/* -------------------------------------------------------------------------
 * Progressive 3-Tier Hints (A6)
 * ------------------------------------------------------------------------- */

static const char *op_glyph_utf8(B24Op op) {
    switch (op) {
        case B24_OP_ADD: return "+";
        case B24_OP_SUB: return "\xE2\x88\x92"; /* U+2212 − */
        case B24_OP_MUL: return "\xC3\x97";     /* U+00D7 × */
        case B24_OP_DIV: return "\xC3\xB7";     /* U+00F7 ÷ */
    }
    return "+";
}

static const char *op_label_utf8(B24Op op) {
    switch (op) {
        case B24_OP_ADD: return "addition (+)";
        case B24_OP_SUB: return "subtraction (\xE2\x88\x92)";
        case B24_OP_MUL: return "multiplication (\xC3\x97)";
        case B24_OP_DIV: return "division (\xC3\xB7)";
    }
    return "addition (+)";
}

static bool find_first_leaf_pair(
    const B24AstNode *node,
    B24Rational *out_l,
    B24Op *out_op,
    B24Rational *out_r,
    B24Rational *out_res
) {
    if (!node || node->is_leaf) return false;
    if (find_first_leaf_pair(node->left, out_l, out_op, out_r, out_res)) return true;
    if (find_first_leaf_pair(node->right, out_l, out_op, out_r, out_res)) return true;
    if (node->left->is_leaf && node->right->is_leaf) {
        B24Rational lv = {node->left->leaf_value, 1};
        B24Rational rv = {node->right->leaf_value, 1};
        B24Rational res;
        if (b24_rational_eval_op(lv, node->op, rv, &res) != B24_OK) return false;
        *out_l = lv;
        *out_op = node->op;
        *out_r = rv;
        *out_res = res;
        return true;
    }
    return false;
}

B24Error b24_get_hint(const B24HandAnalysis *analysis, int32_t tier, B24Hint *out) {
    if (!analysis || !out) return B24_ERR_INVALID_ARGUMENT;
    if (tier < 1 || tier > 3) return B24_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));

    if (!analysis->solvable || !analysis->has_preferred_solution || !analysis->preferred_tree) {
        out->solvable = false;
        out->tier = tier;
        out->kind = B24_HINT_UNSOLVABLE;
        out->message = b24_strdup("No solution exists for this hand.");
        return out->message ? B24_OK : B24_ERR_OUT_OF_MEMORY;
    }

    const B24AstNode *root = analysis->preferred_tree;
    if (tier == 1) {
        if (root->is_leaf) return B24_ERR_INVALID_ARGUMENT;
        B24StrBuf sb;
        sb_init(&sb);
        sb_append(&sb, "Final step uses ");
        sb_append(&sb, op_label_utf8(root->op));
        char *msg = sb_take(&sb);
        if (!msg) return B24_ERR_OUT_OF_MEMORY;
        out->solvable = true;
        out->tier = 1;
        out->kind = B24_HINT_LAST_STEP_OP;
        out->op = root->op;
        out->message = msg;
        return B24_OK;
    }
    if (tier == 2) {
        B24Rational lv, rv, rval;
        B24Op fop;
        if (!find_first_leaf_pair(root, &lv, &fop, &rv, &rval)) {
            return B24_ERR_INVALID_ARGUMENT;
        }
        char lbuf[64], rbuf[64], resbuf[64];
        b24_rational_format_display(lv, lbuf, sizeof(lbuf));
        b24_rational_format_display(rv, rbuf, sizeof(rbuf));
        b24_rational_format_display(rval, resbuf, sizeof(resbuf));
        B24StrBuf sb;
        sb_init(&sb);
        sb_append(&sb, "Try combining ");
        sb_append(&sb, lbuf);
        sb_append_char(&sb, ' ');
        sb_append(&sb, op_glyph_utf8(fop));
        sb_append_char(&sb, ' ');
        sb_append(&sb, rbuf);
        sb_append(&sb, " = ");
        sb_append(&sb, resbuf);
        char *msg = sb_take(&sb);
        if (!msg) return B24_ERR_OUT_OF_MEMORY;
        out->solvable = true;
        out->tier = 2;
        out->kind = B24_HINT_FIRST_STEP;
        out->left = lv;
        out->op = fop;
        out->right = rv;
        out->result = rval;
        out->message = msg;
        return B24_OK;
    }

    /* Tier 3 */
    size_t cnt = analysis->distinct_solution_count;
    char *expr_copy = b24_strdup(analysis->preferred_solution.expr);
    if (!expr_copy) return B24_ERR_OUT_OF_MEMORY;

    char num_buf[32];
    snprintf(num_buf, sizeof(num_buf), "%zu", cnt);
    B24StrBuf sb;
    sb_init(&sb);
    sb_append(&sb, analysis->preferred_solution.expr);
    sb_append(&sb, " = 24 (");
    sb_append(&sb, num_buf);
    sb_append(&sb, " distinct ");
    sb_append(&sb, cnt == 1 ? "solution)" : "solutions)");
    char *msg = sb_take(&sb);
    if (!msg) {
        free(expr_copy);
        return B24_ERR_OUT_OF_MEMORY;
    }
    out->solvable = true;
    out->tier = 3;
    out->kind = B24_HINT_FULL_SOLUTION;
    out->expr = expr_copy;
    out->distinct_solution_count = cnt;
    out->message = msg;
    return B24_OK;
}

void b24_hint_free(B24Hint *hint) {
    if (!hint) return;
    free(hint->expr);
    free(hint->message);
    memset(hint, 0, sizeof(*hint));
}

/* -------------------------------------------------------------------------
 * SplitMix64 PRNG (A7, N2, N3)
 * ------------------------------------------------------------------------- */

B24Error b24_parse_u64_decimal(const char *s, uint64_t *out) {
    if (!s || !out || s[0] == '\0') return B24_ERR_INVALID_ARGUMENT;
    if (s[0] == '0') {
        if (s[1] != '\0') return B24_ERR_INVALID_ARGUMENT;
        *out = 0;
        return B24_OK;
    }
    if (s[0] < '1' || s[0] > '9') return B24_ERR_INVALID_ARGUMENT;
    uint64_t val = 0;
    for (size_t i = 0; s[i] != '\0'; i++) {
        char ch = s[i];
        if (ch < '0' || ch > '9') return B24_ERR_INVALID_ARGUMENT;
        uint64_t digit = (uint64_t)(ch - '0');
        if (val > (UINT64_MAX - digit) / 10ULL) {
            return B24_ERR_INVALID_ARGUMENT;
        }
        val = val * 10ULL + digit;
    }
    *out = val;
    return B24_OK;
}

void b24_splitmix64_init(B24SplitMix64 *rng, uint64_t seed) {
    rng->state = seed;
}

uint64_t b24_splitmix64_next(B24SplitMix64 *rng) {
    rng->state += UINT64_C(0x9E3779B97F4A7C15);
    uint64_t z = rng->state;
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    z = z ^ (z >> 31);
    return z;
}

B24Error b24_splitmix64_next_below(B24SplitMix64 *rng, uint64_t bound, uint64_t *out) {
    if (!rng || !out || bound == 0) return B24_ERR_INVALID_ARGUMENT;
    uint64_t threshold = (UINT64_C(0) - bound) % bound;
    uint64_t r = 0;
    do {
        r = b24_splitmix64_next(rng);
    } while (r < threshold);
    *out = r % bound;
    return B24_OK;
}

/* -------------------------------------------------------------------------
 * Deck Generation (A7)
 * ------------------------------------------------------------------------- */

B24Error b24_deal_classic(
    uint64_t seed,
    int32_t difficulty_filter,
    int64_t limit,
    B24ClassicDealResult *out
) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (difficulty_filter != 0 && difficulty_filter != 1 &&
        difficulty_filter != 2 && difficulty_filter != 3) {
        return B24_ERR_INVALID_ARGUMENT;
    }
    if (limit < -1) {
        return B24_ERR_INVALID_ARGUMENT;
    }

    int32_t filtered[495][4];
    size_t filtered_count = 0;
    for (int32_t a = 1; a <= 9; a++) {
        for (int32_t b = a; b <= 9; b++) {
            for (int32_t c = b; c <= 9; c++) {
                for (int32_t d = c; d <= 9; d++) {
                    int32_t h[4] = {a, b, c, d};
                    B24HandAnalysis an;
                    B24Error err = b24_solve_hand(h, &an);
                    if (err != B24_OK) return err;
                    bool keep = an.solvable &&
                                (difficulty_filter == 0 || an.difficulty_dots == difficulty_filter);
                    b24_hand_analysis_free(&an);
                    if (keep) {
                        filtered[filtered_count][0] = a;
                        filtered[filtered_count][1] = b;
                        filtered[filtered_count][2] = c;
                        filtered[filtered_count][3] = d;
                        filtered_count++;
                    }
                }
            }
        }
    }

    if (filtered_count == 0) {
        out->hands = NULL;
        out->hand_count = 0;
        out->exhausted = true;
        return B24_OK;
    }

    B24SplitMix64 rng;
    b24_splitmix64_init(&rng, seed);
    for (size_t i = filtered_count - 1; i >= 1; i--) {
        uint64_t j = 0;
        B24Error err = b24_splitmix64_next_below(&rng, (uint64_t)(i + 1), &j);
        if (err != B24_OK) return err;
        for (int k = 0; k < 4; k++) {
            int32_t tmp = filtered[i][k];
            filtered[i][k] = filtered[j][k];
            filtered[j][k] = tmp;
        }
    }

    size_t count = filtered_count;
    if (limit >= 0 && (uint64_t)limit < count) {
        count = (size_t)limit;
    }

    B24ClassicDealtHand *hands = NULL;
    if (count > 0) {
        hands = (B24ClassicDealtHand *)b24_calloc(count, sizeof(B24ClassicDealtHand));
        if (!hands) return B24_ERR_OUT_OF_MEMORY;
    }

    static const int32_t rots[4] = {0, 90, 180, 270};
    for (size_t i = 0; i < count; i++) {
        B24ClassicDealtHand *dh = &hands[i];
        for (int k = 0; k < 4; k++) {
            dh->hand[k] = filtered[i][k];
            dh->slots[k].value = filtered[i][k];
            dh->slots[k].red_highlight = (filtered[i][k] == 6 || filtered[i][k] == 9);
            dh->slots[k].rotation_deg = rots[k];
        }
        B24Error err = b24_solve_hand(dh->hand, &dh->analysis);
        if (err != B24_OK) {
            for (size_t m = 0; m < i; m++) {
                b24_hand_analysis_free(&hands[m].analysis);
            }
            free(hands);
            return err;
        }
        memcpy(dh->hand_key, dh->analysis.hand_key, sizeof(dh->hand_key));
    }

    out->hands = hands;
    out->hand_count = count;
    out->exhausted = (count >= filtered_count);
    return B24_OK;
}

void b24_classic_deal_free(B24ClassicDealResult *res) {
    if (!res) return;
    for (size_t i = 0; i < res->hand_count; i++) {
        b24_hand_analysis_free(&res->hands[i].analysis);
    }
    free(res->hands);
    memset(res, 0, sizeof(*res));
}

B24Error b24_deal_playing_cards(
    B24DeckType deck_type,
    uint64_t seed,
    bool guaranteed_solvable,
    int64_t limit,
    B24PlayingCardDealResult *out
) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (deck_type != B24_DECK_PLAYING_A10 && deck_type != B24_DECK_PLAYING_AK) {
        return B24_ERR_INVALID_ARGUMENT;
    }
    if (limit < -1) {
        return B24_ERR_INVALID_ARGUMENT;
    }

    int32_t max_rank = (deck_type == B24_DECK_PLAYING_A10) ? 10 : 13;
    B24PlayingCard deck[52];
    size_t deck_len = 0;
    for (int32_t rank = 1; rank <= max_rank; rank++) {
        for (int s = 0; s < 4; s++) {
            B24PlayingCard *c = &deck[deck_len++];
            c->rank = rank;
            c->suit = (B24Suit)s;
            snprintf(c->id, sizeof(c->id), "%d_%s", rank, b24_suit_str(c->suit));
        }
    }

    B24SplitMix64 rng;
    b24_splitmix64_init(&rng, seed);
    for (size_t i = deck_len - 1; i >= 1; i--) {
        uint64_t j = 0;
        B24Error err = b24_splitmix64_next_below(&rng, (uint64_t)(i + 1), &j);
        if (err != B24_OK) return err;
        B24PlayingCard tmp = deck[i];
        deck[i] = deck[j];
        deck[j] = tmp;
    }

    size_t total_blocks = deck_len / 4;
    B24PlayingCardDealtHand *hands = (B24PlayingCardDealtHand *)b24_calloc(
        total_blocks, sizeof(B24PlayingCardDealtHand)
    );
    if (!hands) return B24_ERR_OUT_OF_MEMORY;

    size_t hand_count = 0;
    size_t block = 0;
    while (block < total_blocks) {
        if (limit >= 0 && hand_count >= (size_t)limit) {
            break;
        }
        size_t base = block * 4;
        block++;
        int32_t h[4] = {
            deck[base].rank,
            deck[base + 1].rank,
            deck[base + 2].rank,
            deck[base + 3].rank,
        };
        B24HandAnalysis an;
        B24Error err = b24_solve_hand(h, &an);
        if (err != B24_OK) {
            for (size_t m = 0; m < hand_count; m++) {
                b24_hand_analysis_free(&hands[m].analysis);
            }
            free(hands);
            return err;
        }
        if (guaranteed_solvable && !an.solvable) {
            b24_hand_analysis_free(&an);
            continue;
        }
        B24PlayingCardDealtHand *dh = &hands[hand_count++];
        for (int k = 0; k < 4; k++) {
            dh->cards[k] = deck[base + (size_t)k];
            dh->hand[k] = h[k];
        }
        memcpy(dh->hand_key, an.hand_key, sizeof(dh->hand_key));
        dh->analysis = an;
    }

    if (hand_count == 0) {
        free(hands);
        hands = NULL;
    }
    out->hands = hands;
    out->hand_count = hand_count;
    out->exhausted = (block >= total_blocks);
    return B24_OK;
}

void b24_playing_deal_free(B24PlayingCardDealResult *res) {
    if (!res) return;
    for (size_t i = 0; i < res->hand_count; i++) {
        b24_hand_analysis_free(&res->hands[i].analysis);
    }
    free(res->hands);
    memset(res, 0, sizeof(*res));
}

/* -------------------------------------------------------------------------
 * Non-LLM Computer Opponents (A8)
 * ------------------------------------------------------------------------- */

typedef struct {
    uint64_t base_pct;
    uint64_t frac_pct;
    int32_t claim_min;
    int32_t claim_max;
    int32_t solve_min;
    int32_t solve_max;
} BotRule;

static BotRule lookup_bot_rule(B24SkillLevel skill, int32_t dots) {
    static const BotRule table[4][3] = {
        { /* easy */
            {85, 85, 7000, 13000, 2500, 4500},
            {60, 60, 10000, 18000, 3500, 6000},
            {30, 15, 14000, 24000, 4500, 7500},
        },
        { /* medium */
            {95, 95, 4500, 8500, 1800, 3200},
            {80, 80, 6500, 12500, 2400, 4200},
            {55, 35, 9500, 16500, 3200, 5500},
        },
        { /* hard */
            {99, 99, 2800, 5200, 1200, 2200},
            {92, 92, 4000, 7500, 1600, 2800},
            {80, 70, 5500, 10500, 2200, 3800},
        },
        { /* master */
            {100, 100, 1600, 3000, 800, 1400},
            {98, 98, 2200, 4200, 1000, 1800},
            {95, 92, 3000, 5800, 1400, 2400},
        },
    };
    return table[(int)skill][dots - 1];
}

static int32_t emit_bot_steps(
    const B24AstNode *node,
    const int32_t hand[4],
    bool used[4],
    int32_t *next_tile_id,
    B24ExecutionStep steps[3],
    size_t *step_count
) {
    if (node->is_leaf) {
        for (int32_t i = 0; i < 4; i++) {
            if (!used[i] && hand[i] == (int32_t)node->leaf_value) {
                used[i] = true;
                return i;
            }
        }
        return -1;
    }
    int32_t lid = emit_bot_steps(node->left, hand, used, next_tile_id, steps, step_count);
    int32_t rid = emit_bot_steps(node->right, hand, used, next_tile_id, steps, step_count);
    steps[*step_count].left_tile_id = lid;
    steps[*step_count].op = node->op;
    steps[*step_count].right_tile_id = rid;
    (*step_count)++;
    int32_t res_id = *next_tile_id;
    (*next_tile_id)++;
    return res_id;
}

typedef struct {
    B24Rational val;
    bool hf;
    bool hn;
    bool ud;
    bool amo;
    int32_t score;
} BotAstMetrics;

static B24Error compute_ast_metrics(const B24AstNode *n, BotAstMetrics *out) {
    if (n->is_leaf) {
        out->val.num = n->leaf_value;
        out->val.den = 1;
        out->hf = false;
        out->hn = false;
        out->ud = false;
        out->amo = true;
        out->score = 0;
        return B24_OK;
    }
    BotAstMetrics lm, rm;
    B24Error err = compute_ast_metrics(n->left, &lm);
    if (err != B24_OK) return err;
    err = compute_ast_metrics(n->right, &rm);
    if (err != B24_OK) return err;
    B24Rational v;
    err = b24_rational_eval_op(lm.val, n->op, rm.val, &v);
    if (err != B24_OK) return err;

    int32_t step_cost = 0;
    switch (n->op) {
        case B24_OP_ADD: step_cost = 1; break;
        case B24_OP_MUL: step_cost = 1; break;
        case B24_OP_SUB: step_cost = 2 + (v.num < 0 ? 4 : 0); break;
        case B24_OP_DIV: step_cost = 3 + (v.den > 1 ? 6 : 0); break;
    }
    int32_t nest = ((n->op == B24_OP_SUB || n->op == B24_OP_DIV) && !n->right->is_leaf) ? 2 : 0;

    out->val = v;
    out->hf = lm.hf || rm.hf || (v.den > 1);
    out->hn = lm.hn || rm.hn || (v.num < 0);
    out->ud = lm.ud || rm.ud || (n->op == B24_OP_DIV);
    out->amo = lm.amo && rm.amo && (n->op == B24_OP_ADD || n->op == B24_OP_MUL);
    out->score = lm.score + rm.score + step_cost + nest;
    return B24_OK;
}

static B24Error build_summary_from_ast(const B24AstNode *node, B24SolutionSummary *out) {
    memset(out, 0, sizeof(*out));
    B24Rational val;
    int sign = 0;
    char *ckey = NULL;
    B24Error err = b24_ast_canonicalize(node, &val, &sign, &ckey);
    if (err != B24_OK) return err;
    char *expr = NULL;
    err = b24_ast_format(node, &expr);
    if (err != B24_OK) {
        free(ckey);
        return err;
    }
    BotAstMetrics m;
    err = compute_ast_metrics(node, &m);
    if (err != B24_OK) {
        free(ckey);
        free(expr);
        return err;
    }
    out->canonical_key = ckey;
    out->expr = expr;
    out->complexity_score = m.score;
    out->has_fraction = m.hf;
    out->has_negative = m.hn;
    out->uses_div = m.ud;
    out->add_mul_only = m.amo;
    return B24_OK;
}

B24Error b24_simulate_bot_decision(
    uint64_t seed,
    const int32_t hand[4],
    B24SkillLevel skill,
    B24BotDecision *out
) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if ((int)skill < B24_SKILL_EASY || (int)skill > B24_SKILL_MASTER) {
        return B24_ERR_INVALID_ARGUMENT;
    }
    if (!b24_validate_hand(hand)) {
        return B24_ERR_INVALID_HAND;
    }

    B24HandAnalysis an;
    B24Error err = b24_solve_hand(hand, &an);
    if (err != B24_OK) return err;

    if (!an.solvable || !an.has_difficulty_dots || !an.has_preferred_solution) {
        b24_hand_analysis_free(&an);
        out->will_solve = false;
        return B24_OK;
    }

    BotRule rule = lookup_bot_rule(skill, an.difficulty_dots);
    uint64_t eff_pct = an.requires_fraction ? rule.frac_pct : rule.base_pct;

    B24SplitMix64 rng;
    b24_splitmix64_init(&rng, seed);

    uint64_t roll = 0;
    b24_splitmix64_next_below(&rng, 100, &roll);
    if (roll >= eff_pct) {
        b24_hand_analysis_free(&an);
        out->will_solve = false;
        return B24_OK;
    }

    uint64_t claim_off = 0, solve_off = 0;
    b24_splitmix64_next_below(&rng, (uint64_t)(rule.claim_max - rule.claim_min + 1), &claim_off);
    b24_splitmix64_next_below(&rng, (uint64_t)(rule.solve_max - rule.solve_min + 1), &solve_off);

    const B24AstNode *chosen_tree =
        (skill == B24_SKILL_EASY || skill == B24_SKILL_MEDIUM)
            ? an.easy_medium_tree
            : an.preferred_tree;

    B24SolutionSummary chosen_summary;
    if (skill == B24_SKILL_HARD || skill == B24_SKILL_MASTER) {
        if (!solution_summary_clone(&an.preferred_solution, &chosen_summary)) {
            b24_hand_analysis_free(&an);
            return B24_ERR_OUT_OF_MEMORY;
        }
    } else {
        err = build_summary_from_ast(chosen_tree, &chosen_summary);
        if (err != B24_OK) {
            b24_hand_analysis_free(&an);
            return err;
        }
    }

    bool used[4] = {false, false, false, false};
    int32_t next_id = 4;
    size_t scnt = 0;
    emit_bot_steps(chosen_tree, hand, used, &next_id, out->execution_steps, &scnt);

    out->will_solve = true;
    out->claim_time_ms = rule.claim_min + (int32_t)claim_off;
    out->solve_duration_ms = rule.solve_min + (int32_t)solve_off;
    out->has_chosen_solution = true;
    out->chosen_solution = chosen_summary;
    out->execution_step_count = scnt;

    b24_hand_analysis_free(&an);
    return B24_OK;
}

void b24_bot_decision_free(B24BotDecision *dec) {
    if (!dec) return;
    if (dec->has_chosen_solution) {
        solution_summary_free(&dec->chosen_solution);
    }
    memset(dec, 0, sizeof(*dec));
}

/* -------------------------------------------------------------------------
 * Anonymous Local Solve-Time Telemetry (A9, N4)
 * ------------------------------------------------------------------------- */

bool b24_is_valid_hand_key(const char *hand_key) {
    if (!hand_key) return false;
    int32_t vals[4] = {0, 0, 0, 0};
    const char *p = hand_key;
    for (int part = 0; part < 4; part++) {
        if (*p < '1' || *p > '9') return false;
        int32_t v = 0;
        while (*p >= '0' && *p <= '9') {
            v = v * 10 + (*p - '0');
            if (v > 24) return false;
            p++;
        }
        vals[part] = v;
        if (part < 3) {
            if (*p != ',') return false;
            p++;
        }
    }
    if (*p != '\0') return false;
    return vals[0] <= vals[1] && vals[1] <= vals[2] && vals[2] <= vals[3];
}

B24Error b24_validate_solve_record(const B24SolveRecord *rec) {
    if (!rec) return B24_ERR_INVALID_TELEMETRY_RECORD;
    if (!b24_is_valid_hand_key(rec->hand_key)) {
        return B24_ERR_INVALID_TELEMETRY_RECORD;
    }
    if (rec->deck_type != B24_DECK_CLASSIC_1_9 &&
        rec->deck_type != B24_DECK_PLAYING_A10 &&
        rec->deck_type != B24_DECK_PLAYING_AK) {
        return B24_ERR_INVALID_TELEMETRY_RECORD;
    }
    if (rec->math_dots < 1 || rec->math_dots > 3) {
        return B24_ERR_INVALID_TELEMETRY_RECORD;
    }
    if (rec->solve_ms < 1 || rec->solve_ms > B24_MAX_SOLVE_MS) {
        return B24_ERR_INVALID_TELEMETRY_RECORD;
    }
    if (rec->hints_used < 0 || rec->hints_used > 3) {
        return B24_ERR_INVALID_TELEMETRY_RECORD;
    }
    return B24_OK;
}

static int cmp_i64_asc(const void *pa, const void *pb) {
    int64_t a = *(const int64_t *)pa;
    int64_t b = *(const int64_t *)pb;
    return (a < b) ? -1 : ((a > b) ? 1 : 0);
}

static int cmp_tier_summary(const void *pa, const void *pb) {
    const B24TierSummary *a = (const B24TierSummary *)pa;
    const B24TierSummary *b = (const B24TierSummary *)pb;
    int d = b24_cmp_utf8_bytes(b24_deck_type_str(a->deck_type), b24_deck_type_str(b->deck_type));
    if (d != 0) return d;
    return (a->math_dots < b->math_dots) ? -1 : ((a->math_dots > b->math_dots) ? 1 : 0);
}

static int cmp_hand_summary(const void *pa, const void *pb) {
    const B24HandSummary *a = (const B24HandSummary *)pa;
    const B24HandSummary *b = (const B24HandSummary *)pb;
    int d = b24_cmp_utf8_bytes(b24_deck_type_str(a->deck_type), b24_deck_type_str(b->deck_type));
    if (d != 0) return d;
    if (a->math_dots != b->math_dots) {
        return (a->math_dots < b->math_dots) ? -1 : 1;
    }
    return b24_cmp_utf8_bytes(a->hand_key, b->hand_key);
}

typedef struct {
    B24DeckType deck_type;
    int32_t math_dots;
    char hand_key[16];
    size_t attempts;
    int64_t *solved_ms;
    size_t solved_count;
    size_t solved_cap;
    bool has_median;
    int64_t median_ms;
} TelemetryBucket;

static void buckets_free(TelemetryBucket *b, size_t count) {
    if (!b) return;
    for (size_t i = 0; i < count; i++) {
        free(b[i].solved_ms);
    }
    free(b);
}

static bool bucket_push_solve(TelemetryBucket *b, bool solved, int64_t solve_ms) {
    b->attempts++;
    if (!solved) return true;
    if (b->solved_count == b->solved_cap) {
        size_t next_cap = b->solved_cap == 0 ? 8 : b->solved_cap * 2;
        int64_t *next = (int64_t *)b24_realloc_array(b->solved_ms, next_cap, sizeof(int64_t));
        if (!next) return false;
        b->solved_ms = next;
        b->solved_cap = next_cap;
    }
    b->solved_ms[b->solved_count++] = solve_ms;
    return true;
}

static void bucket_compute_median(TelemetryBucket *b) {
    if (b->solved_count == 0) {
        b->has_median = false;
        b->median_ms = 0;
        return;
    }
    if (b->solved_count > 1) {
        qsort(b->solved_ms, b->solved_count, sizeof(int64_t), cmp_i64_asc);
    }
    b->has_median = true;
    if (b->solved_count % 2 == 1) {
        b->median_ms = b->solved_ms[(b->solved_count - 1) / 2];
    } else {
        b24_i128 a = (b24_i128)b->solved_ms[b->solved_count / 2 - 1];
        b24_i128 c = (b24_i128)b->solved_ms[b->solved_count / 2];
        b->median_ms = (int64_t)((a + c) / 2);
    }
}

static B24Drift classify_drift(size_t solved_count, bool has_med, int64_t med, bool has_base, int64_t base) {
    if (solved_count < 5 || !has_med || !has_base) {
        return B24_DRIFT_INSUFFICIENT_DATA;
    }
    b24_i128 m = (b24_i128)med;
    b24_i128 b = (b24_i128)base;
    if (5 * m <= 4 * b) return B24_DRIFT_EASIER_THAN_MATH;
    if (4 * m >= 5 * b) return B24_DRIFT_HARDER_THAN_MATH;
    return B24_DRIFT_MATCHES;
}

B24Error b24_telemetry_summarize(
    const B24SolveRecord *records,
    size_t record_count,
    B24TelemetrySummary *out
) {
    if (!out) return B24_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (record_count > 0 && !records) {
        return B24_ERR_INVALID_TELEMETRY_RECORD;
    }

    for (size_t i = 0; i < record_count; i++) {
        B24Error err = b24_validate_solve_record(&records[i]);
        if (err != B24_OK) return err;
    }

    if (record_count == 0) {
        return B24_OK;
    }

    TelemetryBucket *tier_buckets = NULL;
    size_t tier_count = 0, tier_cap = 0;
    TelemetryBucket *hand_buckets = NULL;
    size_t hand_count = 0, hand_cap = 0;

    for (size_t i = 0; i < record_count; i++) {
        const B24SolveRecord *r = &records[i];

        /* Tier bucket */
        size_t ti = SIZE_MAX;
        for (size_t j = 0; j < tier_count; j++) {
            if (tier_buckets[j].deck_type == r->deck_type &&
                tier_buckets[j].math_dots == r->math_dots) {
                ti = j;
                break;
            }
        }
        if (ti == SIZE_MAX) {
            if (tier_count == tier_cap) {
                size_t next_cap = tier_cap == 0 ? 8 : tier_cap * 2;
                TelemetryBucket *next = (TelemetryBucket *)b24_realloc_array(
                    tier_buckets, next_cap, sizeof(TelemetryBucket)
                );
                if (!next) goto oom;
                tier_buckets = next;
                tier_cap = next_cap;
            }
            ti = tier_count++;
            memset(&tier_buckets[ti], 0, sizeof(TelemetryBucket));
            tier_buckets[ti].deck_type = r->deck_type;
            tier_buckets[ti].math_dots = r->math_dots;
        }
        if (!bucket_push_solve(&tier_buckets[ti], r->solved, r->solve_ms)) goto oom;

        /* Hand bucket */
        size_t hi = SIZE_MAX;
        for (size_t j = 0; j < hand_count; j++) {
            if (hand_buckets[j].deck_type == r->deck_type &&
                hand_buckets[j].math_dots == r->math_dots &&
                strcmp(hand_buckets[j].hand_key, r->hand_key) == 0) {
                hi = j;
                break;
            }
        }
        if (hi == SIZE_MAX) {
            if (hand_count == hand_cap) {
                size_t next_cap = hand_cap == 0 ? 16 : hand_cap * 2;
                TelemetryBucket *next = (TelemetryBucket *)b24_realloc_array(
                    hand_buckets, next_cap, sizeof(TelemetryBucket)
                );
                if (!next) goto oom;
                hand_buckets = next;
                hand_cap = next_cap;
            }
            hi = hand_count++;
            memset(&hand_buckets[hi], 0, sizeof(TelemetryBucket));
            hand_buckets[hi].deck_type = r->deck_type;
            hand_buckets[hi].math_dots = r->math_dots;
            memcpy(hand_buckets[hi].hand_key, r->hand_key, sizeof(r->hand_key));
        }
        if (!bucket_push_solve(&hand_buckets[hi], r->solved, r->solve_ms)) goto oom;
    }

    B24TierSummary *tiers = (B24TierSummary *)b24_calloc(tier_count, sizeof(B24TierSummary));
    if (!tiers) goto oom;
    B24HandSummary *hands = (B24HandSummary *)b24_calloc(hand_count, sizeof(B24HandSummary));
    if (!hands) {
        free(tiers);
        goto oom;
    }

    for (size_t i = 0; i < tier_count; i++) {
        bucket_compute_median(&tier_buckets[i]);
        tiers[i].deck_type = tier_buckets[i].deck_type;
        tiers[i].math_dots = tier_buckets[i].math_dots;
        tiers[i].attempts = tier_buckets[i].attempts;
        tiers[i].solved_count = tier_buckets[i].solved_count;
        tiers[i].has_median_solve_ms = tier_buckets[i].has_median;
        tiers[i].median_solve_ms = tier_buckets[i].median_ms;
    }

    for (size_t i = 0; i < hand_count; i++) {
        bucket_compute_median(&hand_buckets[i]);
        bool has_base = false;
        int64_t base = 0;
        for (size_t j = 0; j < tier_count; j++) {
            if (tier_buckets[j].deck_type == hand_buckets[i].deck_type &&
                tier_buckets[j].math_dots == hand_buckets[i].math_dots) {
                has_base = tier_buckets[j].has_median;
                base = tier_buckets[j].median_ms;
                break;
            }
        }
        hands[i].deck_type = hand_buckets[i].deck_type;
        hands[i].math_dots = hand_buckets[i].math_dots;
        memcpy(hands[i].hand_key, hand_buckets[i].hand_key, sizeof(hands[i].hand_key));
        hands[i].attempts = hand_buckets[i].attempts;
        hands[i].solved_count = hand_buckets[i].solved_count;
        hands[i].has_median_solve_ms = hand_buckets[i].has_median;
        hands[i].median_solve_ms = hand_buckets[i].median_ms;
        hands[i].drift = classify_drift(
            hand_buckets[i].solved_count,
            hand_buckets[i].has_median,
            hand_buckets[i].median_ms,
            has_base,
            base
        );
    }

    if (tier_count > 1) qsort(tiers, tier_count, sizeof(B24TierSummary), cmp_tier_summary);
    if (hand_count > 1) qsort(hands, hand_count, sizeof(B24HandSummary), cmp_hand_summary);

    buckets_free(tier_buckets, tier_count);
    buckets_free(hand_buckets, hand_count);

    out->tiers = tiers;
    out->tier_count = tier_count;
    out->hands = hands;
    out->hand_count = hand_count;
    return B24_OK;

oom:
    buckets_free(tier_buckets, tier_count);
    buckets_free(hand_buckets, hand_count);
    return B24_ERR_OUT_OF_MEMORY;
}

void b24_telemetry_summary_free(B24TelemetrySummary *summary) {
    if (!summary) return;
    free(summary->tiers);
    free(summary->hands);
    memset(summary, 0, sizeof(*summary));
}
