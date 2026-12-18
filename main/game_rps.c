#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_RPS";

#define RPS_MIN_TIMEOUT_SEC 5U

static uint32_t rps_calc_timeout(uint32_t level)
{
    uint32_t base = CONFIG_GAME_RPS_TIMEOUT_SEC;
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
    default:
        return RPS_NONE;
    }
}

static void rps_start_round(uint32_t level, uint32_t score)
{
    xQueueReset(g_rps_comp_queue);
    if (app_drain_event_queues()) {
        user_input_msg_t exit_msg = {
            .notify_id = BTN_NOTIFY_MENU_EXIT,
            .action = BTN_ACT_EXIT_MENU,
        };
        (void)xQueueSend(g_user_choice_queue, &exit_msg, 0);
        return;
    }

    /* Reset counting semaphore to exact capacity (10) so each round generates 10 symbols */
    while (xSemaphoreTake(g_symbol_gen_sem, 0) == pdTRUE) {
    }
    for (int i = 0; i < GAME_SEQ_LEN; i++) {
        xSemaphoreGive(g_symbol_gen_sem);
    }

    uint32_t timeout_sec = rps_calc_timeout(level);
    int generated = 0;

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    rps_game_t *g = &g_app.rps;
    g->state = RPS_STATE_PLAYING;
    g->lose_reason = RPS_LOSE_NONE;
    g->level = level;
    g->score = score;
    g->turn_idx = 0;
    g->win_count = 0;
    g->lose_count = 0;
    g->draw_count = 0;
    g->turn_timeout_sec = timeout_sec;
    g->last_user_choice = RPS_NONE;

    while (xSemaphoreTake(g_symbol_gen_sem, 0) == pdTRUE && generated < GAME_SEQ_LEN) {
        rps_choice_t comp = (rps_choice_t)(esp_random() % 3U);
        g->comp_seq[generated] = comp;
        g->user_seq[generated] = RPS_NONE;
        g->outcomes[generated] = RPS_OUTCOME_PENDING;
        xQueueSend(g_rps_comp_queue, &comp, 0);
        generated++;
    }
    xSemaphoreGive(g_game_mutex);

    ESP_LOGI(TAG, "Level %lu started (%d hidden symbols, %lus/turn one-shot)",
             (unsigned long)level, generated, (unsigned long)timeout_sec);

    xTimerStop(g_phase_timer, 0);
    xTimerChangePeriod(g_input_timeout_timer, pdMS_TO_TICKS(timeout_sec * 1000U), 0);
    app_request_lcd_update();
}

void game_rps_enter(void)
{
    xTimerStop(g_input_timeout_timer, 0);
    xTimerStop(g_phase_timer, 0);
    xQueueReset(g_rps_comp_queue);
    (void)app_drain_event_queues();

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    memset(&g_app.rps, 0, sizeof(g_app.rps));
    g_app.rps.state = RPS_STATE_START;
    g_app.rps.level = 1;
    g_app.rps.turn_timeout_sec = CONFIG_GAME_RPS_TIMEOUT_SEC;
    g_app.rps.last_user_choice = RPS_NONE;
    xSemaphoreGive(g_game_mutex);

    app_request_lcd_update();
}

void game_rps_handle_input(const user_input_msg_t *msg)
{
    rps_choice_t user_choice = action_to_rps(msg->action);
    if (user_choice == RPS_NONE) {
        return;
    }

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    rps_state_t cur_state = g_app.rps.state;
    uint32_t cur_level = g_app.rps.level;
    uint32_t cur_score = g_app.rps.score;
    xSemaphoreGive(g_game_mutex);

    if (cur_state == RPS_STATE_START) {
        rps_start_round(1U, 0U);
        return;
    }
    if (cur_state == RPS_STATE_LOSE) {
        rps_start_round(cur_level, cur_score);
        return;
    }
    if (cur_state != RPS_STATE_PLAYING) {
        return;
    }

    rps_choice_t comp_choice = RPS_NONE;
    if (xQueueReceive(g_rps_comp_queue, &comp_choice, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Computer queue empty unexpectedly");
        return;
    }

    rps_outcome_t outcome = game_symbols_rps_evaluate(user_choice, comp_choice);
    bool round_finished = false;
    bool round_won = false;
    uint8_t idx = 0;
    uint8_t w = 0, l = 0, d = 0;

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    rps_game_t *g = &g_app.rps;
    if (g->state == RPS_STATE_PLAYING && g->turn_idx < GAME_SEQ_LEN) {
        idx = g->turn_idx;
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
        w = g->win_count;
        l = g->lose_count;
        d = g->draw_count;

        if (g->turn_idx >= GAME_SEQ_LEN) {
            round_finished = true;
            round_won = (g->win_count >= g->lose_count);
            if (round_won) {
                g->state = RPS_STATE_ROUND_WIN;
            } else {
                g->state = RPS_STATE_LOSE;
                g->lose_reason = RPS_LOSE_SCORE;
            }
        }
    }
    xSemaphoreGive(g_game_mutex);

    ESP_LOGI(TAG, "Turn %u/%d: User=%s(0x%04lX) vs Comp=%s -> %s (W:%u L:%u D:%u)",
             idx + 1, GAME_SEQ_LEN,
             game_symbols_rps_name(user_choice), (unsigned long)msg->notify_id,
             game_symbols_rps_name(comp_choice),
             (outcome == RPS_OUTCOME_WIN) ? "WIN" :
             (outcome == RPS_OUTCOME_LOSE) ? "LOSE" : "DRAW",
             w, l, d);

    if (round_finished) {
        xTimerStop(g_input_timeout_timer, 0);
        if (round_won) {
            xTimerChangePeriod(g_phase_timer, pdMS_TO_TICKS(1500), 0);
        }
    } else {
        xTimerReset(g_input_timeout_timer, 0);
    }

    app_request_lcd_update();
}

void game_rps_handle_timer(timer_evt_type_t evt)
{
    if (evt == TIMER_EVT_INPUT_TIMEOUT) {
        bool timed_out = false;
        uint32_t lost_lv = 0;

        xSemaphoreTake(g_game_mutex, portMAX_DELAY);
        rps_game_t *g = &g_app.rps;
        if (g->state == RPS_STATE_PLAYING) {
            g->state = RPS_STATE_LOSE;
            g->lose_reason = RPS_LOSE_TIMEOUT;
            lost_lv = g->level;
            timed_out = true;
        }
        xSemaphoreGive(g_game_mutex);

        if (timed_out) {
            ESP_LOGW(TAG, "Timeout on Level %lu!", (unsigned long)lost_lv);
            app_request_lcd_update();
        }
    } else if (evt == TIMER_EVT_PHASE_DONE) {
        uint32_t next_lv = 1;
        uint32_t cur_sc = 0;
        bool advance = false;

        xSemaphoreTake(g_game_mutex, portMAX_DELAY);
        if (g_app.rps.state == RPS_STATE_ROUND_WIN) {
            next_lv = g_app.rps.level + 1U;
            cur_sc = g_app.rps.score;
            advance = true;
        }
        xSemaphoreGive(g_game_mutex);

        if (advance) {
            rps_start_round(next_lv, cur_sc);
        }
    }
}

void game_rps_render(const rps_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[32];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case RPS_STATE_START:
        memcpy(row0, "ROCK PAPER SCIS.", LCD_COLS);
        memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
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
            row1[snap->turn_idx + 2U] = game_symbols_rps_to_char(snap->last_user_choice);
        }

        row0[12] = RPS_SYM_LEVEL;
        row0[13] = SYM_EMPTY;
        snprintf(tmp, sizeof(tmp), "%02u", (unsigned)(snap->level % 100U));
        row0[14] = (uint8_t)tmp[0];
        row0[15] = (uint8_t)tmp[1];

        row1[12] = SYM_SCORE_ICON;
        row1[13] = SYM_EMPTY;
        snprintf(tmp, sizeof(tmp), "%02u", (unsigned)(snap->score % 100U));
        row1[14] = (uint8_t)tmp[0];
        row1[15] = (uint8_t)tmp[1];
        break;

    case RPS_STATE_ROUND_WIN:
        snprintf(tmp, sizeof(tmp), "LEVEL %02u CLEAR! ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        snprintf(tmp, sizeof(tmp), "W:%2u L:%2u  $:%02u ",
                 (unsigned)(snap->win_count % 100U),
                 (unsigned)(snap->lose_count % 100U),
                 (unsigned)(snap->score % 100U));
        memcpy(row1, tmp, LCD_COLS);
        break;

    case RPS_STATE_LOSE:
        if (snap->lose_reason == RPS_LOSE_TIMEOUT) {
            memcpy(row0, "   TIME OUT!    ", LCD_COLS);
        } else {
            snprintf(tmp, sizeof(tmp), "LOSE! W:%2u L:%2u ",
                     (unsigned)(snap->win_count % 100U),
                     (unsigned)(snap->lose_count % 100U));
            memcpy(row0, tmp, LCD_COLS);
        }
        memcpy(row1, "ANY KEY -> RETRY", LCD_COLS);
        break;
    }
}
