#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_MOLE";

#define MOLE_TICK_MS         100U
#define MOLE_ROUND_TICKS     120U /* 12 seconds per round */
#define MOLE_LEVEL_REWARD    10U
#define MOLE_GOLD_REWARD     3U

static uint8_t mole_ttl_for_level(uint32_t level)
{
    uint32_t ttl = 11U;
    uint32_t dec = (level > 1U) ? (level - 1U) : 0U;
    if (ttl <= dec + 4U) {
        return 4U;
    }
    return (uint8_t)(ttl - dec);
}

static uint8_t mole_target_for_level(uint32_t level)
{
    uint32_t tgt = 5U + level;
    if (tgt > 14U) {
        tgt = 14U;
    }
    return (uint8_t)tgt;
}

static void mole_start_round(uint32_t level, uint32_t money)
{
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "mole_start_round mutex timeout");
        return;
    }
    mole_game_t *g = &g_app.mole;
    memset(g, 0, sizeof(*g));
    g->state = MOLE_STATE_PLAYING;
    g->level = level;
    g->money = money;
    g->target_hits = mole_target_for_level(level);
    g->time_ticks_total = MOLE_ROUND_TICKS;
    g->time_ticks_left = MOLE_ROUND_TICKS;
    g->spawn_cd = 2U;
    xSemaphoreGive(g_game_mutex);

    app_timer_stop_checked(g_phase_timer);
    app_arcade_timer_start(MOLE_TICK_MS, GAME_MODE_MOLE);
    app_request_lcd_update();
    ESP_LOGI(TAG, "Whack-a-Mole Level %lu started (target=%u)",
             (unsigned long)level, mole_target_for_level(level));
}

void game_mole_enter(void)
{
    app_arcade_timer_stop();
    app_timer_stop_checked(g_phase_timer);

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        memset(&g_app.mole, 0, sizeof(g_app.mole));
        g_app.mole.state = MOLE_STATE_START;
        g_app.mole.level = 1U;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_mole_enter mutex timeout");
    }

    app_request_lcd_update();
}

void game_mole_handle_input(const user_input_msg_t *msg)
{
    mole_state_t cur_state = MOLE_STATE_START;
    uint32_t cur_lv = 1U;
    uint32_t cur_money = 0U;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        cur_state = g_app.mole.state;
        cur_lv = g_app.mole.level;
        cur_money = g_app.mole.money;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_mole_handle_input state mutex timeout");
        return;
    }

    if (cur_state == MOLE_STATE_START) {
        mole_start_round(1U, 0U);
        return;
    }
    if (cur_state == MOLE_STATE_LOSE) {
        mole_start_round(cur_lv, cur_money);
        return;
    }
    if (cur_state != MOLE_STATE_PLAYING) {
        return;
    }

    uint8_t hole_idx = 0xFFU;
    if (msg->action == BTN_ACT_0) {
        hole_idx = 0U;
    } else if (msg->action == BTN_ACT_1) {
        hole_idx = 1U;
    } else if (msg->action == BTN_ACT_2) {
        hole_idx = 2U;
    }
    if (hole_idx >= 3U) {
        return;
    }

    bool round_won = false;
    bool hit_bomb = false;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        mole_game_t *g = &g_app.mole;
        if (g->state == MOLE_STATE_PLAYING) {
            mole_cell_t cell = g->holes[hole_idx];
            if (cell == MOLE_CELL_NORMAL) {
                g->holes[hole_idx] = MOLE_CELL_HIT;
                g->hole_ttl[hole_idx] = 2U;
                g->hits++;
                sfx = SFX_HIT;
            } else if (cell == MOLE_CELL_GOLD) {
                g->holes[hole_idx] = MOLE_CELL_HIT;
                g->hole_ttl[hole_idx] = 2U;
                g->hits++;
                g->money += MOLE_GOLD_REWARD;
                app_wallet_add_locked(MOLE_GOLD_REWARD);
                sfx = SFX_COIN;
            } else if (cell == MOLE_CELL_BOMB) {
                g->state = MOLE_STATE_LOSE;
                g->lose_reason = MOLE_LOSE_BOMB;
                hit_bomb = true;
            } else {
                sfx = SFX_CLICK;
            }

            if (!hit_bomb && g->hits >= g->target_hits) {
                g->state = MOLE_STATE_ROUND_WIN;
                g->last_reward = MOLE_LEVEL_REWARD;
                g->money += MOLE_LEVEL_REWARD;
                app_wallet_add_locked(MOLE_LEVEL_REWARD);
                round_won = true;
            }
        }
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_mole_handle_input update mutex timeout");
        return;
    }

    if (hit_bomb) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
    } else if (round_won) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_LEVEL_UP);
        app_timer_start_oneshot(g_phase_timer, 1500U, GAME_MODE_MOLE);
    } else if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }

    app_request_lcd_update();
}

void game_mole_handle_timer(timer_evt_type_t evt)
{
    if (evt == TIMER_EVT_PHASE_DONE) {
        uint32_t next_lv = 1U;
        uint32_t cur_money = 0U;
        bool advance = false;

        if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
            if (g_app.mole.state == MOLE_STATE_ROUND_WIN) {
                next_lv = g_app.mole.level + 1U;
                cur_money = g_app.mole.money;
                advance = true;
            }
            xSemaphoreGive(g_game_mutex);
        } else {
            ESP_LOGE(TAG, "game_mole_handle_timer phase mutex timeout");
            return;
        }

        if (advance) {
            mole_start_round(next_lv, cur_money);
        }
        return;
    }

    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    bool timed_out = false;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "game_mole_handle_timer tick mutex timeout");
        return;
    }

    mole_game_t *g = &g_app.mole;
    if (g->state != MOLE_STATE_PLAYING) {
        xSemaphoreGive(g_game_mutex);
        return;
    }

    if (g->time_ticks_left > 0U) {
        g->time_ticks_left--;
    }
    if (g->time_ticks_left == 0U) {
        g->state = MOLE_STATE_LOSE;
        g->lose_reason = MOLE_LOSE_TIMEOUT;
        timed_out = true;
    } else {
        for (int i = 0; i < 3; i++) {
            if (g->hole_ttl[i] > 0U) {
                g->hole_ttl[i]--;
                if (g->hole_ttl[i] == 0U) {
                    g->holes[i] = MOLE_CELL_EMPTY;
                }
            }
        }

        if (g->spawn_cd > 0U) {
            g->spawn_cd--;
        } else {
            uint8_t hole = (uint8_t)(esp_random() % 3U);
            if (g->holes[hole] == MOLE_CELL_EMPTY) {
                uint32_t kind = esp_random() % 10U;
                if (kind < 6U) {
                    g->holes[hole] = MOLE_CELL_NORMAL;
                } else if (kind < 8U) {
                    g->holes[hole] = MOLE_CELL_GOLD;
                } else {
                    g->holes[hole] = MOLE_CELL_BOMB;
                }
                g->hole_ttl[hole] = mole_ttl_for_level(g->level);
            }
            g->spawn_cd = (g->level >= 5U) ? 2U : 3U;
        }
    }

    xSemaphoreGive(g_game_mutex);

    if (timed_out) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
    }

    app_request_lcd_update();
}

static uint8_t mole_cell_to_char(mole_cell_t c)
{
    switch (c) {
    case MOLE_CELL_NORMAL:
        return MOLE_SYM_NORMAL;
    case MOLE_CELL_GOLD:
        return MOLE_SYM_GOLD;
    case MOLE_CELL_BOMB:
        return MOLE_SYM_BOMB;
    case MOLE_CELL_HIT:
        return MOLE_SYM_HIT;
    default:
        return MOLE_SYM_HOLE;
    }
}

void game_mole_render(const mole_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[24];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case MOLE_STATE_START:
        memcpy(row0, " WHACK A MOLE!  ", LCD_COLS);
        memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
        break;

    case MOLE_STATE_PLAYING: {
        uint8_t bars = 0U;
        if (snap->time_ticks_total > 0U) {
            bars = (uint8_t)(((uint32_t)snap->time_ticks_left * 8U +
                              snap->time_ticks_total - 1U) /
                             snap->time_ticks_total);
        }
        for (uint8_t i = 0; i < 8U; i++) {
            row0[i] = (i < bars) ? MOLE_SYM_BAR : SYM_EMPTY;
        }
        snprintf(tmp, sizeof(tmp), "LV%02u", (unsigned)(snap->level % 100U));
        memcpy(&row0[8], tmp, 4U);
        app_format_money_4cols(snap->money, &row0[12]);

        row1[0] = (uint8_t)'1';
        row1[1] = (uint8_t)':';
        row1[2] = mole_cell_to_char(snap->holes[0]);
        row1[4] = (uint8_t)'2';
        row1[5] = (uint8_t)':';
        row1[6] = mole_cell_to_char(snap->holes[1]);
        row1[8] = (uint8_t)'3';
        row1[9] = (uint8_t)':';
        row1[10] = mole_cell_to_char(snap->holes[2]);

        uint8_t rem = (snap->target_hits > snap->hits)
                          ? (snap->target_hits - snap->hits)
                          : 0U;
        snprintf(tmp, sizeof(tmp), ":%02u", (unsigned)rem);
        memcpy(&row1[13], tmp, 3U);
        break;
    }

    case MOLE_STATE_ROUND_WIN:
        snprintf(tmp, sizeof(tmp), "LV%02u CLEAR! +$%2lu",
                 (unsigned)(snap->level % 100U),
                 (unsigned long)(snap->last_reward % 100U));
        memcpy(row0, tmp, LCD_COLS);
        snprintf(tmp, sizeof(tmp), "TOTAL: $%-8lu", (unsigned long)snap->money);
        memcpy(row1, tmp, LCD_COLS);
        break;

    case MOLE_STATE_LOSE:
        if (snap->lose_reason == MOLE_LOSE_BOMB) {
            snprintf(tmp, sizeof(tmp), "BOOM! BOMB LV%02u ",
                     (unsigned)(snap->level % 100U));
        } else {
            snprintf(tmp, sizeof(tmp), "TIME OUT!  LV%02u ",
                     (unsigned)(snap->level % 100U));
        }
        memcpy(row0, tmp, LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;
    }
}
