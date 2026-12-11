#include "b24_game_session.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint64_t now;
} FakeClock;

static uint64_t fake_now_ms(void *ctx) {
    return ((const FakeClock *)ctx)->now;
}

static void test_blitz_anchored_and_exact_tie(void) {
    FakeClock clk = {1000};
    B24GameSession s;
    assert(b24_session_init(&s, fake_now_ms, &clk, 42));
    assert(b24_session_start(&s, B24_MODE_BLITZ, B24_DECK_CLASSIC_1_9, 0, true, false, B24_SKILL_MEDIUM, 4, 42));

    uint64_t initial_deadline = s.blitz_deadline_ms;
    assert(initial_deadline == 1000 + B24_BLITZ_DURATION_MS);

    /* 10 rapid skips over 50 seconds -> deadline MUST stay anchored! */
    for (int i = 0; i < 10; i++) {
        clk.now += 5000;
        assert(b24_session_skip_hand(&s));
        assert(s.blitz_deadline_ms == initial_deadline);
        assert(!s.blitz_finished);
    }
    assert(s.blitz_attempted == 10);
    assert(b24_session_blitz_remaining_ms(&s) == B24_BLITZ_DURATION_MS - 50000);

    /* Advance to 1ms before deadline: still active */
    clk.now = initial_deadline - 1;
    b24_session_tick(&s);
    assert(!s.blitz_finished && s.blitz_active);
    assert(b24_session_blitz_remaining_ms(&s) == 1);

    /* Advance to exact tie (now == deadline): input MUST see expiration BEFORE mutating state */
    clk.now = initial_deadline;
    assert(!b24_session_skip_hand(&s));
    assert(s.blitz_finished && !s.blitz_active);
    assert(s.blitz_attempted == 10);
    assert(b24_session_blitz_remaining_ms(&s) == 0);

    b24_session_free(&s);
}

static void test_overlapping_pause_bitmask(void) {
    FakeClock clk = {10000};
    B24GameSession s;
    assert(b24_session_init(&s, fake_now_ms, &clk, 77));
    assert(b24_session_start(&s, B24_MODE_BLITZ, B24_DECK_CLASSIC_1_9, 0, true, false, B24_SKILL_MEDIUM, 4, 77));

    clk.now += 20000; /* 160,000 ms remaining */
    assert(b24_session_blitz_remaining_ms(&s) == 160000);

    b24_session_pause(&s, B24_PAUSE_MENU);
    b24_session_pause(&s, B24_PAUSE_MODAL);
    b24_session_pause(&s, B24_PAUSE_FOCUS_LOST);
    b24_session_pause(&s, B24_PAUSE_MODE_SWITCH);
    assert(b24_session_is_paused(&s));

    /* Advance clock by 500 seconds while paused */
    clk.now += 500000;
    b24_session_tick(&s);
    assert(!s.blitz_finished);
    assert(b24_session_blitz_remaining_ms(&s) == 160000);

    /* Close menu, modal, and mode_switch — focus_lost still active -> stays paused! */
    b24_session_resume(&s, B24_PAUSE_MENU);
    b24_session_resume(&s, B24_PAUSE_MODAL);
    b24_session_resume(&s, B24_PAUSE_MODE_SWITCH);
    assert(b24_session_is_paused(&s));
    clk.now += 500000;
    b24_session_tick(&s);
    assert(!s.blitz_finished);
    assert(b24_session_blitz_remaining_ms(&s) == 160000);

    /* Clear final pause reason -> re-anchors deadline to clk.now + 160000 */
    b24_session_resume(&s, B24_PAUSE_FOCUS_LOST);
    assert(!b24_session_is_paused(&s));
    assert(s.blitz_deadline_ms == clk.now + 160000);

    clk.now += 159999;
    b24_session_tick(&s);
    assert(!s.blitz_finished);
    clk.now += 1;
    b24_session_tick(&s);
    assert(s.blitz_finished);

    b24_session_free(&s);
}

static void test_buzzer_15s_exact_tie_and_lockout(void) {
    FakeClock clk = {5000};
    B24GameSession s;
    assert(b24_session_init(&s, fake_now_ms, &clk, 123));
    assert(b24_session_start(&s, B24_MODE_BUZZER_4P, B24_DECK_CLASSIC_1_9, 0, true, false, B24_SKILL_MEDIUM, 4, 123));

    assert(b24_session_buzz_player(&s, 0));
    assert(s.claiming_player == 0);
    assert(s.shot_deadline_ms == 5000 + B24_BUZZER_SHOT_MS);

    /* Pause halfway at 7,000 ms */
    clk.now += 7000;
    b24_session_pause(&s, B24_PAUSE_MODAL);
    clk.now += 60000;
    b24_session_tick(&s);
    assert(s.claiming_player == 0);
    assert(b24_session_shot_remaining_ms(&s) == 8000);

    b24_session_resume(&s, B24_PAUSE_MODAL);
    clk.now += 7999;
    b24_session_tick(&s);
    assert(s.claiming_player == 0);
    assert(!s.player_locked_out[0]);

    /* Exact tie (now == shot_deadline_ms) forfeits seat 0 */
    clk.now += 1;
    b24_session_tick(&s);
    assert(s.claiming_player == -1);
    assert(s.player_locked_out[0]);
    assert(!s.card_completed);

    /* Seat 0 cannot re-buzz; seat 1 can buzz and solve */
    assert(!b24_session_buzz_player(&s, 0));
    assert(b24_session_buzz_player(&s, 1));
    assert(s.claiming_player == 1);

    const B24ActiveCard *card = b24_session_current_card(&s);
    assert(card != NULL && card->analysis.has_preferred_solution);
    B24Error err = B24_OK;
    assert(b24_session_submit_expression(&s, card->analysis.preferred_solution.expr, &err));
    assert(s.player_scores[1] == 1);
    assert(s.card_completed);
    assert(s.advance_pending);

    b24_session_free(&s);
}

static void test_bot_pause_resume_and_stale_callback(void) {
    FakeClock clk = {1000};
    B24GameSession s;
    assert(b24_session_init(&s, fake_now_ms, &clk, 999));
    assert(b24_session_start(&s, B24_MODE_VS_BOT, B24_DECK_CLASSIC_1_9, 1, true, false, B24_SKILL_MASTER, 4, 999));

    /* Find a card where Master bot will solve (Master solve chance on 1-dot is 100%) */
    assert(s.has_bot_decision && s.bot_decision.will_solve);
    assert(s.bot_phase == B24_BOT_PHASE_WAITING_CLAIM);
    uint64_t claim_ms = (uint64_t)s.bot_decision.claim_time_ms;

    /* 1. Pause/resume during WAITING_CLAIM */
    clk.now += claim_ms / 2;
    b24_session_pause(&s, B24_PAUSE_FOCUS_LOST);
    uint64_t rem_claim = b24_session_bot_remaining_ms(&s);
    clk.now += 50000;
    b24_session_tick(&s);
    assert(s.bot_phase == B24_BOT_PHASE_WAITING_CLAIM);
    b24_session_resume(&s, B24_PAUSE_FOCUS_LOST);
    clk.now += rem_claim;
    b24_session_tick(&s);
    assert(s.bot_phase == B24_BOT_PHASE_EXECUTING);

    /* 2. Pause/resume during EXECUTING */
    uint64_t rem_step0 = b24_session_bot_remaining_ms(&s);
    b24_session_pause(&s, B24_PAUSE_MENU);
    clk.now += 50000;
    b24_session_tick(&s);
    assert(s.bot_step_index == 0);
    b24_session_resume(&s, B24_PAUSE_MENU);
    clk.now += rem_step0;
    b24_session_tick(&s);
    assert(s.bot_step_index >= 1);

    /* Advance until bot finishes all 3 steps */
    clk.now += (uint64_t)s.bot_decision.solve_duration_ms + 100;
    b24_session_tick(&s);
    assert(s.card_completed && s.card_solved_by_bot);
    assert(s.bot_score == 1 && s.advance_pending);

    /* 3. Pause/resume during POST_SOLVE_ADVANCE (1500ms) */
    uint64_t old_idx = s.card_index;
    uint64_t old_gen = s.generation_id;
    clk.now += 700;
    b24_session_pause(&s, B24_PAUSE_MODAL);
    clk.now += 10000;
    b24_session_tick(&s);
    assert(s.card_index == old_idx);
    b24_session_resume(&s, B24_PAUSE_MODAL);
    clk.now += 799;
    b24_session_tick(&s);
    assert(s.card_index == old_idx);
    clk.now += 1;
    b24_session_tick(&s);
    assert(s.card_index == old_idx + 1);

    /* 4. Stale async bot callback ignored after mode switch / new deal */
    B24BotDecision stale_dec;
    memset(&stale_dec, 0, sizeof(stale_dec));
    stale_dec.will_solve = true;
    stale_dec.claim_time_ms = 500;
    stale_dec.solve_duration_ms = 500;

    assert(b24_session_start(&s, B24_MODE_VS_BOT, B24_DECK_CLASSIC_1_9, 1, true, false, B24_SKILL_MASTER, 4, 1001));
    assert(s.generation_id > old_gen);
    assert(!b24_session_on_async_bot_result(&s, old_gen, &stale_dec));

    /* 5. B3: Skipping from card 0 to card 1 bumps generation_id and rejects old_gen without touching card 1 bot state */
    assert(s.card_index == 0);
    uint64_t card0_gen = s.generation_id;
    clk.now += 100;
    assert(b24_session_skip_hand(&s));
    assert(s.card_index == 1);
    assert(s.generation_id > card0_gen);
    B24BotPhase card1_phase = s.bot_phase;
    uint64_t card1_deadline = s.bot_phase_deadline_ms;
    int32_t card1_claim_ms = s.bot_decision.claim_time_ms;
    assert(!b24_session_on_async_bot_result(&s, card0_gen, &stale_dec));
    assert(s.bot_phase == card1_phase);
    assert(s.bot_phase_deadline_ms == card1_deadline);
    assert(s.bot_decision.claim_time_ms == card1_claim_ms);

    /* 6. B3: reset_hand bumps generation_id and rejects old_gen */
    uint64_t pre_reset_gen = s.generation_id;
    assert(b24_session_reset_hand(&s));
    assert(s.generation_id > pre_reset_gen);
    assert(!b24_session_on_async_bot_result(&s, pre_reset_gen, &stale_dec));

    b24_session_free(&s);
}

static void test_buzzer_all_forfeited_via_wrong_no_solution(void) {
    FakeClock clk = {2000};
    B24GameSession s;
    assert(b24_session_init(&s, fake_now_ms, &clk, 42));
    assert(b24_session_start(&s, B24_MODE_BUZZER_4P, B24_DECK_CLASSIC_1_9, 1, true, false, B24_SKILL_MEDIUM, 3, 42));

    assert(s.card_index == 0);
    for (int32_t seat = 0; seat < 3; seat++) {
        assert(b24_session_buzz_player(&s, seat));
        assert(!b24_session_claim_no_solution(&s));
        assert(s.player_locked_out[seat]);
        assert(s.claiming_player == -1);
        if (seat < 2) {
            assert(!s.card_completed && !s.card_all_forfeited && !s.advance_pending);
        }
    }
    assert(s.card_all_forfeited && s.card_completed && s.advance_pending);
    clk.now += B24_AUTO_ADVANCE_MS;
    b24_session_tick(&s);
    assert(s.card_index == 1);
    assert(!s.card_completed && !s.card_all_forfeited);

    b24_session_free(&s);
}

static void test_unsolvable_no_bogus_telemetry(void) {
    FakeClock clk = {1000};
    B24GameSession s;
    assert(b24_session_init(&s, fake_now_ms, &clk, 42));
    assert(b24_session_start(&s, B24_MODE_SOLO, B24_DECK_PLAYING_AK, 0, false, false, B24_SKILL_MEDIUM, 4, 42));

    /* Find an unsolvable hand in seed=42 A-K deck */
    bool found_unsolv = false;
    for (int i = 0; i < 13; i++) {
        const B24ActiveCard *c = b24_session_current_card(&s);
        if (c && !c->analysis.solvable) {
            found_unsolv = true;
            assert(!c->analysis.has_difficulty_dots);
            clk.now += 100;
            assert(b24_session_claim_no_solution(&s));
            B24SolveRecord rec;
            assert(!b24_session_take_telemetry(&s, &rec));
            break;
        }
        clk.now += 100;
        b24_session_skip_hand(&s);
        B24SolveRecord dummy;
        (void)b24_session_take_telemetry(&s, &dummy);
    }
    assert(found_unsolv);
    b24_session_free(&s);
}

static void test_solo_next_card_after_solve(void) {
    FakeClock clk = {1000};
    B24GameSession s;
    assert(b24_session_init(&s, fake_now_ms, &clk, 42));
    assert(b24_session_start(&s, B24_MODE_SOLO, B24_DECK_CLASSIC_1_9, 0, true, false, B24_SKILL_MEDIUM, 4, 42));

    /* Cannot call next_card before current card is completed */
    assert(!s.card_completed);
    assert(!b24_session_next_card(&s));
    assert(s.card_index == 0);

    /* Solve card 0 using its canonical solution */
    const B24ActiveCard *c0 = b24_session_current_card(&s);
    assert(c0 && c0->analysis.solvable && c0->analysis.distinct_solution_count > 0);
    clk.now += 2500;
    B24Error verr = B24_OK;
    assert(b24_session_submit_expression(&s, c0->analysis.solutions[0].expr, &verr));
    assert(s.card_completed && s.card_solved_by_human);
    B24SolveRecord rec;
    assert(b24_session_take_telemetry(&s, &rec));
    assert(rec.solved == true);

    /* Advancing via next_card moves to card 1 without emitting a skip failure */
    clk.now += 500;
    assert(b24_session_next_card(&s));
    assert(s.card_index == 1);
    assert(!s.card_completed);
    assert(!b24_session_take_telemetry(&s, &rec));

    b24_session_free(&s);
}

int main(void) {
    test_blitz_anchored_and_exact_tie();
    test_overlapping_pause_bitmask();
    test_buzzer_15s_exact_tie_and_lockout();
    test_buzzer_all_forfeited_via_wrong_no_solution();
    test_bot_pause_resume_and_stale_callback();
    test_unsolvable_no_bogus_telemetry();
    test_solo_next_card_after_solve();
    printf("test_linux_session PASS (anchored Blitz, exact ties, pause bitmask, bot phases, stale gen guard, solo next card)\n");
    return 0;
}
