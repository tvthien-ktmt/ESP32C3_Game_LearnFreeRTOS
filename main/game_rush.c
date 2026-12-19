#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_RUSH";

#define RUSH_STEPS_PER_LEVEL 25U
#define RUSH_LEVEL_REWARD    10U
#define RUSH_COIN_BASE       1U

static uint32_t rush_period_for_state(uint32_t level, bool nitro_active)
{
    uint32_t base = 200U;
    uint32_t dec = (level > 1U) ? ((level - 1U) * 15U) : 0U;
    uint32_t normal = (base <= dec + 100U) ? 100U : (base - dec);
    if (nitro_active) {
        uint32_t fast = normal / 2U;
        return (fast < 65U) ? 65U : fast;
    }
    return normal;
}

static void rush_start_game(void)
{
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "rush_start_game mutex timeout");
        return;
    }
    rush_game_t *g = &g_app.rush;
    memset(g, 0, sizeof(*g));
    g->state = RUSH_STATE_PLAYING;
    g->level = 1U;
    g->player_lane = 1U;
    g->spawn_cd = 3U;
    xSemaphoreGive(g_game_mutex);

    app_arcade_timer_start(rush_period_for_state(1U, false), GAME_MODE_RUSH);
    app_request_lcd_update();
    ESP_LOGI(TAG, "Highway Rush started!");
}

void game_rush_enter(void)
{
    app_arcade_timer_stop();
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        memset(&g_app.rush, 0, sizeof(g_app.rush));
        g_app.rush.state = RUSH_STATE_START;
        g_app.rush.level = 1U;
        g_app.rush.player_lane = 1U;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_rush_enter mutex timeout");
    }
    app_request_lcd_update();
}

void game_rush_handle_input(const user_input_msg_t *msg)
{
    rush_state_t cur_state = RUSH_STATE_START;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        cur_state = g_app.rush.state;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_rush_handle_input state mutex timeout");
        return;
    }

    if (cur_state != RUSH_STATE_PLAYING) {
        rush_start_game();
        return;
    }

    bool updated = false;
    bool crashed = false;
    bool nitro_started = false;
    uint32_t lv = 1U;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        rush_game_t *g = &g_app.rush;
        if (g->state == RUSH_STATE_PLAYING) {
            if (msg->action == BTN_ACT_0 && g->player_lane > 0U) {
                g->player_lane--;
                updated = true;
            } else if (msg->action == BTN_ACT_1 && g->player_lane < 3U) {
                g->player_lane++;
                updated = true;
            } else if (msg->action == BTN_ACT_2) {
                if (g->nitro_cd == 0U && g->nitro_ticks == 0U) {
                    g->nitro_ticks = 12U;
                    g->nitro_cd = 25U;
                    lv = g->level;
                    nitro_started = true;
                    sfx = SFX_SHOOT;
                    updated = true;
                }
            }
            if (updated) {
                uint8_t cell = g->lanes[g->player_lane][0];
                if (cell == 1U) {
                    g->state = RUSH_STATE_END;
                    crashed = true;
                } else if (cell == 2U) {
                    g->lanes[g->player_lane][0] = 0U;
                    uint32_t coin = (g->nitro_ticks > 0U) ? (RUSH_COIN_BASE * 2U) : RUSH_COIN_BASE;
                    g->money += coin;
                    app_wallet_add_locked(coin);
                    sfx = SFX_COIN;
                }
            }
        }
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_rush_handle_input update mutex timeout");
        return;
    }

    if (crashed) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
    } else {
        if (nitro_started) {
            app_arcade_timer_set_period(rush_period_for_state(lv, true));
        }
        if (sfx != SFX_NONE) {
            app_play_sfx(sfx);
        }
    }
    if (updated) {
        app_request_lcd_update();
    }
}

void game_rush_handle_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    bool crashed = false;
    bool period_changed = false;
    uint32_t new_period = 200U;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "game_rush_handle_timer mutex timeout");
        return;
    }

    rush_game_t *g = &g_app.rush;
    if (g->state != RUSH_STATE_PLAYING) {
        xSemaphoreGive(g_game_mutex);
        return;
    }

    if (g->nitro_ticks > 0U) {
        g->nitro_ticks--;
        if (g->nitro_ticks == 0U) {
            new_period = rush_period_for_state(g->level, false);
            period_changed = true;
        }
    }
    if (g->nitro_cd > 0U) {
        g->nitro_cd--;
    }

    g->distance++;

    for (int lane = 0; lane < 4; lane++) {
        for (int col = 0; col < 12; col++) {
            g->lanes[lane][col] = g->lanes[lane][col + 1];
        }
        g->lanes[lane][12] = 0U;
    }

    if (g->spawn_cd > 0U) {
        g->spawn_cd--;
    } else {
        uint8_t safe_lane = (uint8_t)(esp_random() % 4U);
        for (uint8_t lane = 0; lane < 4U; lane++) {
            if (lane != safe_lane && (esp_random() % 3U) != 0U) {
                g->lanes[lane][12] = 1U; /* Enemy car */
            }
        }
        /* Place coin in paired-empty lane so CGRAM never overlaps enemy+coin in one half-pair */
        uint8_t pair_lane = safe_lane ^ 1U;
        if (g->lanes[pair_lane][12] == 0U && (esp_random() % 2U) == 0U) {
            g->lanes[safe_lane][12] = 2U;
        }
        g->spawn_cd = 2U + (uint8_t)(esp_random() % 2U);
    }

    /* Check coin / collision at col 0 */
    uint8_t cell = g->lanes[g->player_lane][0];
    if (cell == 1U) {
        g->state = RUSH_STATE_END;
        crashed = true;
    } else if (cell == 2U) {
        g->lanes[g->player_lane][0] = 0U;
        uint32_t coin = (g->nitro_ticks > 0U) ? (RUSH_COIN_BASE * 2U) : RUSH_COIN_BASE;
        g->money += coin;
        app_wallet_add_locked(coin);
        sfx = SFX_COIN;
    }

    if (!crashed) {
        uint32_t nl = 1U + (g->distance / RUSH_STEPS_PER_LEVEL);
        if (nl > g->level) {
            g->level = nl;
            g->money += RUSH_LEVEL_REWARD;
            app_wallet_add_locked(RUSH_LEVEL_REWARD);
            new_period = rush_period_for_state(nl, g->nitro_ticks > 0U);
            period_changed = true;
            sfx = SFX_LEVEL_UP;
        }
    }

    xSemaphoreGive(g_game_mutex);

    if (crashed) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
    } else {
        if (period_changed) {
            app_arcade_timer_set_period(new_period);
        }
        if (sfx != SFX_NONE) {
            app_play_sfx(sfx);
        }
    }

    app_request_lcd_update();
}

static uint8_t rush_pack_pair(uint8_t top, uint8_t bot)
{
    if (top == 1U && bot == 1U) return RUSH_OBS_BOTH;
    if (top == 1U)              return RUSH_OBS_TOP;
    if (bot == 1U)              return RUSH_OBS_BOT;
    if (top == 2U)              return RUSH_COIN_TOP;
    if (bot == 2U)              return RUSH_COIN_BOT;
    return SYM_EMPTY;
}

void game_rush_render(const rush_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[24];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case RUSH_STATE_START:
        memcpy(row0, " HIGHWAY RUSH   ", LCD_COLS);
        memcpy(row1, "0:UP 1:DN 2:NITR", LCD_COLS);
        break;

    case RUSH_STATE_PLAYING:
        for (int col = 1; col < 13; col++) {
            row0[col] = rush_pack_pair(snap->lanes[0][col], snap->lanes[1][col]);
            row1[col] = rush_pack_pair(snap->lanes[2][col], snap->lanes[3][col]);
        }
        row0[0] = rush_pack_pair(snap->lanes[0][0], snap->lanes[1][0]);
        row1[0] = rush_pack_pair(snap->lanes[2][0], snap->lanes[3][0]);

        if (snap->player_lane == 0U)      row0[0] = RUSH_CAR_TOP;
        else if (snap->player_lane == 1U) row0[0] = RUSH_CAR_BOT;
        else if (snap->player_lane == 2U) row1[0] = RUSH_CAR_TOP;
        else                              row1[0] = RUSH_CAR_BOT;

        row0[13] = (snap->nitro_ticks > 0U) ? (uint8_t)'N' : RUSH_WALL;
        snprintf(tmp, sizeof(tmp), "%2u", (unsigned)(snap->level % 100U));
        row0[14] = (uint8_t)tmp[0];
        row0[15] = (uint8_t)tmp[1];

        if (snap->money < 100U) {
            row1[13] = SYM_SCORE_ICON;
            snprintf(tmp, sizeof(tmp), "%2u", (unsigned)snap->money);
            row1[14] = (uint8_t)tmp[0];
            row1[15] = (uint8_t)tmp[1];
        } else {
            uint32_t disp = (snap->money > 999U) ? 999U : snap->money;
            snprintf(tmp, sizeof(tmp), "%3u", (unsigned)disp);
            memcpy(&row1[13], tmp, 3U);
        }
        break;

    case RUSH_STATE_END:
        snprintf(tmp, sizeof(tmp), "CRASHED!   LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;
    }
}
