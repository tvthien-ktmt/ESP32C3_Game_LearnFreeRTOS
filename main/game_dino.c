#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_DINO";

#define DINO_COL             1U
#define DINO_STEPS_PER_LEVEL 20U
#define DINO_LEVEL_REWARD    10U
#define DINO_COIN_REWARD     2U

static uint32_t dino_period_for_level(uint32_t level)
{
    uint32_t period = 220U;
    uint32_t dec = (level > 1U) ? ((level - 1U) * 15U) : 0U;
    if (period <= dec + 110U) {
        return 110U;
    }
    return period - dec;
}

static void dino_start_game(void)
{
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "dino_start_game mutex timeout");
        return;
    }
    dino_game_t *g = &g_app.dino;
    memset(g, 0, sizeof(*g));
    g->state = DINO_STATE_PLAYING;
    g->level = 1U;
    g->dino_row = 1U;
    g->spawn_cd = 4U;
    xSemaphoreGive(g_game_mutex);

    app_arcade_timer_start(dino_period_for_level(1U), GAME_MODE_DINO);
    app_request_lcd_update();
    ESP_LOGI(TAG, "Dino Run started!");
}

void game_dino_enter(void)
{
    app_arcade_timer_stop();
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        memset(&g_app.dino, 0, sizeof(g_app.dino));
        g_app.dino.state = DINO_STATE_START;
        g_app.dino.level = 1U;
        g_app.dino.dino_row = 1U;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_dino_enter mutex timeout");
    }
    app_request_lcd_update();
}

void game_dino_handle_input(const user_input_msg_t *msg)
{
    dino_state_t cur_state = DINO_STATE_START;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        cur_state = g_app.dino.state;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_dino_handle_input state mutex timeout");
        return;
    }

    if (cur_state != DINO_STATE_PLAYING) {
        dino_start_game();
        return;
    }

    bool updated = false;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        dino_game_t *g = &g_app.dino;
        if (g->state == DINO_STATE_PLAYING) {
            if (msg->action == BTN_ACT_0) {
                if (g->dino_row == 1U) {
                    g->dino_row = 0U;
                    g->air_ticks = 4U;
                    g->duck_ticks = 0U;
                    sfx = SFX_JUMP;
                    updated = true;
                }
            } else if (msg->action == BTN_ACT_1) {
                if (g->dino_row == 0U) {
                    g->dino_row = 1U;
                    g->air_ticks = 0U;
                }
                g->duck_ticks = 4U;
                sfx = SFX_CLICK;
                updated = true;
            } else if (msg->action == BTN_ACT_2) {
                if (g->dash_cd == 0U && g->dash_ticks == 0U) {
                    g->dash_ticks = 3U;
                    g->dash_cd = 15U;
                    sfx = SFX_SHOOT;
                    updated = true;
                }
            }
        }
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_dino_handle_input update mutex timeout");
        return;
    }

    if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }
    if (updated) {
        app_request_lcd_update();
    }
}

void game_dino_handle_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    bool crashed = false;
    bool level_up = false;
    uint32_t new_period = 220U;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "game_dino_handle_timer mutex timeout");
        return;
    }

    dino_game_t *g = &g_app.dino;
    if (g->state != DINO_STATE_PLAYING) {
        xSemaphoreGive(g_game_mutex);
        return;
    }

    if (g->air_ticks > 0U) {
        g->air_ticks--;
        if (g->air_ticks == 0U) {
            g->dino_row = 1U;
        }
    }
    if (g->duck_ticks > 0U) {
        g->duck_ticks--;
    }
    if (g->dash_ticks > 0U) {
        g->dash_ticks--;
    }
    if (g->dash_cd > 0U) {
        g->dash_cd--;
    }

    g->step_frame ^= 1U;
    g->distance++;

    for (int i = 0; i < DINO_TRACK_COLS - 1; i++) {
        g->sky_obs[i] = g->sky_obs[i + 1];
        g->gnd_obs[i] = g->gnd_obs[i + 1];
    }
    g->sky_obs[DINO_TRACK_COLS - 1] = 0U;
    g->gnd_obs[DINO_TRACK_COLS - 1] = 0U;

    if (g->spawn_cd > 0U) {
        g->spawn_cd--;
    } else {
        uint32_t r = esp_random() % 10U;
        if (r < 3U) {
            g->gnd_obs[DINO_TRACK_COLS - 1] = 1U; /* Single cactus */
            g->spawn_cd = 3U + (uint8_t)(esp_random() % 2U);
        } else if (r < 5U) {
            g->gnd_obs[DINO_TRACK_COLS - 1] = 2U; /* Double cactus */
            g->spawn_cd = 4U;
        } else if (r < 7U) {
            g->sky_obs[DINO_TRACK_COLS - 1] = 1U; /* Flying bird */
            g->spawn_cd = 3U + (uint8_t)(esp_random() % 2U);
        } else if (r == 7U) {
            g->sky_obs[DINO_TRACK_COLS - 1] = 2U; /* Sky coin */
            g->spawn_cd = 2U;
        } else if (r == 8U) {
            g->gnd_obs[DINO_TRACK_COLS - 1] = 3U; /* Ground coin */
            g->spawn_cd = 2U;
        } else {
            g->spawn_cd = 2U;
        }
    }

    /* Coin collection */
    if (g->dino_row == 0U && g->sky_obs[DINO_COL] == 2U) {
        g->sky_obs[DINO_COL] = 0U;
        g->money += DINO_COIN_REWARD;
        app_wallet_add_locked(DINO_COIN_REWARD);
        sfx = SFX_COIN;
    } else if (g->dino_row == 1U && g->gnd_obs[DINO_COL] == 3U) {
        g->gnd_obs[DINO_COL] = 0U;
        g->money += DINO_COIN_REWARD;
        app_wallet_add_locked(DINO_COIN_REWARD);
        sfx = SFX_COIN;
    }

    /* Style bonus for ducking under a bird */
    if (g->dino_row == 1U && g->duck_ticks > 0U && g->sky_obs[DINO_COL] == 1U) {
        g->money += 1U;
        app_wallet_add_locked(1U);
        sfx = SFX_COIN;
    }

    /* Collision check (skipped while dashing) */
    if (g->dash_ticks == 0U) {
        if ((g->dino_row == 0U && g->sky_obs[DINO_COL] == 1U) ||
            (g->dino_row == 1U && (g->gnd_obs[DINO_COL] == 1U || g->gnd_obs[DINO_COL] == 2U))) {
            g->state = DINO_STATE_END;
            crashed = true;
        }
    }

    if (!crashed) {
        uint32_t nl = 1U + (g->distance / DINO_STEPS_PER_LEVEL);
        if (nl > g->level) {
            g->level = nl;
            g->money += DINO_LEVEL_REWARD;
            app_wallet_add_locked(DINO_LEVEL_REWARD);
            new_period = dino_period_for_level(nl);
            level_up = true;
            sfx = SFX_LEVEL_UP;
        }
    }

    xSemaphoreGive(g_game_mutex);

    if (crashed) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
        ESP_LOGI(TAG, "Dino crashed!");
    } else {
        if (level_up) {
            app_arcade_timer_set_period(new_period);
        }
        if (sfx != SFX_NONE) {
            app_play_sfx(sfx);
        }
    }

    app_request_lcd_update();
}

void game_dino_render(const dino_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[24];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case DINO_STATE_START:
        memcpy(row0, "   DINO RUN     ", LCD_COLS);
        memcpy(row1, "0:JMP 1:DCK 2:GO", LCD_COLS);
        break;

    case DINO_STATE_PLAYING:
        for (uint8_t i = 0; i < DINO_TRACK_COLS; i++) {
            if (snap->sky_obs[i] == 1U) {
                row0[i] = DINO_SYM_BIRD;
            } else if (snap->sky_obs[i] == 2U) {
                row0[i] = SYM_SCORE_ICON;
            }

            if (snap->gnd_obs[i] == 1U) {
                row1[i] = DINO_SYM_CACTUS_1;
            } else if (snap->gnd_obs[i] == 2U) {
                row1[i] = DINO_SYM_CACTUS_2;
            } else if (snap->gnd_obs[i] == 3U) {
                row1[i] = SYM_SCORE_ICON;
            } else {
                row1[i] = (uint8_t)'_';
            }
        }

        if (snap->dino_row == 0U) {
            row0[DINO_COL] = (snap->dash_ticks > 0U) ? SYM_ARROW_RIGHT : DINO_SYM_RUN_A;
        } else if (snap->duck_ticks > 0U) {
            row1[DINO_COL] = DINO_SYM_DUCK;
        } else if (snap->dash_ticks > 0U) {
            row1[DINO_COL] = SYM_ARROW_RIGHT;
        } else {
            row1[DINO_COL] = snap->step_frame ? DINO_SYM_RUN_A : DINO_SYM_RUN_B;
        }

        row0[12] = DINO_SYM_LEVEL;
        row0[13] = SYM_EMPTY;
        snprintf(tmp, sizeof(tmp), "%02u", (unsigned)(snap->level % 100U));
        row0[14] = (uint8_t)tmp[0];
        row0[15] = (uint8_t)tmp[1];

        app_format_money_4cols(snap->money, &row1[12]);
        break;

    case DINO_STATE_END:
        snprintf(tmp, sizeof(tmp), "DINO CRASH LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;
    }
}
