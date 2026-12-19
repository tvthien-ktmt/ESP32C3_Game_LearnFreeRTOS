#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_MEMORY";

#define MEM_MAX_LEVEL 10U
#define MEM_ALL_CLEAR_BONUS 25U

static uint32_t mem_reward_for_level(uint32_t level)
{
    return level * 5U;
}

/* Level 1-4 => 4s, Level 5-7 => 7s, Level 8-10 => 10s */
static uint32_t mem_timeout_for_level(uint32_t level)
{
    if (level <= 4U) {
        return 4U;
    }
    if (level <= 7U) {
        return 7U;
    }
    return 10U;
}

static uint8_t mem_seq_len_for_level(uint32_t level)
{
    uint32_t len = level + 2U;
    if (len > GAME_SEQ_LEN) {
        len = GAME_SEQ_LEN;
    }
    return (uint8_t)len;
}

static uint32_t mem_show_ms_for_level(uint8_t seq_len)
{
    return 1500U + ((uint32_t)seq_len * 350U);
}

static mem_symbol_t action_to_mem_sym(btn_action_t act)
{
    switch (act) {
    case BTN_ACT_0:
        return MEM_SYM_SQUARE;
    case BTN_ACT_1:
        return MEM_SYM_TRIANGLE;
    case BTN_ACT_2:
        return MEM_SYM_CROSS;
    default:
        return MEM_SYM_NONE;
    }
}

static void mem_start_round(uint32_t level, uint32_t score, uint32_t money)
{
    xQueueReset(g_mem_seq_queue);
    if (app_drain_event_queues()) {
        user_input_msg_t exit_msg = {
            .notify_id = BTN_NOTIFY_MENU_EXIT,
            .action = BTN_ACT_EXIT_MENU,
        };
        if (!app_post_user_input(&exit_msg, 0)) {
            ESP_LOGW(TAG, "Failed to requeue menu exit event");
        }
        return;
    }

    uint8_t seq_len = mem_seq_len_for_level(level);
    uint32_t timeout_sec = mem_timeout_for_level(level);
    uint32_t show_ms = mem_show_ms_for_level(seq_len);
    int generated = 0;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "mem_start_round mutex timeout");
        return;
    }
    mem_game_t *g = &g_app.mem;
    g->state = MEM_STATE_SHOW;
    g->lose_reason = MEM_LOSE_NONE;
    g->level = level;
    g->score = score;
    g->money = money;
    g->last_reward = 0U;
    g->seq_len = seq_len;
    g->input_idx = 0;
    g->last_user_sym = MEM_SYM_NONE;

    for (int i = 0; i < GAME_SEQ_LEN; i++) {
        mem_symbol_t sym = (mem_symbol_t)(esp_random() % 3U);
        g->seq[i] = sym;
        g->revealed[i] = false;
        if (i < seq_len) {
            if (xQueueSend(g_mem_seq_queue, &sym, 0) != pdPASS) {
                ESP_LOGW(TAG, "g_mem_seq_queue full at idx %d", i);
            }
        }
        generated++;
    }
    xSemaphoreGive(g_game_mutex);

    ESP_LOGI(TAG, "Level %lu started (generated=%d, active_len=%u, show=%lums, input_limit=%lus)",
             (unsigned long)level, generated, seq_len,
             (unsigned long)show_ms, (unsigned long)timeout_sec);

    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_start_oneshot(g_phase_timer, show_ms, GAME_MODE_MEMORY);
    app_request_lcd_update();
}

void game_memory_enter(void)
{
    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_stop_checked(g_phase_timer);
    xQueueReset(g_mem_seq_queue);
    (void)app_drain_event_queues();

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        memset(&g_app.mem, 0, sizeof(g_app.mem));
        g_app.mem.state = MEM_STATE_START;
        g_app.mem.level = 1;
        g_app.mem.last_user_sym = MEM_SYM_NONE;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_memory_enter mutex timeout");
    }

    app_request_lcd_update();
}

void game_memory_handle_input(const user_input_msg_t *msg)
{
    mem_symbol_t user_sym = action_to_mem_sym(msg->action);
    if (user_sym == MEM_SYM_NONE) {
        return;
    }

    mem_state_t cur_state = MEM_STATE_START;
    uint32_t cur_level = 1U;
    uint32_t cur_score = 0U;
    uint32_t cur_money = 0U;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        cur_state = g_app.mem.state;
        cur_level = g_app.mem.level;
        cur_score = g_app.mem.score;
        cur_money = g_app.mem.money;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_memory_handle_input state mutex timeout");
        return;
    }

    if (cur_state == MEM_STATE_START || cur_state == MEM_STATE_ALL_CLEAR) {
        mem_start_round(1U, 0U, 0U);
        return;
    }
    if (cur_state == MEM_STATE_LOSE) {
        mem_start_round(cur_level, cur_score, cur_money);
        return;
    }
    if (cur_state != MEM_STATE_INPUT) {
        return;
    }

    mem_symbol_t expected = MEM_SYM_NONE;
    if (xQueueReceive(g_mem_seq_queue, &expected, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Sequence queue empty unexpectedly");
        return;
    }

    bool matched = (user_sym == expected);
    bool round_won = false;
    uint8_t idx = 0;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        mem_game_t *g = &g_app.mem;
        if (g->state == MEM_STATE_INPUT && g->input_idx < g->seq_len) {
            idx = g->input_idx;
            g->last_user_sym = user_sym;
            if (matched) {
                g->revealed[idx] = true;
                g->input_idx++;
                g->score++;
                if (g->input_idx >= g->seq_len) {
                    round_won = true;
                    uint32_t reward = mem_reward_for_level(g->level);
                    if (g->level >= MEM_MAX_LEVEL) {
                        reward += MEM_ALL_CLEAR_BONUS;
                        g->state = MEM_STATE_ALL_CLEAR;
                    } else {
                        g->state = MEM_STATE_ROUND_WIN;
                    }
                    g->last_reward = reward;
                    g->money += reward;
                    app_wallet_add_locked(reward);
                }
            } else {
                g->state = MEM_STATE_LOSE;
                g->lose_reason = MEM_LOSE_WRONG;
            }
        }
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_memory_handle_input update mutex timeout");
        return;
    }

    ESP_LOGI(TAG, "Input[%u]: User=%s(0x%04lX) Expected=%s -> %s",
             idx,
             game_symbols_mem_name(user_sym), (unsigned long)msg->notify_id,
             game_symbols_mem_name(expected),
             matched ? "OK" : "WRONG");

    if (!matched) {
        app_play_sfx(SFX_GAME_OVER);
        app_timer_stop_checked(g_input_timeout_timer);
    } else if (round_won) {
        app_play_sfx((cur_level >= MEM_MAX_LEVEL) ? SFX_WIN : SFX_LEVEL_UP);
        app_timer_stop_checked(g_input_timeout_timer);
        if (cur_level < MEM_MAX_LEVEL) {
            app_timer_start_oneshot(g_phase_timer, 1500U, GAME_MODE_MEMORY);
        }
    } else {
        app_play_sfx(SFX_HIT);
    }

    app_request_lcd_update();
}

void game_memory_handle_timer(timer_evt_type_t evt)
{
    if (evt == TIMER_EVT_PHASE_DONE) {
        bool start_input = false;
        bool next_level = false;
        uint32_t lv = 1;
        uint32_t sc = 0;
        uint32_t mn = 0;
        uint32_t limit_sec = 4U;

        if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
            mem_game_t *g = &g_app.mem;
            if (g->state == MEM_STATE_SHOW) {
                g->state = MEM_STATE_INPUT;
                limit_sec = mem_timeout_for_level(g->level);
                start_input = true;
            } else if (g->state == MEM_STATE_ROUND_WIN) {
                lv = g->level + 1U;
                sc = g->score;
                mn = g->money;
                next_level = true;
            }
            xSemaphoreGive(g_game_mutex);
        } else {
            ESP_LOGE(TAG, "game_memory_handle_timer phase mutex timeout");
            return;
        }

        if (start_input) {
            if (app_drain_event_queues()) {
                user_input_msg_t exit_msg = {
                    .notify_id = BTN_NOTIFY_MENU_EXIT,
                    .action = BTN_ACT_EXIT_MENU,
                };
                if (!app_post_user_input(&exit_msg, 0)) {
                    ESP_LOGW(TAG, "Failed to requeue menu exit event");
                }
                return;
            }
            app_timer_start_oneshot(g_input_timeout_timer, limit_sec * 1000U, GAME_MODE_MEMORY);
            app_request_lcd_update();
        } else if (next_level) {
            mem_start_round(lv, sc, mn);
        }
    } else if (evt == TIMER_EVT_INPUT_TIMEOUT) {
        bool timed_out = false;
        uint32_t lost_lv = 0;

        if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
            mem_game_t *g = &g_app.mem;
            if (g->state == MEM_STATE_INPUT) {
                g->state = MEM_STATE_LOSE;
                g->lose_reason = MEM_LOSE_TIMEOUT;
                lost_lv = g->level;
                timed_out = true;
            }
            xSemaphoreGive(g_game_mutex);
        } else {
            ESP_LOGE(TAG, "game_memory_handle_timer timeout mutex timeout");
            return;
        }

        if (timed_out) {
            app_play_sfx(SFX_GAME_OVER);
            ESP_LOGW(TAG, "Timeout on Level %lu!", (unsigned long)lost_lv);
            app_request_lcd_update();
        }
    }
}

void game_memory_render(const mem_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[32];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case MEM_STATE_START:
        memcpy(row0, " MEMORY SYMBOL  ", LCD_COLS);
        memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
        break;

    case MEM_STATE_SHOW:
        for (uint8_t i = 0; i < snap->seq_len && i < GAME_SEQ_LEN; i++) {
            row0[i] = game_symbols_mem_to_char(snap->seq[i]);
        }
        snprintf(tmp, sizeof(tmp), "LV%02u", (unsigned)(snap->level % 100U));
        memcpy(&row0[12], tmp, 4);

        memcpy(row1, "MEMORIZE!       ", LCD_COLS);
        app_format_money_4cols(snap->money, &row1[12]);
        break;

    case MEM_STATE_INPUT:
        for (uint8_t i = 0; i < snap->seq_len && i < GAME_SEQ_LEN; i++) {
            row0[i] = snap->revealed[i] ? game_symbols_mem_to_char(snap->seq[i]) : SYM_HIDDEN;
        }
        snprintf(tmp, sizeof(tmp), "LV%02u", (unsigned)(snap->level % 100U));
        memcpy(&row0[12], tmp, 4);

        row1[0] = MEM_CGRAM_CURSOR;
        row1[1] = MEM_CGRAM_SQUARE;
        row1[4] = MEM_CGRAM_TRIANGLE;
        row1[7] = MEM_CGRAM_CROSS;
        app_format_money_4cols(snap->money, &row1[12]);
        break;

    case MEM_STATE_ROUND_WIN:
        snprintf(tmp, sizeof(tmp), "LV%02u CLEAR! +$%2lu",
                 (unsigned)(snap->level % 100U),
                 (unsigned long)(snap->last_reward % 100U));
        memcpy(row0, tmp, LCD_COLS);
        snprintf(tmp, sizeof(tmp), "TOTAL: $%-8lu", (unsigned long)snap->money);
        memcpy(row1, tmp, LCD_COLS);
        break;

    case MEM_STATE_ALL_CLEAR:
        memcpy(row0, "ALL 10 LV CLEAR!", LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;

    case MEM_STATE_LOSE:
        if (snap->lose_reason == MEM_LOSE_TIMEOUT) {
            snprintf(tmp, sizeof(tmp), "TIME OUT!  LV%02u ", (unsigned)(snap->level % 100U));
        } else {
            snprintf(tmp, sizeof(tmp), "WRONG!     LV%02u ", (unsigned)(snap->level % 100U));
        }
        memcpy(row0, tmp, LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;
    }
}
