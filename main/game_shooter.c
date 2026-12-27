#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

_Static_assert(SHOOTER_SPACE == LOGIC_SHOOTER_SPACE, "SHOOTER_SPACE mismatch");
_Static_assert(SHOOTER_BRICK_BRICK == LOGIC_SHOOTER_BRICK_BRICK, "SHOOTER_BRICK_BRICK mismatch");
_Static_assert(SHOOTER_BRICK_BULLET == LOGIC_SHOOTER_BRICK_BULLET, "SHOOTER_BRICK_BULLET mismatch");
_Static_assert(SHOOTER_BULLET_BRICK == LOGIC_SHOOTER_BULLET_BRICK, "SHOOTER_BULLET_BRICK mismatch");
_Static_assert(SHOOTER_EMPTY_BULLET == LOGIC_SHOOTER_EMPTY_BULLET, "SHOOTER_EMPTY_BULLET mismatch");
_Static_assert(SHOOTER_BULLET_EMPTY == LOGIC_SHOOTER_BULLET_EMPTY, "SHOOTER_BULLET_EMPTY mismatch");
_Static_assert(SHOOTER_BULLET_BULLET == LOGIC_SHOOTER_BULLET_BULLET, "SHOOTER_BULLET_BULLET mismatch");
_Static_assert(SHOOTER_BRICK_TOP == LOGIC_SHOOTER_BRICK_TOP, "SHOOTER_BRICK_TOP mismatch");
_Static_assert(SHOOTER_BRICK_BOT == LOGIC_SHOOTER_BRICK_BOT, "SHOOTER_BRICK_BOT mismatch");

static const char *TAG = "GAME_SHOOTER";

#define SHOOTER_COL_REWARD  1U
#define SHOOTER_LEVEL_BONUS 5U
#define SHOOTER_BULLET_MS   150U

static uint32_t shooter_period_for_level(uint32_t level)
{
    uint32_t base = 1000U;
    if (level >= 14U) base = 200U;
    else if (level >= 12U) base = 250U;
    else if (level >= 10U) base = 300U;
    else if (level >= 8U)  base = 400U;
    else if (level >= 6U)  base = 600U;
    else if (level >= 4U)  base = 800U;

    if (app_get_difficulty() == GAME_DIFF_EASY) {
        return base + 120U;
    }
    if (app_get_difficulty() == GAME_DIFF_HARD && base > 180U) {
        return base - 60U;
    }
    return base;
}

static uint32_t shooter_level_for_score(uint32_t score)
{
    return score / 5U;
}

static void shooter_translate_lanes(shooter_game_t *g)
{
    for (int i = 1; i < (int)ARCADE_FIELD_COLS; i++) {
        g->top_lane[i] = logic_shooter_pack_cell(g->all_lane[0][i], g->all_lane[1][i]);
        g->bot_lane[i] = logic_shooter_pack_cell(g->all_lane[2][i], g->all_lane[3][i]);
    }
}

static void shooter_pick_wave_col(uint8_t new_col[4])
{
    static const uint8_t k_wave_patterns[10][4] = {
        {SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK},
        {SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK},
        {SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK},
        {SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY},
        {SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY, SHOOTER_CELL_EMPTY},
        {SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY},
        {SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY, SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK},
        {SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY},
        {SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK, SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK},
        {SHOOTER_CELL_EMPTY, SHOOTER_CELL_EMPTY, SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK},
    };
    uint32_t item = esp_random() % 10U;
    memcpy(new_col, k_wave_patterns[item], 4U);
}

static void shooter_start_game(void)
{
    shooter_game_t *g = &g_app.game.shooter;
    memset(g, 0, sizeof(*g));
    g->all_lane[1][0] = SHOOTER_CELL_PLAYER;
    memset(g->top_lane, SHOOTER_SPACE, sizeof(g->top_lane));
    memset(g->bot_lane, SHOOTER_SPACE, sizeof(g->bot_lane));
    g->top_lane[0] = SHOOTER_CAR_BOT;
    g->state = SHOOTER_STATE_PLAYING;
    shooter_translate_lanes(g);

    app_record_game_start();
    app_mark_screen_enter();
    app_timer_start_periodic(g_shooter_bullet_timer, SHOOTER_BULLET_MS, GAME_MODE_SHOOTER);
    app_timer_start_periodic(g_shooter_wave_timer, shooter_period_for_level(0U),
                             GAME_MODE_SHOOTER);
    ESP_LOGI(TAG, "Brick Shooter started!");
}

static void shooter_enter(void)
{
    app_timer_stop_checked(g_shooter_bullet_timer);
    app_timer_stop_checked(g_shooter_wave_timer);

    memset(&g_app.game.shooter, 0, sizeof(g_app.game.shooter));
    g_app.game.shooter.state = SHOOTER_STATE_START;
    app_mark_screen_enter();
}

static void shooter_stop(void)
{
    app_timer_stop_checked(g_shooter_bullet_timer);
    app_timer_stop_checked(g_shooter_wave_timer);
}

static void shooter_on_input(const user_input_msg_t *msg)
{
    shooter_game_t *g = &g_app.game.shooter;

    if (g->state != SHOOTER_STATE_PLAYING) {
        shooter_start_game();
        return;
    }

    if (msg->action == BTN_ACT_0) {
        if (g->top_lane[0] == SHOOTER_CAR_BOT) {
            g->top_lane[0] = SHOOTER_CAR_TOP;
            g->all_lane[0][0] = SHOOTER_CELL_PLAYER;
            g->all_lane[1][0] = SHOOTER_CELL_EMPTY;
        } else if (g->bot_lane[0] == SHOOTER_CAR_TOP && g->top_lane[0] == SHOOTER_SPACE) {
            g->top_lane[0] = SHOOTER_CAR_BOT;
            g->bot_lane[0] = SHOOTER_SPACE;
            g->all_lane[1][0] = SHOOTER_CELL_PLAYER;
            g->all_lane[2][0] = SHOOTER_CELL_EMPTY;
        } else if (g->bot_lane[0] == SHOOTER_CAR_BOT) {
            g->bot_lane[0] = SHOOTER_CAR_TOP;
            g->all_lane[2][0] = SHOOTER_CELL_PLAYER;
            g->all_lane[3][0] = SHOOTER_CELL_EMPTY;
        }
    } else if (msg->action == BTN_ACT_1) {
        if (g->top_lane[0] == SHOOTER_CAR_TOP) {
            g->top_lane[0] = SHOOTER_CAR_BOT;
            g->all_lane[0][0] = SHOOTER_CELL_EMPTY;
            g->all_lane[1][0] = SHOOTER_CELL_PLAYER;
        } else if (g->top_lane[0] == SHOOTER_CAR_BOT && g->bot_lane[0] == SHOOTER_SPACE) {
            g->top_lane[0] = SHOOTER_SPACE;
            g->bot_lane[0] = SHOOTER_CAR_TOP;
            g->all_lane[1][0] = SHOOTER_CELL_EMPTY;
            g->all_lane[2][0] = SHOOTER_CELL_PLAYER;
        } else if (g->bot_lane[0] == SHOOTER_CAR_TOP) {
            g->bot_lane[0] = SHOOTER_CAR_BOT;
            g->all_lane[2][0] = SHOOTER_CELL_EMPTY;
            g->all_lane[3][0] = SHOOTER_CELL_PLAYER;
        }
    } else if (msg->action == BTN_ACT_2) {
        int lane = -1;
        if (g->top_lane[0] == SHOOTER_CAR_TOP)      lane = 0;
        else if (g->top_lane[0] == SHOOTER_CAR_BOT) lane = 1;
        else if (g->bot_lane[0] == SHOOTER_CAR_TOP) lane = 2;
        else if (g->bot_lane[0] == SHOOTER_CAR_BOT) lane = 3;

        if (lane >= 0 && g->all_lane[lane][1] == SHOOTER_CELL_EMPTY) {
            g->all_lane[lane][1] = SHOOTER_CELL_BULLET;
            shooter_translate_lanes(g);
            app_play_sfx(SFX_SHOOT);
        }
    }
}

static void shooter_clear_full_columns(shooter_game_t *g)
{
    bool level_changed = false;

    for (int j = (int)ARCADE_FIELD_COLS - 1; j >= 1; j--) {
        if (g->all_lane[0][j] == SHOOTER_CELL_BRICK &&
            g->all_lane[1][j] == SHOOTER_CELL_BRICK &&
            g->all_lane[2][j] == SHOOTER_CELL_BRICK &&
            g->all_lane[3][j] == SHOOTER_CELL_BRICK) {
            for (int i = 0; i < 4; i++) {
                for (int k = j; k > 1; k--) {
                    g->all_lane[i][k] = g->all_lane[i][k - 1];
                }
                g->all_lane[i][1] = SHOOTER_CELL_EMPTY;
            }
            g->score++;
            uint32_t earned = SHOOTER_COL_REWARD;
            uint32_t nl = shooter_level_for_score(g->score);
            if (nl > g->level) {
                earned += (nl - g->level) * SHOOTER_LEVEL_BONUS;
                g->level = nl;
                level_changed = true;
            }
            g->money += earned;
            app_wallet_add(earned);
            meta_on_stat_progress(ACH_SHOOTER_10, g->score);
            meta_quest_add(QUEST_SHOOTER_COLS, 1U);
        }
    }

    if (level_changed) {
        app_play_sfx(SFX_LEVEL_UP);
        app_timer_set_period_checked(g_shooter_wave_timer, shooter_period_for_level(g->level));
    }
}

static void shooter_step_bullets(shooter_game_t *g)
{
    shooter_clear_full_columns(g);

    for (int i = 0; i < 4; i++) {
        if (g->all_lane[i][ARCADE_FIELD_COLS - 1U] == SHOOTER_CELL_BULLET) {
            g->all_lane[i][ARCADE_FIELD_COLS - 1U] = SHOOTER_CELL_EMPTY;
        }
        for (int j = (int)ARCADE_FIELD_COLS - 1; j > 1; j--) {
            if (g->all_lane[i][j - 1] == SHOOTER_CELL_BULLET) {
                if (g->all_lane[i][j] == SHOOTER_CELL_EMPTY) {
                    g->all_lane[i][j - 1] = SHOOTER_CELL_EMPTY;
                    g->all_lane[i][j] = SHOOTER_CELL_BULLET;
                } else if (g->all_lane[i][j] == SHOOTER_CELL_BRICK) {
                    g->all_lane[i][j - 1] = SHOOTER_CELL_BRICK;
                }
            }
        }
    }

    shooter_translate_lanes(g);
}

static void shooter_step_wave(shooter_game_t *g)
{
    shooter_clear_full_columns(g);

    if (g->all_lane[0][1] == SHOOTER_CELL_BRICK || g->all_lane[1][1] == SHOOTER_CELL_BRICK ||
        g->all_lane[2][1] == SHOOTER_CELL_BRICK || g->all_lane[3][1] == SHOOTER_CELL_BRICK) {
        if (app_try_consume_extra_life()) {
            /* Clear columns 1..4 as an extra-life emergency bomb */
            for (int i = 0; i < 4; i++) {
                for (int c = 1; c <= 4; c++) {
                    g->all_lane[i][c] = SHOOTER_CELL_EMPTY;
                }
            }
            shooter_translate_lanes(g);
            app_play_sfx(SFX_WIN);
            return;
        }
        g->state = SHOOTER_STATE_END;
        shooter_stop();
        app_record_score(2U, g->score, false);
        app_arm_end_lockout();
        app_play_sfx(SFX_GAME_OVER);
        ESP_LOGI(TAG, "Game Over! Score=%lu", (unsigned long)g->score);
        return;
    }

    uint8_t new_col[4];
    shooter_pick_wave_col(new_col);

    for (int i = 0; i < 4; i++) {
        for (int j = (int)ARCADE_FIELD_COLS - 1; j > 0; j--) {
            uint8_t temp = g->all_lane[i][j];
            g->all_lane[i][j] = new_col[i];
            if (temp == SHOOTER_CELL_BULLET && new_col[i] == SHOOTER_CELL_BRICK) {
                new_col[i] = SHOOTER_CELL_BRICK;
            } else {
                new_col[i] = temp;
            }
        }
    }
    shooter_translate_lanes(g);
}

static void shooter_on_timer(timer_evt_type_t evt)
{
    shooter_game_t *g = &g_app.game.shooter;
    if (g->state != SHOOTER_STATE_PLAYING) {
        return;
    }

    if (evt == TIMER_EVT_SHOOTER_BULLET) {
        shooter_step_bullets(g);
    } else if (evt == TIMER_EVT_SHOOTER_WAVE) {
        shooter_step_wave(g);
    }
}

static void shooter_render(lcd_frame_t *frame)
{
    const shooter_game_t *snap = &g_app.game.shooter;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
    char tmp[32];

    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case SHOOTER_STATE_START:
        memcpy(row0, " BRICK SHOOTER  ", LCD_COLS);
        if (g_app.save.high_scores[2] > 0U) {
            snprintf(tmp, sizeof(tmp), "BEST:%-4lu   [GO]",
                     (unsigned long)(g_app.save.high_scores[2] % 10000U));
            memcpy(row1, tmp, LCD_COLS);
        } else {
            memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
        }
        break;

    case SHOOTER_STATE_PLAYING:
        for (int i = 0; i < (int)ARCADE_FIELD_COLS; i++) {
            row0[i] = snap->top_lane[i];
            row1[i] = snap->bot_lane[i];
        }
        logic_hud_draw_level(row0, SYM_HIDDEN, snap->level);
        logic_hud_draw_money(row1, snap->money);
        break;

    case SHOOTER_STATE_END:
        snprintf(tmp, sizeof(tmp), "GAME OVER  LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        logic_format_earned_retry(snap->money, row1);
        break;
    }
}

const game_ops_t g_shooter_ops = {
    .menu_title = "3.BRICK SHOOTER",
    .pack = SYM_PACK_SHOOTER,
    .enter = shooter_enter,
    .stop = shooter_stop,
    .on_input = shooter_on_input,
    .on_timer = shooter_on_timer,
    .render = shooter_render,
};
