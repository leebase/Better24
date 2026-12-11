#include "b24_game_session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void free_active_cards(B24GameSession *s) {
    if (s->cards) {
        for (size_t i = 0; i < s->card_count; i++) {
            b24_hand_analysis_free(&s->cards[i].analysis);
        }
        free(s->cards);
        s->cards = NULL;
    }
    s->card_count = 0;
    s->card_index = 0;
}

static void free_current_hints(B24GameSession *s) {
    for (int i = 0; i < 3; i++) {
        if (s->hint_valid[i]) {
            b24_hint_free(&s->hints[i]);
            s->hint_valid[i] = false;
        }
    }
    s->hints_revealed = 0;
}

static void free_bot_state(B24GameSession *s) {
    if (s->has_bot_decision) {
        b24_bot_decision_free(&s->bot_decision);
        s->has_bot_decision = false;
    }
    s->bot_phase = B24_BOT_PHASE_IDLE;
    s->bot_step_index = 0;
    s->bot_phase_deadline_ms = 0;
    s->bot_phase_remaining_ms = 0;
}

uint64_t b24_session_now(const B24GameSession *s) {
    if (!s || !s->now_ms) return 0;
    return s->now_ms(s->clock_ctx);
}

bool b24_session_is_paused(const B24GameSession *s) {
    return s && (s->pause_mask != B24_PAUSE_NONE);
}

const B24ActiveCard *b24_session_current_card(const B24GameSession *s) {
    if (!s || !s->cards || s->card_index >= s->card_count) return NULL;
    return &s->cards[s->card_index];
}

static uint64_t compute_elapsed_hand_ms(const B24GameSession *s, uint64_t now) {
    uint64_t total = s->hand_active_ms;
    if (s->pause_mask == B24_PAUSE_NONE && !s->card_completed && now >= s->hand_resumed_at_ms) {
        total += (now - s->hand_resumed_at_ms);
    }
    if (total < 1) total = 1;
    if (total > (uint64_t)B24_MAX_SOLVE_MS) total = (uint64_t)B24_MAX_SOLVE_MS;
    return total;
}

static void emit_telemetry_if_valid(B24GameSession *s, bool solved, uint64_t now) {
    const B24ActiveCard *card = b24_session_current_card(s);
    if (!card || !card->analysis.has_difficulty_dots) {
        return; /* Never emit bogus mathDots for unsolvable 52-card hands */
    }
    int32_t dots = card->analysis.difficulty_dots;
    if (dots < 1 || dots > 3) return;
    int32_t hints = s->hints_revealed;
    if (hints < 0) hints = 0;
    if (hints > 3) hints = 3;

    B24SolveRecord rec;
    memset(&rec, 0, sizeof(rec));
    memcpy(rec.hand_key, card->hand_key, sizeof(rec.hand_key));
    rec.deck_type = s->deck_type;
    rec.math_dots = dots;
    rec.solve_ms = (int64_t)compute_elapsed_hand_ms(s, now);
    rec.hints_used = hints;
    rec.solved = solved;
    if (b24_validate_solve_record(&rec) == B24_OK) {
        s->pending_telemetry = rec;
        s->has_pending_telemetry = true;
    }
}

bool b24_session_take_telemetry(B24GameSession *s, B24SolveRecord *out) {
    if (!s || !out || !s->has_pending_telemetry) return false;
    *out = s->pending_telemetry;
    s->has_pending_telemetry = false;
    return true;
}

static bool deal_batch(B24GameSession *s, uint64_t batch_seed, size_t max_cards) {
    free_active_cards(s);

    if (s->deck_type == B24_DECK_CLASSIC_1_9) {
        B24ClassicDealResult cdr;
        int64_t lim = (max_cards > 0) ? (int64_t)max_cards : -1;
        if (b24_deal_classic(batch_seed, s->difficulty_filter, lim, &cdr) != B24_OK) {
            return false;
        }
        if (cdr.hand_count == 0) {
            b24_classic_deal_free(&cdr);
            return false;
        }
        s->cards = (B24ActiveCard *)calloc(cdr.hand_count, sizeof(B24ActiveCard));
        if (!s->cards) {
            b24_classic_deal_free(&cdr);
            return false;
        }
        s->card_count = cdr.hand_count;
        for (size_t i = 0; i < cdr.hand_count; i++) {
            B24ActiveCard *dst = &s->cards[i];
            dst->is_playing_cards = false;
            memcpy(dst->hand, cdr.hands[i].hand, sizeof(dst->hand));
            memcpy(dst->hand_key, cdr.hands[i].hand_key, sizeof(dst->hand_key));
            memcpy(dst->classic_slots, cdr.hands[i].slots, sizeof(dst->classic_slots));
            /* Move analysis ownership */
            dst->analysis = cdr.hands[i].analysis;
            memset(&cdr.hands[i].analysis, 0, sizeof(B24HandAnalysis));
        }
        b24_classic_deal_free(&cdr);
        return true;
    }

    B24PlayingCardDealResult pdr;
    int64_t lim = (max_cards > 0) ? (int64_t)max_cards : -1;
    bool gs = s->daily_10_card ? true : s->guaranteed_solvable;
    if (b24_deal_playing_cards(s->deck_type, batch_seed, gs, lim, &pdr) != B24_OK) {
        return false;
    }
    if (pdr.hand_count == 0) {
        b24_playing_deal_free(&pdr);
        return false;
    }
    s->cards = (B24ActiveCard *)calloc(pdr.hand_count, sizeof(B24ActiveCard));
    if (!s->cards) {
        b24_playing_deal_free(&pdr);
        return false;
    }
    s->card_count = pdr.hand_count;
    for (size_t i = 0; i < pdr.hand_count; i++) {
        B24ActiveCard *dst = &s->cards[i];
        dst->is_playing_cards = true;
        memcpy(dst->hand, pdr.hands[i].hand, sizeof(dst->hand));
        memcpy(dst->hand_key, pdr.hands[i].hand_key, sizeof(dst->hand_key));
        memcpy(dst->playing_cards, pdr.hands[i].cards, sizeof(dst->playing_cards));
        dst->analysis = pdr.hands[i].analysis;
        memset(&pdr.hands[i].analysis, 0, sizeof(B24HandAnalysis));
    }
    b24_playing_deal_free(&pdr);
    return true;
}

static void setup_bot_for_current_card(B24GameSession *s, uint64_t now) {
    free_bot_state(s);
    if (s->mode != B24_MODE_VS_BOT) return;
    const B24ActiveCard *card = b24_session_current_card(s);
    if (!card) return;

    uint64_t bseed = s->seed ^
                     ((s->deal_epoch + 1ULL) * UINT64_C(0x9E3779B97F4A7C15)) ^
                     ((uint64_t)s->card_index * UINT64_C(0xBF58476D1CE4E5B9));
    B24BotDecision dec;
    if (b24_simulate_bot_decision(bseed, card->hand, s->bot_skill, &dec) != B24_OK) {
        return;
    }
    s->has_bot_decision = true;
    s->bot_decision = dec;
    if (dec.will_solve) {
        s->bot_phase = B24_BOT_PHASE_WAITING_CLAIM;
        s->bot_step_index = 0;
        s->bot_phase_remaining_ms = (uint64_t)dec.claim_time_ms;
        s->bot_phase_deadline_ms = now + s->bot_phase_remaining_ms;
    } else {
        s->bot_phase = B24_BOT_PHASE_IDLE;
    }
}

static bool load_current_card_state(B24GameSession *s, uint64_t now) {
    s->generation_id++;
    if (s->has_reducer) {
        b24_reducer_free(&s->reducer);
        s->has_reducer = false;
    }
    free_current_hints(s);
    free_bot_state(s);

    const B24ActiveCard *card = b24_session_current_card(s);
    if (!card) return false;
    if (b24_reducer_init(&s->reducer, card->hand) != B24_OK) {
        return false;
    }
    s->has_reducer = true;
    s->selected_tile_id = -1;
    s->has_selected_op = false;

    s->card_completed = false;
    s->card_solved_by_human = false;
    s->card_solved_by_bot = false;
    s->card_all_forfeited = false;
    s->hand_active_ms = 0;
    s->hand_resumed_at_ms = now;
    s->advance_pending = false;
    s->advance_deadline_ms = 0;
    s->advance_remaining_ms = 0;

    for (int i = 0; i < 4; i++) s->player_locked_out[i] = false;
    s->claiming_player = -1;
    s->shot_deadline_ms = 0;
    s->shot_remaining_ms = 0;

    if (s->mode == B24_MODE_VS_BOT) {
        setup_bot_for_current_card(s, now);
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "vs Bot (%s): Solve before the bot claims!", b24_skill_str(s->bot_skill));
    } else if (s->mode == B24_MODE_BUZZER_4P) {
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "Buzzer Ready! Keys: Q (P1), P (P2)%s%s",
                 s->player_count >= 3 ? ", Z (P3)" : "",
                 s->player_count >= 4 ? ", M (P4)" : "");
    } else if (s->mode == B24_MODE_BLITZ) {
        snprintf(s->status_msg, sizeof(s->status_msg),
                 s->daily_10_card ? "Daily 10-Card Blitz (%zu/%zu)" : "Timed Blitz: Solve fast!",
                 s->card_index + 1, s->card_count);
    } else {
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "Select two tiles and an operation to make 24.");
    }
    return true;
}

static bool advance_to_next_card(B24GameSession *s, uint64_t now) {
    s->card_index++;
    if (s->card_index >= s->card_count) {
        if (s->daily_10_card && s->mode == B24_MODE_BLITZ) {
            s->blitz_active = false;
            s->blitz_finished = true;
            s->advance_pending = false;
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Daily 10-Card Complete! Score: %d / %d", s->blitz_score, s->blitz_attempted);
            return true;
        }
        s->deal_epoch++;
        uint64_t next_seed = s->seed ^ (s->deal_epoch * UINT64_C(0x9E3779B97F4A7C15));
        if (!deal_batch(s, next_seed, 0)) {
            return false;
        }
        s->card_index = 0;
    }
    return load_current_card_state(s, now);
}

static bool check_blitz_expiry(B24GameSession *s, uint64_t now) {
    if (s->mode == B24_MODE_BLITZ && s->blitz_active && !s->blitz_finished &&
        s->pause_mask == B24_PAUSE_NONE) {
        if (now >= s->blitz_deadline_ms) {
            s->blitz_active = false;
            s->blitz_finished = true;
            s->blitz_remaining_ms = 0;
            s->advance_pending = false;
            s->advance_remaining_ms = 0;
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Time's Up! Blitz Score: %d / %d", s->blitz_score, s->blitz_attempted);
            return true;
        }
    }
    return false;
}

bool b24_session_init(
    B24GameSession *s,
    B24ClockNowMsFn now_fn,
    void *clock_ctx,
    uint64_t seed
) {
    if (!s || !now_fn) return false;
    memset(s, 0, sizeof(*s));
    s->now_ms = now_fn;
    s->clock_ctx = clock_ctx;
    s->selected_tile_id = -1;
    s->claiming_player = -1;
    s->match_winner = -1;
    s->target_score = 5;
    s->player_count = 4;
    return b24_session_start(
        s,
        B24_MODE_SOLO,
        B24_DECK_CLASSIC_1_9,
        0,
        true,
        false,
        B24_SKILL_MEDIUM,
        4,
        seed
    );
}

void b24_session_free(B24GameSession *s) {
    if (!s) return;
    if (s->has_reducer) {
        b24_reducer_free(&s->reducer);
        s->has_reducer = false;
    }
    free_current_hints(s);
    free_bot_state(s);
    free_active_cards(s);
}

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
) {
    if (!s) return false;
    if (player_count < 2) player_count = 2;
    if (player_count > 4) player_count = 4;

    s->generation_id++;
    s->mode = mode;
    s->deck_type = deck_type;
    s->difficulty_filter = difficulty_filter;
    s->guaranteed_solvable = guaranteed_solvable;
    s->daily_10_card = daily_10_card;
    s->bot_skill = bot_skill;
    s->player_count = player_count;
    s->seed = seed;
    s->deal_epoch = 0;

    s->blitz_active = false;
    s->blitz_finished = false;
    s->blitz_deadline_ms = 0;
    s->blitz_remaining_ms = 0;
    s->blitz_score = 0;
    s->blitz_attempted = 0;

    s->human_score = 0;
    s->bot_score = 0;

    for (int i = 0; i < 4; i++) s->player_scores[i] = 0;
    s->match_over = false;
    s->match_winner = -1;
    s->has_pending_telemetry = false;

    size_t max_c = (daily_10_card && mode == B24_MODE_BLITZ) ? 10 : 0;
    if (!deal_batch(s, seed, max_c)) {
        return false;
    }

    uint64_t now = b24_session_now(s);
    if (!load_current_card_state(s, now)) {
        return false;
    }

    if (mode == B24_MODE_BLITZ) {
        s->blitz_active = true;
        s->blitz_finished = false;
        s->blitz_remaining_ms = B24_BLITZ_DURATION_MS;
        s->blitz_deadline_ms = now + B24_BLITZ_DURATION_MS;
    }
    return true;
}

void b24_session_pause(B24GameSession *s, B24PauseReason reason) {
    if (!s || reason == B24_PAUSE_NONE) return;
    if (s->pause_mask == B24_PAUSE_NONE) {
        uint64_t now = b24_session_now(s);
        if (!s->card_completed && now >= s->hand_resumed_at_ms) {
            s->hand_active_ms += (now - s->hand_resumed_at_ms);
        }
        if (s->mode == B24_MODE_BLITZ && s->blitz_active && !s->blitz_finished) {
            s->blitz_remaining_ms = (s->blitz_deadline_ms > now) ? (s->blitz_deadline_ms - now) : 0;
        }
        if (s->mode == B24_MODE_VS_BOT &&
            (s->bot_phase == B24_BOT_PHASE_WAITING_CLAIM || s->bot_phase == B24_BOT_PHASE_EXECUTING)) {
            s->bot_phase_remaining_ms =
                (s->bot_phase_deadline_ms > now) ? (s->bot_phase_deadline_ms - now) : 0;
        }
        if (s->mode == B24_MODE_BUZZER_4P && s->claiming_player >= 0 && !s->card_completed) {
            s->shot_remaining_ms = (s->shot_deadline_ms > now) ? (s->shot_deadline_ms - now) : 0;
        }
        if (s->advance_pending) {
            s->advance_remaining_ms =
                (s->advance_deadline_ms > now) ? (s->advance_deadline_ms - now) : 0;
        }
    }
    s->pause_mask |= (uint32_t)reason;
}

void b24_session_resume(B24GameSession *s, B24PauseReason reason) {
    if (!s || reason == B24_PAUSE_NONE) return;
    uint32_t prev = s->pause_mask;
    s->pause_mask &= ~((uint32_t)reason);
    if (prev != B24_PAUSE_NONE && s->pause_mask == B24_PAUSE_NONE) {
        uint64_t now = b24_session_now(s);
        s->hand_resumed_at_ms = now;
        if (s->mode == B24_MODE_BLITZ && s->blitz_active && !s->blitz_finished) {
            s->blitz_deadline_ms = now + s->blitz_remaining_ms;
        }
        if (s->mode == B24_MODE_VS_BOT) {
            if (s->bot_phase == B24_BOT_PHASE_WAITING_CLAIM || s->bot_phase == B24_BOT_PHASE_EXECUTING) {
                s->bot_phase_deadline_ms = now + s->bot_phase_remaining_ms;
            } else if (!s->card_completed && !s->has_bot_decision) {
                setup_bot_for_current_card(s, now);
            }
        }
        if (s->mode == B24_MODE_BUZZER_4P && s->claiming_player >= 0 && !s->card_completed) {
            s->shot_deadline_ms = now + s->shot_remaining_ms;
        }
        if (s->advance_pending) {
            s->advance_deadline_ms = now + s->advance_remaining_ms;
        }
    }
}

static void complete_human_solve(B24GameSession *s, uint64_t now) {
    s->card_completed = true;
    s->card_solved_by_human = true;
    s->selected_tile_id = -1;
    s->has_selected_op = false;
    emit_telemetry_if_valid(s, true, now);

    if (s->mode == B24_MODE_BLITZ) {
        s->blitz_score++;
        s->blitz_attempted++;
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "24! Blitz Score: %d", s->blitz_score);
        if (s->daily_10_card && s->card_index + 1 >= s->card_count) {
            s->blitz_active = false;
            s->blitz_finished = true;
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Daily 10-Card Complete! Score: %d / %d", s->blitz_score, s->blitz_attempted);
            return;
        }
        s->advance_pending = true;
        s->advance_remaining_ms = B24_AUTO_ADVANCE_MS;
        s->advance_deadline_ms = now + B24_AUTO_ADVANCE_MS;
    } else if (s->mode == B24_MODE_VS_BOT) {
        s->human_score++;
        s->bot_phase = B24_BOT_PHASE_DONE;
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "You beat the bot! (%d - %d)", s->human_score, s->bot_score);
        s->advance_pending = true;
        s->advance_remaining_ms = B24_AUTO_ADVANCE_MS;
        s->advance_deadline_ms = now + B24_AUTO_ADVANCE_MS;
    } else if (s->mode == B24_MODE_BUZZER_4P && s->claiming_player >= 0) {
        int32_t seat = s->claiming_player;
        s->player_scores[seat]++;
        s->claiming_player = -1;
        s->shot_remaining_ms = 0;
        if (s->player_scores[seat] >= s->target_score) {
            s->match_over = true;
            s->match_winner = seat;
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Player %d wins the match (%d pts)!", seat + 1, s->player_scores[seat]);
            return;
        }
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "Player %d scores! (%d/%d)", seat + 1, s->player_scores[seat], s->target_score);
        s->advance_pending = true;
        s->advance_remaining_ms = B24_AUTO_ADVANCE_MS;
        s->advance_deadline_ms = now + B24_AUTO_ADVANCE_MS;
    } else {
        snprintf(s->status_msg, sizeof(s->status_msg), "Solved = 24! Click Next or press Enter");
    }
}

static void lockout_buzzer_seat(B24GameSession *s, int32_t seat, uint64_t now, bool timed_out) {
    s->player_locked_out[seat] = true;
    s->claiming_player = -1;
    s->shot_remaining_ms = 0;
    s->shot_deadline_ms = 0;
    b24_reducer_reset(&s->reducer);
    s->selected_tile_id = -1;
    s->has_selected_op = false;

    bool any_open = false;
    for (int32_t i = 0; i < s->player_count; i++) {
        if (!s->player_locked_out[i]) {
            any_open = true;
            break;
        }
    }
    if (!any_open) {
        s->card_all_forfeited = true;
        s->card_completed = true;
        emit_telemetry_if_valid(s, false, now);
        if (timed_out) {
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "P%d timed out — all players locked out!", seat + 1);
        } else {
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Wrong! P%d locked out — all players locked out!", seat + 1);
        }
        s->advance_pending = true;
        s->advance_remaining_ms = B24_AUTO_ADVANCE_MS;
        s->advance_deadline_ms = now + B24_AUTO_ADVANCE_MS;
    } else if (timed_out) {
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "P%d timed out (15s)! Buzz in to steal!", seat + 1);
    } else {
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "Wrong! Solution exists — P%d locked out!", seat + 1);
    }
}

void b24_session_tick(B24GameSession *s) {
    if (!s || s->pause_mask != B24_PAUSE_NONE) return;
    uint64_t now = b24_session_now(s);

    if (check_blitz_expiry(s, now)) {
        return;
    }

    /* Post-solve auto-advance */
    if (s->advance_pending && now >= s->advance_deadline_ms) {
        s->advance_pending = false;
        s->advance_remaining_ms = 0;
        advance_to_next_card(s, now);
        return;
    }

    /* Buzzer 15s shot clock */
    if (s->mode == B24_MODE_BUZZER_4P && s->claiming_player >= 0 && !s->card_completed) {
        if (now >= s->shot_deadline_ms) {
            lockout_buzzer_seat(s, s->claiming_player, now, true);
            return;
        }
    }

    /* Bot lifecycle */
    if (s->mode == B24_MODE_VS_BOT && !s->card_completed && s->has_bot_decision &&
        s->bot_decision.will_solve) {
        if (s->bot_phase == B24_BOT_PHASE_WAITING_CLAIM && now >= s->bot_phase_deadline_ms) {
            b24_reducer_reset(&s->reducer);
            s->selected_tile_id = -1;
            s->has_selected_op = false;
            s->bot_phase = B24_BOT_PHASE_EXECUTING;
            s->bot_step_index = 0;
            uint64_t step_ms = (uint64_t)s->bot_decision.solve_duration_ms / 3ULL;
            if (step_ms < 1) step_ms = 1;
            s->bot_phase_remaining_ms = step_ms;
            s->bot_phase_deadline_ms = s->bot_phase_deadline_ms + step_ms;
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Bot (%s) claimed the card! Solving...", b24_skill_str(s->bot_skill));
        }

        while (s->bot_phase == B24_BOT_PHASE_EXECUTING && now >= s->bot_phase_deadline_ms) {
            if (s->bot_step_index < s->bot_decision.execution_step_count) {
                const B24ExecutionStep *st = &s->bot_decision.execution_steps[s->bot_step_index];
                b24_reducer_step(&s->reducer, st->left_tile_id, st->op, st->right_tile_id);
                s->bot_step_index++;
            }
            if (s->bot_step_index >= s->bot_decision.execution_step_count) {
                s->card_completed = true;
                s->card_solved_by_bot = true;
                s->bot_score++;
                s->bot_phase = B24_BOT_PHASE_DONE;
                emit_telemetry_if_valid(s, false, now);
                snprintf(s->status_msg, sizeof(s->status_msg),
                         "Bot solved it! (%d - %d)", s->human_score, s->bot_score);
                s->advance_pending = true;
                s->advance_remaining_ms = B24_AUTO_ADVANCE_MS;
                s->advance_deadline_ms = now + B24_AUTO_ADVANCE_MS;
                break;
            }
            uint64_t total_ms = (uint64_t)s->bot_decision.solve_duration_ms;
            uint64_t third = total_ms / 3ULL;
            uint64_t next_ms = (s->bot_step_index == 2) ? (total_ms - 2ULL * third) : third;
            if (next_ms < 1) next_ms = 1;
            s->bot_phase_remaining_ms = next_ms;
            s->bot_phase_deadline_ms += next_ms;
        }
    }
}

static bool can_human_mutate_tiles(const B24GameSession *s) {
    if (!s || s->pause_mask != B24_PAUSE_NONE || s->card_completed || !s->has_reducer) return false;
    if (s->mode == B24_MODE_BLITZ && s->blitz_finished) return false;
    if (s->mode == B24_MODE_VS_BOT && s->bot_phase == B24_BOT_PHASE_EXECUTING) return false;
    if (s->mode == B24_MODE_BUZZER_4P && (s->match_over || s->claiming_player < 0)) return false;
    return true;
}

bool b24_session_click_tile(B24GameSession *s, int32_t tile_id) {
    if (!s) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (!can_human_mutate_tiles(s)) return false;

    bool found = false;
    for (size_t i = 0; i < s->reducer.tile_count; i++) {
        if (s->reducer.tiles[i].id == tile_id) {
            found = true;
            break;
        }
    }
    if (!found) return false;

    if (s->selected_tile_id == tile_id) {
        s->selected_tile_id = -1;
        return true;
    }

    if (s->selected_tile_id >= 0 && s->has_selected_op) {
        B24Error err = b24_reducer_step(&s->reducer, s->selected_tile_id, s->selected_op, tile_id);
        if (err != B24_OK) {
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Invalid step: %s", b24_error_code_str(err));
            s->selected_tile_id = -1;
            s->has_selected_op = false;
            return false;
        }
        s->has_selected_op = false;
        if (s->reducer.status == B24_STATUS_SOLVED) {
            complete_human_solve(s, now);
        } else if (s->reducer.status == B24_STATUS_DEAD_END) {
            s->selected_tile_id = -1;
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Dead end! Undo (Z) or Reset (R) to try another way.");
        } else {
            /* Select newly created tile for rapid chaining! */
            s->selected_tile_id = s->reducer.next_tile_id - 1;
            snprintf(s->status_msg, sizeof(s->status_msg),
                     "Pick an operation (+ - * /) or another tile.");
        }
        return true;
    }

    s->selected_tile_id = tile_id;
    return true;
}

bool b24_session_select_op(B24GameSession *s, B24Op op) {
    if (!s) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (!can_human_mutate_tiles(s)) return false;
    if (s->selected_tile_id < 0) {
        snprintf(s->status_msg, sizeof(s->status_msg), "Select a tile first.");
        return false;
    }
    s->selected_op = op;
    s->has_selected_op = true;
    return true;
}

bool b24_session_undo(B24GameSession *s) {
    if (!s) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (!can_human_mutate_tiles(s)) return false;
    s->selected_tile_id = -1;
    s->has_selected_op = false;
    return b24_reducer_undo(&s->reducer) == B24_OK;
}

bool b24_session_reset_hand(B24GameSession *s) {
    if (!s) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (!can_human_mutate_tiles(s)) return false;
    s->selected_tile_id = -1;
    s->has_selected_op = false;
    if (b24_reducer_reset(&s->reducer) != B24_OK) return false;
    s->generation_id++;
    return true;
}

bool b24_session_skip_hand(B24GameSession *s) {
    if (!s || s->pause_mask != B24_PAUSE_NONE) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (s->mode == B24_MODE_BLITZ && s->blitz_finished) return false;
    if (s->mode == B24_MODE_BUZZER_4P && s->match_over) return false;

    if (!s->card_completed) {
        if (s->mode == B24_MODE_BLITZ) {
            s->blitz_attempted++;
        }
        emit_telemetry_if_valid(s, false, now);
    }
    /* Anchored Blitz deadline: NEVER rebuild or extend blitz_deadline_ms! */
    return advance_to_next_card(s, now);
}

bool b24_session_next_card(B24GameSession *s) {
    if (!s || s->pause_mask != B24_PAUSE_NONE || !s->card_completed) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (s->mode == B24_MODE_BLITZ && s->blitz_finished) return false;
    if (s->mode == B24_MODE_BUZZER_4P && s->match_over) return false;
    return advance_to_next_card(s, now);
}

bool b24_session_reveal_next_hint(B24GameSession *s) {
    if (!s || s->pause_mask != B24_PAUSE_NONE) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (s->mode == B24_MODE_BUZZER_4P) return false; /* No hints in competitive buzzer */
    const B24ActiveCard *card = b24_session_current_card(s);
    if (!card || s->hints_revealed >= 3) return false;

    int32_t next_tier = s->hints_revealed + 1;
    B24Hint h;
    if (b24_get_hint(&card->analysis, next_tier, &h) != B24_OK) return false;
    s->hints[next_tier - 1] = h;
    s->hint_valid[next_tier - 1] = true;
    s->hints_revealed = next_tier;
    snprintf(s->status_msg, sizeof(s->status_msg), "Hint %d: %s", next_tier, h.message);
    return true;
}

bool b24_session_claim_no_solution(B24GameSession *s) {
    if (!s) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) return false;
    if (!can_human_mutate_tiles(s)) return false;
    const B24ActiveCard *card = b24_session_current_card(s);
    if (!card) return false;

    if (!card->analysis.solvable) {
        complete_human_solve(s, now);
        snprintf(s->status_msg, sizeof(s->status_msg), "Correct! No solution exists.");
        return true;
    }

    if (s->mode == B24_MODE_BUZZER_4P && s->claiming_player >= 0) {
        lockout_buzzer_seat(s, s->claiming_player, now, false);
    } else {
        snprintf(s->status_msg, sizeof(s->status_msg), "Keep looking — a solution exists!");
    }
    return false;
}

bool b24_session_submit_expression(B24GameSession *s, const char *expr, B24Error *out_err) {
    if (!s || !expr) return false;
    uint64_t now = b24_session_now(s);
    if (check_blitz_expiry(s, now)) {
        if (out_err) *out_err = B24_ERR_TERMINAL_STATE;
        return false;
    }
    if (!can_human_mutate_tiles(s)) {
        if (out_err) *out_err = B24_ERR_TERMINAL_STATE;
        return false;
    }
    const B24ActiveCard *card = b24_session_current_card(s);
    if (!card) return false;

    B24VerifyResult res;
    B24Error err = b24_verify_expression(card->hand, expr, strlen(expr), &res);
    if (err != B24_OK) {
        if (out_err) *out_err = err;
        snprintf(s->status_msg, sizeof(s->status_msg),
                 "Expression error: %s", b24_error_code_str(err));
        return false;
    }
    bool ok24 = res.equals24;
    if (ok24) {
        b24_verify_result_free(&res);
        if (out_err) *out_err = B24_OK;
        complete_human_solve(s, now);
        return true;
    }
    char disp[64];
    b24_rational_format_display(res.value, disp, sizeof(disp));
    b24_verify_result_free(&res);
    if (out_err) *out_err = B24_OK;
    snprintf(s->status_msg, sizeof(s->status_msg), "Evaluates to %s (not 24).", disp);
    return false;
}

bool b24_session_buzz_player(B24GameSession *s, int32_t seat) {
    if (!s || s->pause_mask != B24_PAUSE_NONE) return false;
    if (s->mode != B24_MODE_BUZZER_4P || s->match_over || s->card_completed) return false;
    if (s->claiming_player >= 0) return false;
    if (seat < 0 || seat >= s->player_count || s->player_locked_out[seat]) return false;

    uint64_t now = b24_session_now(s);
    s->claiming_player = seat;
    s->shot_remaining_ms = B24_BUZZER_SHOT_MS;
    s->shot_deadline_ms = now + B24_BUZZER_SHOT_MS;
    b24_reducer_reset(&s->reducer);
    s->selected_tile_id = -1;
    s->has_selected_op = false;
    snprintf(s->status_msg, sizeof(s->status_msg),
             "Player %d claimed! 15s to solve.", seat + 1);
    return true;
}

static char *gs_strdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

bool b24_session_on_async_bot_result(
    B24GameSession *s,
    uint64_t generation_id,
    const B24BotDecision *dec
) {
    if (!s || !dec) return false;
    if (generation_id != s->generation_id) {
        return false; /* Stale callback ignored after reset / new deal / mode switch */
    }
    if (s->mode != B24_MODE_VS_BOT || s->card_completed) {
        return false;
    }
    free_bot_state(s);
    uint64_t now = b24_session_now(s);
    s->has_bot_decision = true;
    s->bot_decision = *dec;
    /* Deep copy string fields if chosen solution is present */
    if (dec->has_chosen_solution) {
        s->bot_decision.chosen_solution.canonical_key =
            gs_strdup(dec->chosen_solution.canonical_key ? dec->chosen_solution.canonical_key : "");
        s->bot_decision.chosen_solution.expr =
            gs_strdup(dec->chosen_solution.expr ? dec->chosen_solution.expr : "");
    }
    if (dec->will_solve) {
        s->bot_phase = B24_BOT_PHASE_WAITING_CLAIM;
        s->bot_phase_remaining_ms = (uint64_t)dec->claim_time_ms;
        s->bot_phase_deadline_ms = now + s->bot_phase_remaining_ms;
    }
    return true;
}

uint64_t b24_session_blitz_remaining_ms(const B24GameSession *s) {
    if (!s || s->mode != B24_MODE_BLITZ) return 0;
    if (s->blitz_finished) return 0;
    if (!s->blitz_active) return B24_BLITZ_DURATION_MS;
    if (s->pause_mask != B24_PAUSE_NONE) return s->blitz_remaining_ms;
    uint64_t now = b24_session_now(s);
    return (s->blitz_deadline_ms > now) ? (s->blitz_deadline_ms - now) : 0;
}

uint64_t b24_session_shot_remaining_ms(const B24GameSession *s) {
    if (!s || s->mode != B24_MODE_BUZZER_4P || s->claiming_player < 0 || s->card_completed) {
        return 0;
    }
    if (s->pause_mask != B24_PAUSE_NONE) return s->shot_remaining_ms;
    uint64_t now = b24_session_now(s);
    return (s->shot_deadline_ms > now) ? (s->shot_deadline_ms - now) : 0;
}

uint64_t b24_session_bot_remaining_ms(const B24GameSession *s) {
    if (!s || s->mode != B24_MODE_VS_BOT || s->card_completed) return 0;
    if (s->bot_phase != B24_BOT_PHASE_WAITING_CLAIM && s->bot_phase != B24_BOT_PHASE_EXECUTING) {
        return 0;
    }
    if (s->pause_mask != B24_PAUSE_NONE) return s->bot_phase_remaining_ms;
    uint64_t now = b24_session_now(s);
    return (s->bot_phase_deadline_ms > now) ? (s->bot_phase_deadline_ms - now) : 0;
}
