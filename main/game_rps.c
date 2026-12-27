#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

static const char *TAG = "GAME_RPS";

#define RPS_MIN_TIMEOUT_SEC  5U
#define RPS_REWARD_PER_LEVEL 10U

static uint32_t rps_calc_timeout(uint32_t level)
{
    uint32_t base = CONFIG_GAME_RPS_TIMEOUT_SEC;
    game_difficulty_t diff = app_get_difficulty();
    if (diff == GAME_DIFF_EASY) {
        base += 3U;
    } else if (diff == GAME_DIFF_HARD && base > 2U) {
        base -= 2U;
    }
    uint32_t dec = (level > 1U) ? (level - 1U) : 0U;
    if (base <= dec + RPS_MIN_TIMEOUT_SEC) {
        return RPS_MIN_TIMEOUT_SEC;
    }
    return base - dec;
}

static rps_choice_t action_to_rps(btn_action_t act)
{
    switch (act) {
    case BTN_ACT_0:
        return RPS_SCISSORS;
    case BTN_ACT_1:
        return RPS_ROCK;
    case BTN_ACT_2:
        return RPS_PAPER;
    case BTN_ACT_PAUSE:
    case BTN_ACT_EXIT_MENU:
    case BTN_ACT_INVALID:
    default:
        return RPS_NONE;
    }
}

static void rps_start_round(uint32_t level, uint32_t score, uint32_t money)
{
    uint32_t timeout_sec = rps_calc_timeout(level);
    rps_game_t *g = &g_app.game.rps;

    g->state = RPS_STATE_PLAYING;
    g->lose_reason = RPS_LOSE_NONE;
    g->level = level;
    g->score = score;
    g->money = money;
    g->last_reward = 0U;
    g->turn_idx = 0U;
    g->win_count = 0U;
    g->lose_count = 0U;
    g->draw_count = 0U;
    g->turn_timeout_sec = timeout_sec;
    g->last_user_choice = RPS_NONE;

    for (int i = 0; i < (int)GAME_SEQ_LEN; i++) {
        g->comp_seq[i] = (rps_choice_t)(esp_random() % 3U);
        g->user_seq[i] = RPS_NONE;
        g->outcomes[i] = RPS_OUTCOME_PENDING;
    }

    ESP_LOGI(TAG, "Level %lu started (%lus/turn one-shot)",
             (unsigned long)level, (unsigned long)timeout_sec);

    app_mark_screen_enter();
    app_timer_stop_checked(g_phase_timer);
    app_timer_start_oneshot(g_input_timeout_timer, timeout_sec * 1000U, GAME_MODE_RPS);
}

static void rps_enter(void)
{
    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_stop_checked(g_phase_timer);

    memset(&g_app.game.rps, 0, sizeof(g_app.game.rps));
    g_app.game.rps.state = RPS_STATE_START;
    g_app.game.rps.level = 1U;
    g_app.game.rps.turn_timeout_sec = CONFIG_GAME_RPS_TIMEOUT_SEC;
    g_app.game.rps.last_user_choice = RPS_NONE;
    app_mark_screen_enter();
}

static void rps_stop(void)
{
    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_stop_checked(g_phase_timer);
}

static void rps_on_input(const user_input_msg_t *msg)
{
    rps_game_t *g = &g_app.game.rps;
    rps_choice_t user_choice = action_to_rps(msg->action);
    if (user_choice == RPS_NONE) {
        return;
    }

    if (g->state == RPS_STATE_START) {
        app_record_game_start();
        rps_start_round(1U, 0U, 0U);
        return;
    }
    if (g->state == RPS_STATE_LOSE) {
        app_record_game_start();
        rps_start_round(g->level, g->score, g->money);
        return;
    }
    if (g->state != RPS_STATE_PLAYING || g->turn_idx >= GAME_SEQ_LEN) {
        return;
    }

    uint8_t idx = g->turn_idx;
    rps_choice_t comp_choice = g->comp_seq[idx];
    rps_outcome_t outcome = (rps_outcome_t)logic_rps_evaluate(
        (uint8_t)user_choice, (uint8_t)comp_choice);

    g->user_seq[idx] = user_choice;
    g->outcomes[idx] = outcome;
    g->last_user_choice = user_choice;
    g->turn_idx++;

    if (outcome == RPS_OUTCOME_WIN) {
        g->win_count++;
        g->score++;
    } else if (outcome == RPS_OUTCOME_LOSE) {
        g->lose_count++;
    } else {
        g->draw_count++;
    }

    if (g->turn_idx >= GAME_SEQ_LEN) {
        app_timer_stop_checked(g_input_timeout_timer);
        if (logic_rps_is_round_won(g->win_count, g->lose_count)) {
            g->state = RPS_STATE_ROUND_WIN;
            g->last_reward = RPS_REWARD_PER_LEVEL;
            g->money += RPS_REWARD_PER_LEVEL;
            app_wallet_add(RPS_REWARD_PER_LEVEL);
            meta_quest_add(QUEST_RPS_WINS, 1U);
            app_record_score(0U, g->level, true);
            app_play_sfx(SFX_LEVEL_UP);
            app_timer_start_oneshot(g_phase_timer, 1500U, GAME_MODE_RPS);
        } else {
            g->state = RPS_STATE_LOSE;
            g->lose_reason = RPS_LOSE_SCORE;
            app_record_score(0U, g->level, false);
            app_arm_end_lockout();
            app_play_sfx(SFX_GAME_OVER);
        }
    } else {
        app_play_sfx((outcome == RPS_OUTCOME_WIN) ? SFX_HIT : SFX_CLICK);
        app_timer_start_oneshot(g_input_timeout_timer,
                                g->turn_timeout_sec * 1000U, GAME_MODE_RPS);
    }
}

static void rps_on_timer(timer_evt_type_t evt)
{
    rps_game_t *g = &g_app.game.rps;

    if (evt == TIMER_EVT_INPUT_TIMEOUT) {
        if (g->state == RPS_STATE_PLAYING) {
            g->state = RPS_STATE_LOSE;
            g->lose_reason = RPS_LOSE_TIMEOUT;
            app_record_score(0U, g->level, false);
            app_arm_end_lockout();
            app_play_sfx(SFX_GAME_OVER);
            ESP_LOGW(TAG, "Timeout on Level %lu!", (unsigned long)g->level);
        }
    } else if (evt == TIMER_EVT_PHASE_DONE) {
        if (g->state == RPS_STATE_ROUND_WIN) {
            rps_start_round(g->level + 1U, g->score, g->money);
        }
    }
}

static void rps_render(lcd_frame_t *frame)
{
    const rps_game_t *snap = &g_app.game.rps;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
    char tmp[32];

    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case RPS_STATE_START:
        memcpy(row0, "  OAN TU TI     ", LCD_COLS);
        if (g_app.save.high_scores[0] > 0U) {
            snprintf(tmp, sizeof(tmp), "BEST LV:%02lu  [GO]",
                     (unsigned long)(g_app.save.high_scores[0] % 100U));
            memcpy(row1, tmp, LCD_COLS);
        } else {
            memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
        }
        break;

    case RPS_STATE_PLAYING:
        for (uint8_t i = 0; i < GAME_SEQ_LEN; i++) {
            if (i < snap->turn_idx) {
                row0[i] = game_symbols_rps_to_char(snap->comp_seq[i]);
                row1[i] = (snap->outcomes[i] == RPS_OUTCOME_WIN)
                              ? game_symbols_rps_to_char(snap->user_seq[i])
                              : SYM_EMPTY;
            } else {
                row0[i] = SYM_HIDDEN;
            }
        }
        if (snap->turn_idx > 0U && snap->turn_idx < GAME_SEQ_LEN &&
            snap->last_user_choice != RPS_NONE) {
            row1[snap->turn_idx + 1U] = SYM_ARROW_RIGHT;
            row1[snap->turn_idx + 2U] =
                game_symbols_rps_to_char(snap->last_user_choice);
        }

        row0[12] = RPS_SYM_LEVEL;
        row0[13] = SYM_EMPTY;
        snprintf(tmp, sizeof(tmp), "%02u", (unsigned)(snap->level % 100U));
        row0[14] = (uint8_t)tmp[0];
        row0[15] = (uint8_t)tmp[1];

        logic_format_money_4cols(snap->money, &row1[12]);
        break;

    case RPS_STATE_ROUND_WIN:
        snprintf(tmp, sizeof(tmp), "LV%02u CLEAR! +$%2lu",
                 (unsigned)(snap->level % 100U),
                 (unsigned long)(snap->last_reward % 100U));
        memcpy(row0, tmp, LCD_COLS);
        snprintf(tmp, sizeof(tmp), "W:%2u L:%2u       ",
                 (unsigned)(snap->win_count % 100U),
                 (unsigned)(snap->lose_count % 100U));
        memcpy(row1, tmp, LCD_COLS);
        logic_format_money_4cols(snap->money, &row1[12]);
        break;

    case RPS_STATE_LOSE:
        if (snap->lose_reason == RPS_LOSE_TIMEOUT) {
            snprintf(tmp, sizeof(tmp), "TIME OUT!  LV%02u ",
                     (unsigned)(snap->level % 100U));
            memcpy(row0, tmp, LCD_COLS);
        } else {
            snprintf(tmp, sizeof(tmp), "LOSE! W:%2u L:%2u ",
                     (unsigned)(snap->win_count % 100U),
                     (unsigned)(snap->lose_count % 100U));
            memcpy(row0, tmp, LCD_COLS);
        }
        logic_format_earned_retry(snap->money, row1);
        break;
    }
}

const game_ops_t g_rps_ops = {
    .menu_title = "1.OAN TU TI",
    .pack = SYM_PACK_RPS,
    .enter = rps_enter,
    .stop = rps_stop,
    .on_input = rps_on_input,
    .on_timer = rps_on_timer,
    .render = rps_render,
};
