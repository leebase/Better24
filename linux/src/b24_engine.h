#ifndef B24_ENGINE_H
#define B24_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Note: __int128 is strictly internal to b24_engine.c and never exposed here. */

typedef enum {
    B24_OK = 0,
    B24_ERR_DIV_BY_ZERO,
    B24_ERR_OVERFLOW,
    B24_ERR_INVALID_HAND,
    B24_ERR_INVALID_OP,
    B24_ERR_TERMINAL_STATE,
    B24_ERR_SAME_TILE,
    B24_ERR_UNKNOWN_TILE,
    B24_ERR_INPUT_TOO_LONG,
    B24_ERR_EMPTY_INPUT,
    B24_ERR_SYNTAX_ERROR,
    B24_ERR_WRONG_NUMBERS,
    B24_ERR_INVALID_TELEMETRY_RECORD,
    B24_ERR_INVALID_ARGUMENT,
    B24_ERR_OUT_OF_MEMORY
} B24Error;

const char *b24_error_code_str(B24Error err);

typedef enum {
    B24_OP_ADD = 0,
    B24_OP_SUB = 1,
    B24_OP_MUL = 2,
    B24_OP_DIV = 3
} B24Op;

const char *b24_op_str(B24Op op);
bool b24_op_from_str(const char *s, B24Op *out_op);

/* Unsigned raw UTF-8 byte comparator (N6). */
int b24_cmp_utf8_bytes(const char *a, const char *b);

/* Exact reduced rational p/q with |p| <= INT64_MAX and 1 <= q <= INT64_MAX. */
typedef struct {
    int64_t num;
    int64_t den;
} B24Rational;

B24Error b24_rational_make(int64_t num, int64_t den, B24Rational *out);
B24Error b24_rational_parse_strings(const char *num_str, const char *den_str, B24Rational *out);
B24Error b24_rational_eval_op(B24Rational a, B24Op op, B24Rational b, B24Rational *out);
bool b24_rational_equal(B24Rational a, B24Rational b);
bool b24_rational_is_target24(B24Rational r);
void b24_rational_format_display(B24Rational r, char *buf, size_t buf_size);

/* AST node for expression canonicalization, solving, and hints. */
typedef struct B24AstNode B24AstNode;
struct B24AstNode {
    bool is_leaf;
    int64_t leaf_value;
    B24Op op;
    B24AstNode *left;
    B24AstNode *right;
};

void b24_ast_free(B24AstNode *node);
B24Error b24_parse_normalized_expr(const char *input, size_t input_len, B24AstNode **out_ast);
B24Error b24_ast_format(const B24AstNode *node, char **out_str);
B24Error b24_ast_canonicalize(
    const B24AstNode *node,
    B24Rational *out_value,
    int *out_sign,
    char **out_canonical_key
);

/* Solver & 5-factor difficulty classification. */
typedef struct {
    char *canonical_key;
    char *expr;
    int32_t complexity_score;
    bool has_fraction;
    bool has_negative;
    bool uses_div;
    bool add_mul_only;
} B24SolutionSummary;

typedef struct {
    int32_t hand[4];
    char hand_key[16];
    bool solvable;
    size_t distinct_solution_count;
    bool has_requires_fraction;
    bool requires_fraction;
    bool has_requires_negative;
    bool requires_negative;
    bool add_mul_only_solvable;
    bool has_min_complexity_score;
    int32_t min_complexity_score;
    bool has_difficulty_dots;
    int32_t difficulty_dots;
    bool has_preferred_solution;
    B24SolutionSummary preferred_solution;
    B24SolutionSummary *solutions;
    B24AstNode *preferred_tree;
    B24AstNode *easy_medium_tree;
} B24HandAnalysis;

bool b24_validate_hand(const int32_t hand[4]);
void b24_format_hand_key(const int32_t hand[4], char out_key[16]);
B24Error b24_solve_hand(const int32_t hand[4], B24HandAnalysis *out);
void b24_hand_analysis_free(B24HandAnalysis *analysis);

/* Interactive tile-merging reducer state machine. */
typedef struct {
    int32_t id;
    B24Rational value;
    char *expr;
    int32_t prec;
    bool is_derived;
} B24Tile;

typedef struct {
    int32_t left_tile_id;
    int32_t right_tile_id;
    B24Op op;
    B24Tile result_tile;
    B24Tile *previous_tiles;
    size_t previous_tile_count;
} B24HistoryEntry;

typedef enum {
    B24_STATUS_IN_PROGRESS = 0,
    B24_STATUS_SOLVED = 1,
    B24_STATUS_DEAD_END = 2
} B24ReducerStatus;

const char *b24_reducer_status_str(B24ReducerStatus status);

typedef struct {
    B24Tile *tiles;
    size_t tile_count;
    int32_t next_tile_id;
    B24HistoryEntry *history;
    size_t history_count;
    size_t history_cap;
    int32_t revision;
    B24ReducerStatus status;
} B24ReducerState;

B24Error b24_reducer_init(B24ReducerState *state, const int32_t hand[4]);
void b24_reducer_free(B24ReducerState *state);
B24Error b24_reducer_step(
    B24ReducerState *state,
    int32_t left_tile_id,
    B24Op op,
    int32_t right_tile_id
);
B24Error b24_reducer_undo(B24ReducerState *state);
B24Error b24_reducer_reset(B24ReducerState *state);

/* Strict expression parser & verifier. */
typedef struct {
    B24Rational value;
    bool equals24;
    char *canonical_key;
    char *normalized_expr;
} B24VerifyResult;

B24Error b24_verify_expression(
    const int32_t hand[4],
    const char *input,
    size_t input_len,
    B24VerifyResult *out
);
void b24_verify_result_free(B24VerifyResult *res);

/* Progressive 3-tier hints. */
typedef enum {
    B24_HINT_UNSOLVABLE = 0,
    B24_HINT_LAST_STEP_OP = 1,
    B24_HINT_FIRST_STEP = 2,
    B24_HINT_FULL_SOLUTION = 3
} B24HintKind;

typedef struct {
    bool solvable;
    int32_t tier;
    B24HintKind kind;
    B24Op op;
    B24Rational left;
    B24Rational right;
    B24Rational result;
    char *expr;
    size_t distinct_solution_count;
    char *message;
} B24Hint;

B24Error b24_get_hint(const B24HandAnalysis *analysis, int32_t tier, B24Hint *out);
void b24_hint_free(B24Hint *hint);

/* SplitMix64 PRNG (N2, N3). */
typedef struct {
    uint64_t state;
} B24SplitMix64;

B24Error b24_parse_u64_decimal(const char *s, uint64_t *out);
void b24_splitmix64_init(B24SplitMix64 *rng, uint64_t seed);
uint64_t b24_splitmix64_next(B24SplitMix64 *rng);
B24Error b24_splitmix64_next_below(B24SplitMix64 *rng, uint64_t bound, uint64_t *out);

/* Decks. */
typedef enum {
    B24_DECK_CLASSIC_1_9 = 0,
    B24_DECK_PLAYING_A10 = 1,
    B24_DECK_PLAYING_AK = 2
} B24DeckType;

const char *b24_deck_type_str(B24DeckType dt);
bool b24_deck_type_from_str(const char *s, B24DeckType *out);

typedef enum {
    B24_SUIT_SPADES = 0,
    B24_SUIT_HEARTS = 1,
    B24_SUIT_DIAMONDS = 2,
    B24_SUIT_CLUBS = 3
} B24Suit;

const char *b24_suit_str(B24Suit suit);

typedef struct {
    int32_t value;
    bool red_highlight;
    int32_t rotation_deg;
} B24ClassicSlot;

typedef struct {
    int32_t hand[4];
    char hand_key[16];
    B24ClassicSlot slots[4];
    B24HandAnalysis analysis;
} B24ClassicDealtHand;

typedef struct {
    B24ClassicDealtHand *hands;
    size_t hand_count;
    bool exhausted;
} B24ClassicDealResult;

/* difficulty_filter: 0 for "all", or 1, 2, 3. limit < 0 means unlimited. */
B24Error b24_deal_classic(
    uint64_t seed,
    int32_t difficulty_filter,
    int64_t limit,
    B24ClassicDealResult *out
);
void b24_classic_deal_free(B24ClassicDealResult *res);

typedef struct {
    char id[16];
    int32_t rank;
    B24Suit suit;
} B24PlayingCard;

typedef struct {
    B24PlayingCard cards[4];
    int32_t hand[4];
    char hand_key[16];
    B24HandAnalysis analysis;
} B24PlayingCardDealtHand;

typedef struct {
    B24PlayingCardDealtHand *hands;
    size_t hand_count;
    bool exhausted;
} B24PlayingCardDealResult;

/* limit < 0 means unlimited. */
B24Error b24_deal_playing_cards(
    B24DeckType deck_type,
    uint64_t seed,
    bool guaranteed_solvable,
    int64_t limit,
    B24PlayingCardDealResult *out
);
void b24_playing_deal_free(B24PlayingCardDealResult *res);

/* Non-LLM Bots. */
typedef enum {
    B24_SKILL_EASY = 0,
    B24_SKILL_MEDIUM = 1,
    B24_SKILL_HARD = 2,
    B24_SKILL_MASTER = 3
} B24SkillLevel;

const char *b24_skill_str(B24SkillLevel skill);
bool b24_skill_from_str(const char *s, B24SkillLevel *out);

typedef struct {
    int32_t left_tile_id;
    B24Op op;
    int32_t right_tile_id;
} B24ExecutionStep;

typedef struct {
    bool will_solve;
    int32_t claim_time_ms;
    int32_t solve_duration_ms;
    bool has_chosen_solution;
    B24SolutionSummary chosen_solution;
    B24ExecutionStep execution_steps[3];
    size_t execution_step_count;
} B24BotDecision;

B24Error b24_simulate_bot_decision(
    uint64_t seed,
    const int32_t hand[4],
    B24SkillLevel skill,
    B24BotDecision *out
);
void b24_bot_decision_free(B24BotDecision *dec);

/* Anonymous local solve-time telemetry (N4, A9). */
#define B24_MAX_SOLVE_MS INT64_C(9007199254740991)

typedef struct {
    char hand_key[16];
    B24DeckType deck_type;
    int32_t math_dots;
    int64_t solve_ms;
    int32_t hints_used;
    bool solved;
} B24SolveRecord;

typedef enum {
    B24_DRIFT_INSUFFICIENT_DATA = 0,
    B24_DRIFT_EASIER_THAN_MATH = 1,
    B24_DRIFT_HARDER_THAN_MATH = 2,
    B24_DRIFT_MATCHES = 3
} B24Drift;

const char *b24_drift_str(B24Drift drift);

typedef struct {
    B24DeckType deck_type;
    int32_t math_dots;
    size_t attempts;
    size_t solved_count;
    bool has_median_solve_ms;
    int64_t median_solve_ms;
} B24TierSummary;

typedef struct {
    B24DeckType deck_type;
    int32_t math_dots;
    char hand_key[16];
    size_t attempts;
    size_t solved_count;
    bool has_median_solve_ms;
    int64_t median_solve_ms;
    B24Drift drift;
} B24HandSummary;

typedef struct {
    B24TierSummary *tiers;
    size_t tier_count;
    B24HandSummary *hands;
    size_t hand_count;
} B24TelemetrySummary;

bool b24_is_valid_hand_key(const char *hand_key);
B24Error b24_validate_solve_record(const B24SolveRecord *rec);
B24Error b24_telemetry_summarize(
    const B24SolveRecord *records,
    size_t record_count,
    B24TelemetrySummary *out
);
void b24_telemetry_summary_free(B24TelemetrySummary *summary);

/* Test hook for deterministic allocation-failure leak testing (-1 disables). */
void b24_test_set_alloc_fail_countdown(int64_t countdown);

#ifdef __cplusplus
}
#endif

#endif /* B24_ENGINE_H */
