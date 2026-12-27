#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

static const char *TAG = "GAME_DINO";

#define DINO_COL             1U
#define DINO_STEPS_PER_LEVEL 20U
#define DINO_LEVEL_REWARD    10U
#define DINO_COIN_REWARD     2U
#define DINO_TICK_BASE_MS    220U
#define DINO_TICK_MIN_MS     130U

static uint32_t dino_period_for_level(uint32_t level)
{
    return logic_scale_period_ms(DINO_TICK_BASE_MS, DINO_TICK_MIN_MS, 15U,
                                 level, app_get_difficulty());
}

static void dino_start_game(void)
{
    dino_game_t *g = &g_app.game.dino;
    memset(g, 0, sizeof(*g));
    g->state = DINO_STATE_PLAYING;
    g->level = 1U;
    g->dino_row = 1U;
    g->spawn_cd = 4U;

    app_record_game_start();
    app_mark_screen_enter();
    app_arcade_timer_start(dino_period_for_level(1U), GAME_MODE_DINO);
    ESP_LOGI(TAG, "Dino Run started!");
}

static void dino_enter(void)
{
    app_arcade_timer_stop();
    memset(&g_app.game.dino, 0, sizeof(g_app.game.dino));
    g_app.game.dino.state = DINO_STATE_START;
    g_app.game.dino.level = 1U;
    g_app.game.dino.dino_row = 1U;
    app_mark_screen_enter();
}

static void dino_stop(void)
{
    app_arcade_timer_stop();
}

static void dino_on_input(const user_input_msg_t *msg)
{
    dino_game_t *g = &g_app.game.dino;

    if (g->state != DINO_STATE_PLAYING) {
        dino_start_game();
        return;
    }

    if (msg->action == BTN_ACT_0) {
        if (g->dino_row == 1U) {
            g->dino_row = 0U;
            g->air_ticks = 3U; /* 3 full ticks in sky (decremented post-collision) */
            g->duck_ticks = 0U;
            app_play_sfx(SFX_JUMP);
        }
    } else if (msg->action == BTN_ACT_1) {
        if (g->dino_row == 0U) {
            g->dino_row = 1U;
            g->air_ticks = 0U;
        }
        g->duck_ticks = 3U;
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        if (g->dash_cd == 0U && g->dash_ticks == 0U) {
            g->dash_ticks = 3U; /* 3 full ticks invincible */
            g->dash_cd = 15U;
            app_play_sfx(SFX_SHOOT);
        }
    }
}

static void dino_on_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    dino_game_t *g = &g_app.game.dino;
    if (g->state != DINO_STATE_PLAYING) {
        return;
    }

    sfx_id_t sfx = SFX_NONE;
    g->step_frame ^= 1U;
    g->distance++;
    meta_on_stat_progress(ACH_DINO_500, g->distance);
    meta_quest_add(QUEST_DINO_STEPS, 1U);

    for (int i = 0; i < DINO_TRACK_COLS - 1; i++) {
        g->sky_obs[i] = g->sky_obs[i + 1];
        g->gnd_obs[i] = g->gnd_obs[i + 1];
    }
    g->sky_obs[DINO_TRACK_COLS - 1] = DINO_SKY_EMPTY;
    g->gnd_obs[DINO_TRACK_COLS - 1] = DINO_GND_EMPTY;

    if (g->spawn_cd > 0U) {
        g->spawn_cd--;
    } else {
        uint32_t r = esp_random() % 11U;
        if (r < 3U) {
            g->gnd_obs[DINO_TRACK_COLS - 1] = DINO_GND_CACTUS1;
            g->spawn_cd = 3U + (uint8_t)(esp_random() % 2U);
        } else if (r < 5U) {
            g->gnd_obs[DINO_TRACK_COLS - 1] = DINO_GND_CACTUS2;
            g->spawn_cd = 4U;
        } else if (r < 7U) {
            /* Low-flying bird: must duck or jump */
            g->gnd_obs[DINO_TRACK_COLS - 1] = DINO_GND_LOW_BIRD;
            g->spawn_cd = 3U + (uint8_t)(esp_random() % 2U);
        } else if (r < 9U) {
            g->sky_obs[DINO_TRACK_COLS - 1] = DINO_SKY_BIRD;
            g->spawn_cd = 3U;
        } else if (r == 9U) {
            g->sky_obs[DINO_TRACK_COLS - 1] = DINO_SKY_COIN;
            g->spawn_cd = 2U;
        } else {
            g->gnd_obs[DINO_TRACK_COLS - 1] = DINO_GND_COIN;
            g->spawn_cd = 2U;
        }
    }

    /* Coin collection */
    if (g->dino_row == 0U && g->sky_obs[DINO_COL] == DINO_SKY_COIN) {
        g->sky_obs[DINO_COL] = DINO_SKY_EMPTY;
        g->money += DINO_COIN_REWARD;
        app_wallet_add(DINO_COIN_REWARD);
        sfx = SFX_COIN;
    } else if (g->dino_row == 1U && g->gnd_obs[DINO_COL] == DINO_GND_COIN) {
        g->gnd_obs[DINO_COL] = DINO_GND_EMPTY;
        g->money += DINO_COIN_REWARD;
        app_wallet_add(DINO_COIN_REWARD);
        sfx = SFX_COIN;
    }

    /* Ducking under a low bird awards +$1 style bonus */
    if (g->dino_row == 1U && g->duck_ticks > 0U &&
        g->gnd_obs[DINO_COL] == DINO_GND_LOW_BIRD) {
        g->money += 1U;
        app_wallet_add(1U);
        sfx = SFX_COIN;
    }

    /* Collision check (skipped while dashing) */
    bool hit = false;
    if (g->dash_ticks == 0U) {
        if (g->dino_row == 0U && g->sky_obs[DINO_COL] == DINO_SKY_BIRD) {
            hit = true;
        } else if (g->dino_row == 1U) {
            uint8_t gcell = g->gnd_obs[DINO_COL];
            if (gcell == DINO_GND_CACTUS1 || gcell == DINO_GND_CACTUS2 ||
                (gcell == DINO_GND_LOW_BIRD && g->duck_ticks == 0U)) {
                hit = true;
            }
        }
    }

    if (hit && app_try_consume_shield()) {
        g->dash_ticks = 3U;
        hit = false;
        sfx = SFX_HIT;
    }

    if (hit) {
        g->state = DINO_STATE_END;
        app_arcade_timer_stop();
        app_record_score(3U, g->distance, false);
        app_arm_end_lockout();
        app_play_sfx(SFX_GAME_OVER);
        ESP_LOGI(TAG, "Dino crashed at dist=%lu!", (unsigned long)g->distance);
        return;
    }

    /* Decrement timed states after collision check so durations match nominal ticks */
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

    uint32_t nl = 1U + (g->distance / DINO_STEPS_PER_LEVEL);
    if (nl > g->level) {
        g->level = nl;
        g->money += DINO_LEVEL_REWARD;
        app_wallet_add(DINO_LEVEL_REWARD);
        app_arcade_timer_set_period(dino_period_for_level(nl));
        sfx = SFX_LEVEL_UP;
    }

    if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }
}

static void dino_render(lcd_frame_t *frame)
{
    const dino_game_t *snap = &g_app.game.dino;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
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
            if (snap->sky_obs[i] == DINO_SKY_BIRD) {
                row0[i] = DINO_SYM_BIRD;
            } else if (snap->sky_obs[i] == DINO_SKY_COIN) {
                row0[i] = SYM_SCORE_ICON;
            }

            if (snap->gnd_obs[i] == DINO_GND_CACTUS1) {
                row1[i] = DINO_SYM_CACTUS_1;
            } else if (snap->gnd_obs[i] == DINO_GND_CACTUS2) {
                row1[i] = DINO_SYM_CACTUS_2;
            } else if (snap->gnd_obs[i] == DINO_GND_COIN) {
                row1[i] = SYM_SCORE_ICON;
            } else if (snap->gnd_obs[i] == DINO_GND_LOW_BIRD) {
                row1[i] = DINO_SYM_BIRD;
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

        logic_format_money_4cols(snap->money, &row1[12]);
        break;

    case DINO_STATE_END:
        snprintf(tmp, sizeof(tmp), "DINO CRASH LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        logic_format_earned_retry(snap->money, row1);
        break;
    }
}

const game_ops_t g_dino_ops = {
    .menu_title = "4.DINO RUN",
    .pack = SYM_PACK_DINO,
    .enter = dino_enter,
    .stop = dino_stop,
    .on_input = dino_on_input,
    .on_timer = dino_on_timer,
    .render = dino_render,
};
