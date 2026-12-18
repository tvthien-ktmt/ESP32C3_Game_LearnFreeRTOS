#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_MEMORY";

#define MEM_MAX_LEVEL 10U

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

static void mem_start_round(uint32_t level, uint32_t score)
{
    xQueueReset(g_mem_seq_queue);
    if (app_drain_event_queues()) {
        user_input_msg_t exit_msg = {
            .notify_id = BTN_NOTIFY_MENU_EXIT,
            .action = BTN_ACT_EXIT_MENU,
        };
        (void)xQueueSend(g_user_choice_queue, &exit_msg, 0);
        return;
    }

    /* Counting semaphore enforces generating exact 10 symbols per round */
    while (xSemaphoreTake(g_symbol_gen_sem, 0) == pdTRUE) {
    }
    for (int i = 0; i < GAME_SEQ_LEN; i++) {
        xSemaphoreGive(g_symbol_gen_sem);
    }

    uint8_t seq_len = mem_seq_len_for_level(level);
    uint32_t timeout_sec = mem_timeout_for_level(level);
    uint32_t show_ms = mem_show_ms_for_level(seq_len);
    int generated = 0;

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    mem_game_t *g = &g_app.mem;
    g->state = MEM_STATE_SHOW;
    g->lose_reason = MEM_LOSE_NONE;
    g->level = level;
    g->score = score;
    g->seq_len = seq_len;
    g->input_idx = 0;
    g->last_user_sym = MEM_SYM_NONE;

    while (xSemaphoreTake(g_symbol_gen_sem, 0) == pdTRUE && generated < GAME_SEQ_LEN) {
        mem_symbol_t sym = (mem_symbol_t)(esp_random() % 3U);
        g->seq[generated] = sym;
        g->revealed[generated] = false;
        if (generated < seq_len) {
            xQueueSend(g_mem_seq_queue, &sym, 0);
        }
        generated++;
    }
    xSemaphoreGive(g_game_mutex);

    ESP_LOGI(TAG, "Level %lu started (generated=%d, active_len=%u, show=%lums, input_limit=%lus)",
             (unsigned long)level, generated, seq_len,
             (unsigned long)show_ms, (unsigned long)timeout_sec);

    xTimerStop(g_input_timeout_timer, 0);
    xTimerChangePeriod(g_phase_timer, pdMS_TO_TICKS(show_ms), 0);
    app_request_lcd_update();
}

void game_memory_enter(void)
{
    xTimerStop(g_input_timeout_timer, 0);
    xTimerStop(g_phase_timer, 0);
    xQueueReset(g_mem_seq_queue);
    (void)app_drain_event_queues();

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    memset(&g_app.mem, 0, sizeof(g_app.mem));
    g_app.mem.state = MEM_STATE_START;
    g_app.mem.level = 1;
    g_app.mem.last_user_sym = MEM_SYM_NONE;
    xSemaphoreGive(g_game_mutex);

    app_request_lcd_update();
}

void game_memory_handle_input(const user_input_msg_t *msg)
{
    mem_symbol_t user_sym = action_to_mem_sym(msg->action);
    if (user_sym == MEM_SYM_NONE) {
        return;
    }

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    mem_state_t cur_state = g_app.mem.state;
    uint32_t cur_level = g_app.mem.level;
    uint32_t cur_score = g_app.mem.score;
    xSemaphoreGive(g_game_mutex);

    if (cur_state == MEM_STATE_START || cur_state == MEM_STATE_ALL_CLEAR) {
        mem_start_round(1U, 0U);
        return;
    }
    if (cur_state == MEM_STATE_LOSE) {
        mem_start_round(cur_level, cur_score);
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

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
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
                g->state = (g->level >= MEM_MAX_LEVEL) ? MEM_STATE_ALL_CLEAR : MEM_STATE_ROUND_WIN;
            }
        } else {
            g->state = MEM_STATE_LOSE;
            g->lose_reason = MEM_LOSE_WRONG;
        }
    }
    xSemaphoreGive(g_game_mutex);

    ESP_LOGI(TAG, "Input[%u]: User=%s(0x%04lX) Expected=%s -> %s",
             idx,
             game_symbols_mem_name(user_sym), (unsigned long)msg->notify_id,
             game_symbols_mem_name(expected),
             matched ? "OK" : "WRONG");

    if (!matched) {
        xTimerStop(g_input_timeout_timer, 0);
    } else if (round_won) {
        xTimerStop(g_input_timeout_timer, 0);
        if (cur_level < MEM_MAX_LEVEL) {
            xTimerChangePeriod(g_phase_timer, pdMS_TO_TICKS(1500), 0);
        }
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
        uint32_t limit_sec = 4U;

        xSemaphoreTake(g_game_mutex, portMAX_DELAY);
        mem_game_t *g = &g_app.mem;
        if (g->state == MEM_STATE_SHOW) {
            g->state = MEM_STATE_INPUT;
            limit_sec = mem_timeout_for_level(g->level);
            start_input = true;
        } else if (g->state == MEM_STATE_ROUND_WIN) {
            lv = g->level + 1U;
            sc = g->score;
            next_level = true;
        }
        xSemaphoreGive(g_game_mutex);

        if (start_input) {
            if (app_drain_event_queues()) {
                user_input_msg_t exit_msg = {
                    .notify_id = BTN_NOTIFY_MENU_EXIT,
                    .action = BTN_ACT_EXIT_MENU,
                };
                (void)xQueueSend(g_user_choice_queue, &exit_msg, 0);
                return;
            }
            xTimerChangePeriod(g_input_timeout_timer, pdMS_TO_TICKS(limit_sec * 1000U), 0);
            app_request_lcd_update();
        } else if (next_level) {
            mem_start_round(lv, sc);
        }
    } else if (evt == TIMER_EVT_INPUT_TIMEOUT) {
        bool timed_out = false;
        uint32_t lost_lv = 0;

        xSemaphoreTake(g_game_mutex, portMAX_DELAY);
        mem_game_t *g = &g_app.mem;
        if (g->state == MEM_STATE_INPUT) {
            g->state = MEM_STATE_LOSE;
            g->lose_reason = MEM_LOSE_TIMEOUT;
            lost_lv = g->level;
            timed_out = true;
        }
        xSemaphoreGive(g_game_mutex);

        if (timed_out) {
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
        snprintf(tmp, sizeof(tmp), "%2u", (unsigned)(snap->score % 100U));
        row1[14] = (uint8_t)tmp[0];
        row1[15] = (uint8_t)tmp[1];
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
        snprintf(tmp, sizeof(tmp), "%2u", (unsigned)(snap->score % 100U));
        row1[14] = (uint8_t)tmp[0];
        row1[15] = (uint8_t)tmp[1];
        break;

    case MEM_STATE_ROUND_WIN:
        snprintf(tmp, sizeof(tmp), "LEVEL %02u CLEAR! ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        snprintf(tmp, sizeof(tmp), "SCORE: %02u       ", (unsigned)(snap->score % 100U));
        memcpy(row1, tmp, LCD_COLS);
        break;

    case MEM_STATE_ALL_CLEAR:
        memcpy(row0, "ALL 10 LV CLEAR!", LCD_COLS);
        snprintf(tmp, sizeof(tmp), "SCORE:%02u ANY KEY", (unsigned)(snap->score % 100U));
        memcpy(row1, tmp, LCD_COLS);
        break;

    case MEM_STATE_LOSE:
        if (snap->lose_reason == MEM_LOSE_TIMEOUT) {
            snprintf(tmp, sizeof(tmp), "TIME OUT!  LV%02u ", (unsigned)(snap->level % 100U));
        } else {
            snprintf(tmp, sizeof(tmp), "WRONG!     LV%02u ", (unsigned)(snap->level % 100U));
        }
        memcpy(row0, tmp, LCD_COLS);
        memcpy(row1, "ANY KEY -> RETRY", LCD_COLS);
        break;
    }
}
