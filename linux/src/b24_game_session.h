#ifndef B24_GAME_SESSION_H
#define B24_GAME_SESSION_H

#include "b24_engine.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define B24_BLITZ_DURATION_MS  UINT64_C(180000)
#define B24_BUZZER_SHOT_MS     UINT64_C(15000)
#define B24_AUTO_ADVANCE_MS    UINT64_C(1500)

typedef uint64_t (*B24ClockNowMsFn)(void *ctx);

typedef enum {
    B24_PAUSE_NONE        = 0u,
    B24_PAUSE_MODAL       = 1u << 0,
    B24_PAUSE_MENU        = 1u << 1,
    B24_PAUSE_FOCUS_LOST  = 1u << 2,
    B24_PAUSE_MODE_SWITCH = 1u << 3
} B24PauseReason;

typedef enum {
    B24_MODE_SOLO = 0,
    B24_MODE_BLITZ = 1,
    B24_MODE_VS_BOT = 2,
    B24_MODE_BUZZER_4P = 3
} B24GameMode;

typedef enum {
    B24_BOT_PHASE_IDLE = 0,
    B24_BOT_PHASE_WAITING_CLAIM = 1,
    B24_BOT_PHASE_EXECUTING = 2,
    B24_BOT_PHASE_DONE = 3
} B24BotPhase;

typedef struct {
    bool is_playing_cards;
    int32_t hand[4];
    char hand_key[16];
    B24ClassicSlot classic_slots[4];
    B24PlayingCard playing_cards[4];
    B24HandAnalysis analysis;
} B24ActiveCard;

typedef struct {
    B24ClockNowMsFn now_ms;
    void *clock_ctx;

    uint64_t generation_id;
    uint32_t pause_mask;

    B24GameMode mode;
    B24DeckType deck_type;
    int32_t difficulty_filter; /* 0 = all, 1..3 */
    bool guaranteed_solvable;
    bool daily_10_card;
    uint64_t seed;
    uint64_t deal_epoch;

    /* Dealt deck buffer */
    B24ActiveCard *cards;
    size_t card_count;
    size_t card_index;

    /* Current hand reducer & UI selection */
    B24ReducerState reducer;
    bool has_reducer;
    int32_t selected_tile_id; /* -1 if none */
    bool has_selected_op;
    B24Op selected_op;

    /* Hints */
    int32_t hints_revealed; /* 0..3 */
    B24Hint hints[3];
    bool hint_valid[3];

    /* Hand completion & auto-advance */
    bool card_completed;
    bool card_solved_by_human;
    bool card_solved_by_bot;
    bool card_all_forfeited;
    uint64_t hand_active_ms;
    uint64_t hand_resumed_at_ms;
    bool advance_pending;
    uint64_t advance_deadline_ms;
    uint64_t advance_remaining_ms;

    /* Timed Blitz */
    bool blitz_active;
    bool blitz_finished;
    uint64_t blitz_deadline_ms;
    uint64_t blitz_remaining_ms;
    int32_t blitz_score;
    int32_t blitz_attempted;

    /* vs Non-LLM Bot */
    B24SkillLevel bot_skill;
    bool has_bot_decision;
    B24BotDecision bot_decision;
    B24BotPhase bot_phase;
    size_t bot_step_index;
    uint64_t bot_phase_deadline_ms;
    uint64_t bot_phase_remaining_ms;
    int32_t human_score;
    int32_t bot_score;

    /* 4-Player Local Buzzer */
    int32_t player_count; /* 2..4 */
    int32_t player_scores[4];
    bool player_locked_out[4];
    int32_t claiming_player; /* -1 if open */
    uint64_t shot_deadline_ms;
    uint64_t shot_remaining_ms;
    int32_t target_score;
    bool match_over;
    int32_t match_winner; /* -1 if none */

    /* Status message for retro status bar */
    char status_msg[160];

    /* Pending telemetry record for storage pickup */
    bool has_pending_telemetry;
    B24SolveRecord pending_telemetry;
} B24GameSession;

bool b24_session_init(
    B24GameSession *s,
    B24ClockNowMsFn now_fn,
    void *clock_ctx,
    uint64_t seed
);
void b24_session_free(B24GameSession *s);

uint64_t b24_session_now(const B24GameSession *s);

/* Pause / resume bitmask */
void b24_session_pause(B24GameSession *s, B24PauseReason reason);
void b24_session_resume(B24GameSession *s, B24PauseReason reason);
bool b24_session_is_paused(const B24GameSession *s);

/* Mode / Deck configuration & deals */
bool b24_session_start(
    B24GameSession *s,
    B24GameMode mode,
    B24DeckType deck_type,
    int32_t difficulty_filter,
    bool guaranteed_solvable,
    bool daily_10_card,
    B24SkillLevel bot_skill,
    int32_t player_count,
    uint64_t seed
);

/* Tick timers (Blitz, Bot claim/exec, Buzzer 15s shot clock, post-solve auto-advance) */
void b24_session_tick(B24GameSession *s);

/* Gameplay actions */
bool b24_session_click_tile(B24GameSession *s, int32_t tile_id);
bool b24_session_select_op(B24GameSession *s, B24Op op);
bool b24_session_undo(B24GameSession *s);
bool b24_session_reset_hand(B24GameSession *s);
bool b24_session_skip_hand(B24GameSession *s);
bool b24_session_next_card(B24GameSession *s);
bool b24_session_reveal_next_hint(B24GameSession *s);
bool b24_session_claim_no_solution(B24GameSession *s);
bool b24_session_submit_expression(B24GameSession *s, const char *expr, B24Error *out_err);

/* Buzzer controls (seat 0..player_count-1) */
bool b24_session_buzz_player(B24GameSession *s, int32_t seat);

/* Stale async bot callback guard */
bool b24_session_on_async_bot_result(
    B24GameSession *s,
    uint64_t generation_id,
    const B24BotDecision *dec
);

/* Remaining milliseconds helpers */
uint64_t b24_session_blitz_remaining_ms(const B24GameSession *s);
uint64_t b24_session_shot_remaining_ms(const B24GameSession *s);
uint64_t b24_session_bot_remaining_ms(const B24GameSession *s);

const B24ActiveCard *b24_session_current_card(const B24GameSession *s);
bool b24_session_take_telemetry(B24GameSession *s, B24SolveRecord *out);

#ifdef __cplusplus
}
#endif

#endif /* B24_GAME_SESSION_H */
