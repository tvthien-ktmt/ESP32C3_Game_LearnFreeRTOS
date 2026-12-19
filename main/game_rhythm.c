#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_RHYTHM";

#define RHY_HIT_COL          1U
#define RHY_SPAWN_COL        9U
#define RHY_LEVEL_REWARD     15U
#define RHY_COIN_BASE        3U

static uint32_t rhythm_period_for_level(uint32_t level)
{
    uint32_t base = 220U;
    uint32_t dec = (level > 1U) ? ((level - 1U) * 15U) : 0U;
    if (base <= dec + 110U) {
        return 110U;
    }
    return base - dec;
}

static uint8_t rhythm_target_for_level(uint32_t level)
{
    uint32_t t = 14U + level * 2U;
    if (t > 30U) {
        t = 30U;
    }
    return (uint8_t)t;
}

static uint8_t rhythm_combo_mult(uint8_t combo)
{
    if (combo >= 10U) return 3U;
    if (combo >= 5U)  return 2U;
    return 1U;
}

static void rhythm_start_round(uint32_t level, uint32_t money)
{
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "rhythm_start_round mutex timeout");
        return;
    }
    rhythm_game_t *g = &g_app.rhythm;
    memset(g, 0, sizeof(*g));
    g->state = RHYTHM_STATE_PLAYING;
    g->level = level;
    g->money = money;
    g->lives = 3U;
    g->beats_target = rhythm_target_for_level(level);
    g->spawn_cd = 1U;
    xSemaphoreGive(g_game_mutex);

    app_timer_stop_checked(g_phase_timer);
    app_arcade_timer_start(rhythm_period_for_level(level), GAME_MODE_RHYTHM);
    app_request_lcd_update();
    ESP_LOGI(TAG, "Rhythm Beat Level %lu started!", (unsigned long)level);
}

void game_rhythm_enter(void)
{
    app_arcade_timer_stop();
    app_timer_stop_checked(g_phase_timer);

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        memset(&g_app.rhythm, 0, sizeof(g_app.rhythm));
        g_app.rhythm.state = RHYTHM_STATE_START;
        g_app.rhythm.level = 1U;
        g_app.rhythm.lives = 3U;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_rhythm_enter mutex timeout");
    }
    app_request_lcd_update();
}

void game_rhythm_handle_input(const user_input_msg_t *msg)
{
    rhythm_state_t cur_state = RHYTHM_STATE_START;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        cur_state = g_app.rhythm.state;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_rhythm_handle_input state mutex timeout");
        return;
    }

    if (cur_state == RHYTHM_STATE_START || cur_state == RHYTHM_STATE_END) {
        rhythm_start_round(1U, 0U);
        return;
    }
    if (cur_state != RHYTHM_STATE_PLAYING) {
        return;
    }

    uint8_t lane = 0xFFU;
    if (msg->action == BTN_ACT_0)      lane = 0U;
    else if (msg->action == BTN_ACT_1) lane = 1U;
    else if (msg->action == BTN_ACT_2) lane = 2U;
    if (lane >= 3U) {
        return;
    }

    bool round_won = false;
    bool game_over = false;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        rhythm_game_t *g = &g_app.rhythm;
        if (g->state == RHYTHM_STATE_PLAYING) {
            uint8_t hit_col = 0xFFU;
            if (g->notes[lane][RHY_HIT_COL] != 0U) {
                hit_col = RHY_HIT_COL;
            } else if (g->notes[lane][RHY_HIT_COL + 1U] != 0U) {
                hit_col = RHY_HIT_COL + 1U;
            }

            if (hit_col != 0xFFU) {
                uint8_t kind = g->notes[lane][hit_col];
                g->notes[lane][hit_col] = 0U;
                if (g->combo < 99U) {
                    g->combo++;
                }
                g->beats_done++;
                if (kind == 2U) {
                    uint32_t coin = RHY_COIN_BASE * rhythm_combo_mult(g->combo);
                    g->money += coin;
                    app_wallet_add_locked(coin);
                    sfx = SFX_COIN;
                } else {
                    sfx = SFX_HIT;
                }

                if (g->beats_done >= g->beats_target) {
                    g->state = RHYTHM_STATE_ROUND_WIN;
                    g->last_reward = RHY_LEVEL_REWARD;
                    g->money += RHY_LEVEL_REWARD;
                    app_wallet_add_locked(RHY_LEVEL_REWARD);
                    round_won = true;
                }
            } else {
                g->combo = 0U;
                if (g->lives > 0U) {
                    g->lives--;
                }
                sfx = SFX_CLICK;
                if (g->lives == 0U) {
                    g->state = RHYTHM_STATE_END;
                    game_over = true;
                }
            }
        }
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_rhythm_handle_input update mutex timeout");
        return;
    }

    if (game_over) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
    } else if (round_won) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_LEVEL_UP);
        app_timer_start_oneshot(g_phase_timer, 1500U, GAME_MODE_RHYTHM);
    } else if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }

    app_request_lcd_update();
}

void game_rhythm_handle_timer(timer_evt_type_t evt)
{
    if (evt == TIMER_EVT_PHASE_DONE) {
        uint32_t next_lv = 1U;
        uint32_t cur_money = 0U;
        bool advance = false;

        if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
            if (g_app.rhythm.state == RHYTHM_STATE_ROUND_WIN) {
                next_lv = g_app.rhythm.level + 1U;
                cur_money = g_app.rhythm.money;
                advance = true;
            }
            xSemaphoreGive(g_game_mutex);
        } else {
            ESP_LOGE(TAG, "game_rhythm_handle_timer phase mutex timeout");
            return;
        }

        if (advance) {
            rhythm_start_round(next_lv, cur_money);
        }
        return;
    }

    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    bool missed = false;
    bool game_over = false;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "game_rhythm_handle_timer tick mutex timeout");
        return;
    }

    rhythm_game_t *g = &g_app.rhythm;
    if (g->state != RHYTHM_STATE_PLAYING) {
        xSemaphoreGive(g_game_mutex);
        return;
    }

    for (int lane = 0; lane < 3; lane++) {
        if (g->notes[lane][RHY_HIT_COL] != 0U) {
            missed = true;
        }
        g->notes[lane][0] = 0U;
        for (int col = 1; col < (int)RHY_SPAWN_COL; col++) {
            g->notes[lane][col] = g->notes[lane][col + 1];
        }
        g->notes[lane][RHY_SPAWN_COL] = 0U;
    }

    if (missed) {
        g->combo = 0U;
        if (g->lives > 0U) {
            g->lives--;
        }
        if (g->lives == 0U) {
            g->state = RHYTHM_STATE_END;
            game_over = true;
        }
    }

    if (!game_over) {
        if (g->spawn_cd > 0U) {
            g->spawn_cd--;
        } else {
            uint8_t lane = (uint8_t)(esp_random() % 3U);
            uint8_t kind = ((esp_random() % 5U) == 0U) ? 2U : 1U;
            g->notes[lane][RHY_SPAWN_COL] = kind;
            g->spawn_cd = (g->level >= 4U) ? 1U : (1U + (uint8_t)(esp_random() % 2U));
        }
    }

    xSemaphoreGive(g_game_mutex);

    if (game_over) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
    } else if (missed) {
        app_play_sfx(SFX_CLICK);
    }

    app_request_lcd_update();
}

void game_rhythm_render(const rhythm_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[24];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case RHYTHM_STATE_START:
        memcpy(row0, "  RHYTHM BEAT   ", LCD_COLS);
        memcpy(row1, "0:UP 1:MD 2:LOW ", LCD_COLS);
        break;

    case RHYTHM_STATE_PLAYING:
        row0[0] = (uint8_t)'>';
        row1[0] = (uint8_t)'>';

        for (uint8_t col = 1U; col <= RHY_SPAWN_COL; col++) {
            uint8_t n0 = snap->notes[0][col];
            uint8_t n1 = snap->notes[1][col];
            if (n0 == 2U)      row0[col] = RHY_SYM_COIN_TOP;
            else if (n1 == 2U) row0[col] = RHY_SYM_COIN_BOT;
            else if (n0 == 1U) row0[col] = RHY_SYM_NOTE_TOP;
            else if (n1 == 1U) row0[col] = RHY_SYM_NOTE_BOT;

            uint8_t n2 = snap->notes[2][col];
            if (n2 == 2U)      row1[col] = SYM_SCORE_ICON;
            else if (n2 == 1U) row1[col] = RHY_SYM_NOTE_LOW;
        }

        snprintf(tmp, sizeof(tmp), "x%u%02u",
                 (unsigned)rhythm_combo_mult(snap->combo),
                 (unsigned)(snap->level % 100U));
        memcpy(&row0[12], tmp, 4U);

        row1[10] = RHY_SYM_HEART;
        row1[11] = (uint8_t)('0' + (snap->lives % 10U));
        app_format_money_4cols(snap->money, &row1[12]);
        break;

    case RHYTHM_STATE_ROUND_WIN:
        snprintf(tmp, sizeof(tmp), "LV%02u CLEAR! +$%2lu",
                 (unsigned)(snap->level % 100U),
                 (unsigned long)(snap->last_reward % 100U));
        memcpy(row0, tmp, LCD_COLS);
        snprintf(tmp, sizeof(tmp), "TOTAL: $%-8lu", (unsigned long)snap->money);
        memcpy(row1, tmp, LCD_COLS);
        break;

    case RHYTHM_STATE_END:
        snprintf(tmp, sizeof(tmp), "BEAT MISS! LV%02u ",
                 (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;
    }
}
