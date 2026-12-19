#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_FLAPPY";

#define FLAP_BIRD_COL        1U
#define FLAP_PIPE_REWARD     1U
#define FLAP_COIN_REWARD     3U
#define FLAP_LEVEL_BONUS     10U
#define FLAP_PIPES_PER_LEVEL 5U

static uint32_t flappy_period_for_level(uint32_t level)
{
    uint32_t base = 220U;
    uint32_t dec = (level > 1U) ? ((level - 1U) * 15U) : 0U;
    if (base <= dec + 120U) {
        return 120U;
    }
    return base - dec;
}

static void flappy_start_game(void)
{
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "flappy_start_game mutex timeout");
        return;
    }
    flappy_game_t *g = &g_app.flappy;
    memset(g, 0, sizeof(*g));
    g->state = FLAPPY_STATE_PLAYING;
    g->level = 1U;
    g->bird_y = 1U;
    g->pipe_cd = 4U;
    xSemaphoreGive(g_game_mutex);

    app_arcade_timer_start(flappy_period_for_level(1U), GAME_MODE_FLAPPY);
    app_request_lcd_update();
    ESP_LOGI(TAG, "Flappy Cave started!");
}

void game_flappy_enter(void)
{
    app_arcade_timer_stop();
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        memset(&g_app.flappy, 0, sizeof(g_app.flappy));
        g_app.flappy.state = FLAPPY_STATE_START;
        g_app.flappy.level = 1U;
        g_app.flappy.bird_y = 1U;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_flappy_enter mutex timeout");
    }
    app_request_lcd_update();
}

void game_flappy_handle_input(const user_input_msg_t *msg)
{
    flappy_state_t cur_state = FLAPPY_STATE_START;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        cur_state = g_app.flappy.state;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_flappy_handle_input state mutex timeout");
        return;
    }

    if (cur_state != FLAPPY_STATE_PLAYING) {
        flappy_start_game();
        return;
    }

    bool updated = false;
    bool crashed = false;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        flappy_game_t *g = &g_app.flappy;
        if (g->state == FLAPPY_STATE_PLAYING) {
            if (msg->action == BTN_ACT_0 || msg->action == BTN_ACT_2) {
                if (g->bird_y > 0U) {
                    g->bird_y--;
                }
                g->grav_div = 0U;
                sfx = SFX_JUMP;
                updated = true;
            } else if (msg->action == BTN_ACT_1) {
                if (g->bird_y < 3U) {
                    g->bird_y++;
                }
                g->grav_div = 0U;
                sfx = SFX_CLICK;
                updated = true;
            }
            if (updated) {
                uint8_t cell = g->cols[g->bird_y][FLAP_BIRD_COL];
                if (cell == 1U) {
                    g->state = FLAPPY_STATE_END;
                    crashed = true;
                } else if (cell == 2U) {
                    g->cols[g->bird_y][FLAP_BIRD_COL] = 0U;
                    g->money += FLAP_COIN_REWARD;
                    app_wallet_add_locked(FLAP_COIN_REWARD);
                    sfx = SFX_COIN;
                }
            }
        }
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_flappy_handle_input update mutex timeout");
        return;
    }

    if (crashed) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
    } else if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }
    if (updated) {
        app_request_lcd_update();
    }
}

void game_flappy_handle_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    bool crashed = false;
    bool level_up = false;
    uint32_t new_period = 220U;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "game_flappy_handle_timer mutex timeout");
        return;
    }

    flappy_game_t *g = &g_app.flappy;
    if (g->state != FLAPPY_STATE_PLAYING) {
        xSemaphoreGive(g_game_mutex);
        return;
    }

    g->grav_div++;
    if (g->grav_div >= 2U) {
        g->grav_div = 0U;
        if (g->bird_y < 3U) {
            g->bird_y++;
        }
    }

    bool had_pipe_at_bird = false;
    for (int y = 0; y < 4; y++) {
        if (g->cols[y][FLAP_BIRD_COL] == 1U) {
            had_pipe_at_bird = true;
        }
    }

    for (int y = 0; y < 4; y++) {
        for (int c = 0; c < 12; c++) {
            g->cols[y][c] = g->cols[y][c + 1];
        }
        g->cols[y][12] = 0U;
    }

    if (g->pipe_cd > 0U) {
        g->pipe_cd--;
    } else {
        uint8_t gap_top = (uint8_t)(esp_random() % 3U); /* 2-cell gap: {0,1},{1,2},{2,3} */
        for (uint8_t y = 0; y < 4U; y++) {
            if (y != gap_top && y != gap_top + 1U) {
                g->cols[y][12] = 1U;
            }
        }
        if ((esp_random() % 2U) == 0U) {
            uint8_t coin_y = gap_top + (uint8_t)(esp_random() % 2U);
            g->cols[coin_y][12] = 2U;
        }
        g->pipe_cd = 3U;
    }

    if (g->cols[g->bird_y][FLAP_BIRD_COL] == 1U) {
        g->state = FLAPPY_STATE_END;
        crashed = true;
    } else {
        if (g->cols[g->bird_y][FLAP_BIRD_COL] == 2U) {
            g->cols[g->bird_y][FLAP_BIRD_COL] = 0U;
            g->money += FLAP_COIN_REWARD;
            app_wallet_add_locked(FLAP_COIN_REWARD);
            sfx = SFX_COIN;
        }

        if (had_pipe_at_bird) {
            g->pipes_passed++;
            uint32_t earned = FLAP_PIPE_REWARD;
            uint32_t nl = 1U + (g->pipes_passed / FLAP_PIPES_PER_LEVEL);
            if (nl > g->level) {
                g->level = nl;
                earned += FLAP_LEVEL_BONUS;
                new_period = flappy_period_for_level(nl);
                level_up = true;
                sfx = SFX_LEVEL_UP;
            }
            g->money += earned;
            app_wallet_add_locked(earned);
        }
    }

    xSemaphoreGive(g_game_mutex);

    if (crashed) {
        app_arcade_timer_stop();
        app_play_sfx(SFX_GAME_OVER);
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

static uint8_t flappy_pack_cell(uint8_t top, uint8_t bot)
{
    if (top == 1U && bot == 1U) return FLAP_PIPE_BOTH;
    if (top == 1U)              return FLAP_PIPE_TOP;
    if (bot == 1U)              return FLAP_PIPE_BOT;
    if (top == 2U)              return FLAP_COIN_TOP;
    if (bot == 2U)              return FLAP_COIN_BOT;
    return SYM_EMPTY;
}

void game_flappy_render(const flappy_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[24];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case FLAPPY_STATE_START:
        memcpy(row0, "  FLAPPY CAVE   ", LCD_COLS);
        memcpy(row1, "0/2:UP  1:DOWN  ", LCD_COLS);
        break;

    case FLAPPY_STATE_PLAYING:
        for (int c = 0; c < 13; c++) {
            row0[c] = flappy_pack_cell(snap->cols[0][c], snap->cols[1][c]);
            row1[c] = flappy_pack_cell(snap->cols[2][c], snap->cols[3][c]);
        }
        if (snap->bird_y == 0U)      row0[FLAP_BIRD_COL] = FLAP_BIRD_TOP;
        else if (snap->bird_y == 1U) row0[FLAP_BIRD_COL] = FLAP_BIRD_BOT;
        else if (snap->bird_y == 2U) row1[FLAP_BIRD_COL] = FLAP_BIRD_TOP;
        else                         row1[FLAP_BIRD_COL] = FLAP_BIRD_BOT;

        row0[13] = FLAP_WALL;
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

    case FLAPPY_STATE_END:
        snprintf(tmp, sizeof(tmp), "PIPE HIT!  LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;
    }
}
