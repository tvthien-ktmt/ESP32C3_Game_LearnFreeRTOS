#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_SHOOTER";

#define SHOOTER_COL_REWARD  1U
#define SHOOTER_LEVEL_BONUS 5U

static uint32_t shooter_period_for_level(uint32_t level)
{
    if (level >= 14U) return 200U;
    if (level >= 12U) return 250U;
    if (level >= 10U) return 300U;
    if (level >= 8U)  return 400U;
    if (level >= 6U)  return 600U;
    if (level >= 4U)  return 800U;
    return 1000U;
}

static uint32_t shooter_level_for_score(uint32_t score)
{
    return score / 5U;
}

/* Must be called with g_game_mutex held */
static void shooter_translate_lanes_locked(shooter_game_t *g)
{
    for (int i = 1; i < 13; i++) {
        uint8_t t = g->all_lane[0][i];
        uint8_t b = g->all_lane[1][i];
        if (t == 0 && b == 0)      g->top_lane[i] = SHOOTER_SPACE;
        else if (t == 0 && b == 1) g->top_lane[i] = SHOOTER_EMPTY_BULLET;
        else if (t == 0 && b == 2) g->top_lane[i] = SHOOTER_BRICK_BOT;
        else if (t == 1 && b == 0) g->top_lane[i] = SHOOTER_BULLET_EMPTY;
        else if (t == 1 && b == 2) g->top_lane[i] = SHOOTER_BULLET_BRICK;
        else if (t == 2 && b == 0) g->top_lane[i] = SHOOTER_BRICK_TOP;
        else if (t == 2 && b == 1) g->top_lane[i] = SHOOTER_BRICK_BULLET;
        else if (t == 2 && b == 2) g->top_lane[i] = SHOOTER_BRICK_BRICK;
        else                       g->top_lane[i] = SHOOTER_SPACE;
    }

    for (int i = 1; i < 13; i++) {
        uint8_t t = g->all_lane[2][i];
        uint8_t b = g->all_lane[3][i];
        if (t == 0 && b == 0)      g->bot_lane[i] = SHOOTER_SPACE;
        else if (t == 0 && b == 1) g->bot_lane[i] = SHOOTER_EMPTY_BULLET;
        else if (t == 0 && b == 2) g->bot_lane[i] = SHOOTER_BRICK_BOT;
        else if (t == 1 && b == 0) g->bot_lane[i] = SHOOTER_BULLET_EMPTY;
        else if (t == 1 && b == 2) g->bot_lane[i] = SHOOTER_BULLET_BRICK;
        else if (t == 2 && b == 0) g->bot_lane[i] = SHOOTER_BRICK_TOP;
        else if (t == 2 && b == 1) g->bot_lane[i] = SHOOTER_BRICK_BULLET;
        else if (t == 2 && b == 2) g->bot_lane[i] = SHOOTER_BRICK_BRICK;
        else                       g->bot_lane[i] = SHOOTER_SPACE;
    }
}

static void shooter_pick_wave_col(uint8_t new_col[4])
{
    static const uint8_t k_wave_patterns[10][4] = {
        {0, 2, 2, 2},
        {2, 0, 2, 2},
        {2, 2, 0, 2},
        {2, 2, 2, 0},
        {2, 2, 0, 0},
        {2, 0, 2, 0},
        {2, 0, 0, 2},
        {0, 2, 2, 0},
        {0, 2, 0, 2},
        {0, 0, 2, 2},
    };
    uint32_t item = esp_random() % 10U;
    memcpy(new_col, k_wave_patterns[item], 4U);
}

static void shooter_start_game(void)
{
    while (xSemaphoreTake(g_shooter_bullet_sem, 0) == pdTRUE) {
    }
    while (xSemaphoreTake(g_shooter_wave_sem, 0) == pdTRUE) {
    }

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "shooter_start_game mutex timeout");
        return;
    }
    shooter_game_t *g = &g_app.shooter;
    memset(g->all_lane, 0, sizeof(g->all_lane));
    g->all_lane[1][0] = 3; // Player starts at lane 1
    memset(g->top_lane, SHOOTER_SPACE, sizeof(g->top_lane));
    memset(g->bot_lane, SHOOTER_SPACE, sizeof(g->bot_lane));
    g->top_lane[0] = SHOOTER_CAR_BOT;
    g->level = 0;
    g->score = 0;
    g->money = 0;
    g->state = SHOOTER_STATE_PLAYING;
    shooter_translate_lanes_locked(g);
    xSemaphoreGive(g_game_mutex);

    app_timer_change_period_checked(g_shooter_wave_timer, shooter_period_for_level(0));
    app_timer_start_checked(g_shooter_bullet_timer);
    app_request_lcd_update();
    ESP_LOGI(TAG, "Game started!");
}

void game_shooter_enter(void)
{
    game_shooter_stop();
    (void)app_drain_event_queues();

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        memset(&g_app.shooter, 0, sizeof(g_app.shooter));
        g_app.shooter.state = SHOOTER_STATE_START;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_shooter_enter mutex timeout");
    }

    app_request_lcd_update();
}

void game_shooter_stop(void)
{
    app_timer_stop_checked(g_shooter_bullet_timer);
    app_timer_stop_checked(g_shooter_wave_timer);
    while (xSemaphoreTake(g_shooter_bullet_sem, 0) == pdTRUE) {
    }
    while (xSemaphoreTake(g_shooter_wave_sem, 0) == pdTRUE) {
    }
}

void game_shooter_handle_input(const user_input_msg_t *msg)
{
    shooter_state_t cur_state = SHOOTER_STATE_START;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        cur_state = g_app.shooter.state;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_shooter_handle_input state mutex timeout");
        return;
    }

    if (cur_state == SHOOTER_STATE_START || cur_state == SHOOTER_STATE_END) {
        shooter_start_game();
        return;
    }

    bool updated = false;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        shooter_game_t *g = &g_app.shooter;
        if (g->state == SHOOTER_STATE_PLAYING) {
            if (msg->action == BTN_ACT_0) {
                if (g->top_lane[0] == SHOOTER_CAR_BOT) {
                    g->top_lane[0] = SHOOTER_CAR_TOP;
                    g->all_lane[0][0] = 3;
                    g->all_lane[1][0] = 0;
                } else if (g->bot_lane[0] == SHOOTER_CAR_TOP && g->top_lane[0] == SHOOTER_SPACE) {
                    g->top_lane[0] = SHOOTER_CAR_BOT;
                    g->bot_lane[0] = SHOOTER_SPACE;
                    g->all_lane[1][0] = 3;
                    g->all_lane[2][0] = 0;
                } else if (g->bot_lane[0] == SHOOTER_CAR_BOT) {
                    g->bot_lane[0] = SHOOTER_CAR_TOP;
                    g->all_lane[2][0] = 3;
                    g->all_lane[3][0] = 0;
                }
                updated = true;
            } else if (msg->action == BTN_ACT_1) {
                if (g->top_lane[0] == SHOOTER_CAR_TOP) {
                    g->top_lane[0] = SHOOTER_CAR_BOT;
                    g->all_lane[0][0] = 0;
                    g->all_lane[1][0] = 3;
                } else if (g->top_lane[0] == SHOOTER_CAR_BOT && g->bot_lane[0] == SHOOTER_SPACE) {
                    g->top_lane[0] = SHOOTER_SPACE;
                    g->bot_lane[0] = SHOOTER_CAR_TOP;
                    g->all_lane[1][0] = 0;
                    g->all_lane[2][0] = 3;
                } else if (g->bot_lane[0] == SHOOTER_CAR_TOP) {
                    g->bot_lane[0] = SHOOTER_CAR_BOT;
                    g->all_lane[2][0] = 0;
                    g->all_lane[3][0] = 3;
                }
                updated = true;
            } else if (msg->action == BTN_ACT_2) {
                int lane = -1;
                if (g->top_lane[0] == SHOOTER_CAR_TOP)      lane = 0;
                else if (g->top_lane[0] == SHOOTER_CAR_BOT) lane = 1;
                else if (g->bot_lane[0] == SHOOTER_CAR_TOP) lane = 2;
                else if (g->bot_lane[0] == SHOOTER_CAR_BOT) lane = 3;

                if (lane >= 0 && g->all_lane[lane][1] == 0) {
                    g->all_lane[lane][1] = 1;
                    shooter_translate_lanes_locked(g);
                    updated = true;
                    app_play_sfx(SFX_SHOOT);
                }
            }
        }
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_shooter_handle_input update mutex timeout");
        return;
    }

    if (updated) {
        app_request_lcd_update();
    }
}

void task_bullet(void *pvParameters)
{
    (void)pvParameters;

    for (;;) {
        if (xSemaphoreTake(g_shooter_bullet_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        bool need_lcd = false;
        bool level_changed = false;
        uint32_t new_period_ms = 1000U;

        if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
            if (g_app.active_game == GAME_MODE_SHOOTER && g_app.shooter.state == SHOOTER_STATE_PLAYING) {
                shooter_game_t *g = &g_app.shooter;

                for (int j = 12; j >= 1; j--) {
                    if (g->all_lane[0][j] == 2 && g->all_lane[1][j] == 2 &&
                        g->all_lane[2][j] == 2 && g->all_lane[3][j] == 2) {
                        for (int i = 0; i < 4; i++) {
                            for (int k = j; k > 1; k--) {
                                g->all_lane[i][k] = g->all_lane[i][k - 1];
                            }
                            g->all_lane[i][1] = 0;
                        }
                        g->score++;
                        uint32_t earned = SHOOTER_COL_REWARD;
                        uint32_t nl = shooter_level_for_score(g->score);
                        if (nl > g->level) {
                            earned += (nl - g->level) * SHOOTER_LEVEL_BONUS;
                            g->level = nl;
                            new_period_ms = shooter_period_for_level(nl);
                            level_changed = true;
                        }
                        g->money += earned;
                        app_wallet_add_locked(earned);
                    }
                }

                for (int i = 0; i < 4; i++) {
                    if (g->all_lane[i][12] == 1) {
                        g->all_lane[i][12] = 0;
                    }
                    for (int j = 12; j > 1; j--) {
                        if (g->all_lane[i][j - 1] == 1) {
                            if (g->all_lane[i][j] == 0) {
                                g->all_lane[i][j - 1] = 0;
                                g->all_lane[i][j] = 1;
                            } else if (g->all_lane[i][j] == 2) {
                                g->all_lane[i][j - 1] = 2;
                            }
                        }
                    }
                }

                shooter_translate_lanes_locked(g);
                need_lcd = true;
            }
            xSemaphoreGive(g_game_mutex);
        } else {
            ESP_LOGE(TAG, "task_bullet mutex timeout");
            continue;
        }

        if (level_changed) {
            app_play_sfx(SFX_LEVEL_UP);
            app_timer_change_period_checked(g_shooter_wave_timer, new_period_ms);
        }
        if (need_lcd) {
            app_request_lcd_update();
        }
    }
}

void task_quiz(void *pvParameters)
{
    (void)pvParameters;

    for (;;) {
        if (xSemaphoreTake(g_shooter_wave_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        bool need_lcd = false;
        bool game_over = false;

        if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
            if (g_app.active_game == GAME_MODE_SHOOTER && g_app.shooter.state == SHOOTER_STATE_PLAYING) {
                shooter_game_t *g = &g_app.shooter;

                if (g->all_lane[0][1] == 2 || g->all_lane[1][1] == 2 ||
                    g->all_lane[2][1] == 2 || g->all_lane[3][1] == 2) {
                    g->state = SHOOTER_STATE_END;
                    game_over = true;
                    need_lcd = true;
                    /* Stop timers inside mutex (0-tick cmd) to prevent racing a quick restart */
                    if (xTimerStop(g_shooter_bullet_timer, 0) != pdPASS) {
                        ESP_LOGW(TAG, "Failed to stop bullet timer on game over");
                    }
                    if (xTimerStop(g_shooter_wave_timer, 0) != pdPASS) {
                        ESP_LOGW(TAG, "Failed to stop wave timer on game over");
                    }
                } else {
                    uint8_t new_col[4];
                    shooter_pick_wave_col(new_col);

                    for (int i = 0; i < 4; i++) {
                        for (int j = 12; j > 0; j--) {
                            uint8_t temp = g->all_lane[i][j];
                            g->all_lane[i][j] = new_col[i];
                            if (temp == 1 && new_col[i] == 2) {
                                new_col[i] = 2;
                            } else {
                                new_col[i] = temp;
                            }
                        }
                    }
                    shooter_translate_lanes_locked(g);
                    need_lcd = true;
                }
            }
            xSemaphoreGive(g_game_mutex);
        } else {
            ESP_LOGE(TAG, "task_quiz mutex timeout");
            continue;
        }

        if (game_over) {
            app_play_sfx(SFX_GAME_OVER);
            ESP_LOGI(TAG, "Game Over! Press any button to restart.");
        }
        if (need_lcd) {
            app_request_lcd_update();
        }
    }
}

void game_shooter_render(const shooter_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[32];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case SHOOTER_STATE_START:
        memcpy(row0, " BRICK SHOOTER  ", LCD_COLS);
        memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
        break;

    case SHOOTER_STATE_PLAYING:
        for (int i = 0; i < 13; i++) {
            row0[i] = snap->top_lane[i];
            row1[i] = snap->bot_lane[i];
        }
        row0[13] = SYM_HIDDEN;
        row1[13] = SYM_HIDDEN;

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

    case SHOOTER_STATE_END:
        snprintf(tmp, sizeof(tmp), "GAME OVER  LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        app_format_earned_retry(snap->money, row1);
        break;
    }
}
