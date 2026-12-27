#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

static const char *TAG = "GAME_RUSH";

#define RUSH_STEPS_PER_LEVEL 25U
#define RUSH_LEVEL_REWARD    10U
#define RUSH_COIN_BASE       1U
#define RUSH_TICK_BASE_MS    200U
#define RUSH_TICK_MIN_MS     130U
#define RUSH_NITRO_MIN_MS    95U

static uint32_t rush_period_for_state(uint32_t level, bool nitro_active)
{
    uint32_t normal = logic_scale_period_ms(RUSH_TICK_BASE_MS, RUSH_TICK_MIN_MS, 15U,
                                            level, app_get_difficulty());
    if (nitro_active) {
        uint32_t fast = normal / 2U;
        return (fast < RUSH_NITRO_MIN_MS) ? RUSH_NITRO_MIN_MS : fast;
    }
    return normal;
}

static void rush_start_game(void)
{
    rush_game_t *g = &g_app.game.rush;
    memset(g, 0, sizeof(*g));
    g->state = RUSH_STATE_PLAYING;
    g->level = 1U;
    g->player_lane = 1U;
    g->last_safe_lane = 1U;
    g->spawn_cd = 3U;

    app_record_game_start();
    app_mark_screen_enter();
    app_arcade_timer_start(rush_period_for_state(1U, false), GAME_MODE_RUSH);
    ESP_LOGI(TAG, "Highway Rush started!");
}

static void rush_enter(void)
{
    app_arcade_timer_stop();
    memset(&g_app.game.rush, 0, sizeof(g_app.game.rush));
    g_app.game.rush.state = RUSH_STATE_START;
    g_app.game.rush.level = 1U;
    g_app.game.rush.player_lane = 1U;
    g_app.game.rush.last_safe_lane = 1U;
    app_mark_screen_enter();
}

static void rush_stop(void)
{
    app_arcade_timer_stop();
}

static bool rush_check_col0(rush_game_t *g, sfx_id_t *out_sfx)
{
    uint8_t cell = g->lanes[g->player_lane][0];
    if (cell == RUSH_CELL_ENEMY) {
        if (app_try_consume_shield()) {
            g->lanes[g->player_lane][0] = RUSH_CELL_EMPTY;
            *out_sfx = SFX_HIT;
            return false;
        }
        g->state = RUSH_STATE_END;
        app_arcade_timer_stop();
        app_record_score(5U, g->distance, false);
        app_arm_end_lockout();
        app_play_sfx(SFX_GAME_OVER);
        return true;
    }
    if (cell == RUSH_CELL_COIN) {
        g->lanes[g->player_lane][0] = RUSH_CELL_EMPTY;
        uint32_t coin = (g->nitro_ticks > 0U) ? (RUSH_COIN_BASE * 2U) : RUSH_COIN_BASE;
        g->money += coin;
        app_wallet_add(coin);
        meta_quest_add(QUEST_RUSH_COINS, coin);
        *out_sfx = SFX_COIN;
    }
    return false;
}

static void rush_on_input(const user_input_msg_t *msg)
{
    rush_game_t *g = &g_app.game.rush;

    if (g->state != RUSH_STATE_PLAYING) {
        rush_start_game();
        return;
    }

    bool moved = false;
    sfx_id_t sfx = SFX_NONE;

    if (msg->action == BTN_ACT_0 && g->player_lane > 0U) {
        g->player_lane--;
        moved = true;
    } else if (msg->action == BTN_ACT_1 && g->player_lane < 3U) {
        g->player_lane++;
        moved = true;
    } else if (msg->action == BTN_ACT_2) {
        if (g->nitro_cd == 0U && g->nitro_ticks == 0U) {
            g->nitro_ticks = 12U;
            g->nitro_cd = 25U;
            app_arcade_timer_set_period(rush_period_for_state(g->level, true));
            sfx = SFX_SHOOT;
            moved = true;
        }
    }

    if (moved) {
        if (rush_check_col0(g, &sfx)) {
            return;
        }
        if (sfx != SFX_NONE) {
            app_play_sfx(sfx);
        }
    }
}

static void rush_on_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    rush_game_t *g = &g_app.game.rush;
    if (g->state != RUSH_STATE_PLAYING) {
        return;
    }

    bool period_changed = false;
    sfx_id_t sfx = SFX_NONE;

    if (g->nitro_ticks > 0U) {
        g->nitro_ticks--;
        if (g->nitro_ticks == 0U) {
            period_changed = true;
        }
    }
    if (g->nitro_cd > 0U) {
        g->nitro_cd--;
    }

    g->distance++;

    for (int lane = 0; lane < 4; lane++) {
        for (int col = 0; col < (int)ARCADE_FIELD_COLS - 1; col++) {
            g->lanes[lane][col] = g->lanes[lane][col + 1];
        }
        g->lanes[lane][ARCADE_FIELD_COLS - 1U] = RUSH_CELL_EMPTY;
    }

    if (g->spawn_cd > 0U) {
        g->spawn_cd--;
    } else {
        uint8_t safe_lane = logic_rush_next_safe_lane(g->last_safe_lane, esp_random());
        g->last_safe_lane = safe_lane;
        for (uint8_t lane = 0; lane < 4U; lane++) {
            if (lane != safe_lane && (esp_random() % 3U) != 0U) {
                g->lanes[lane][ARCADE_FIELD_COLS - 1U] = RUSH_CELL_ENEMY;
            }
        }
        uint8_t pair_lane = safe_lane ^ 1U;
        if (g->lanes[pair_lane][ARCADE_FIELD_COLS - 1U] == RUSH_CELL_EMPTY &&
            (esp_random() % 2U) == 0U) {
            g->lanes[safe_lane][ARCADE_FIELD_COLS - 1U] = RUSH_CELL_COIN;
        }
        g->spawn_cd = 2U + (uint8_t)(esp_random() % 2U);
    }

    if (rush_check_col0(g, &sfx)) {
        return;
    }

    uint32_t nl = 1U + (g->distance / RUSH_STEPS_PER_LEVEL);
    if (nl > g->level) {
        g->level = nl;
        g->money += RUSH_LEVEL_REWARD;
        app_wallet_add(RUSH_LEVEL_REWARD);
        period_changed = true;
        sfx = SFX_LEVEL_UP;
    }

    if (period_changed) {
        app_arcade_timer_set_period(rush_period_for_state(g->level, g->nitro_ticks > 0U));
    }
    if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }
}

static uint8_t rush_pack_pair(uint8_t top, uint8_t bot)
{
    if (top == RUSH_CELL_ENEMY && bot == RUSH_CELL_ENEMY) return RUSH_OBS_BOTH;
    if (top == RUSH_CELL_ENEMY)                           return RUSH_OBS_TOP;
    if (bot == RUSH_CELL_ENEMY)                           return RUSH_OBS_BOT;
    if (top == RUSH_CELL_COIN)                            return RUSH_COIN_TOP;
    if (bot == RUSH_CELL_COIN)                            return RUSH_COIN_BOT;
    return SYM_EMPTY;
}

static void rush_render(lcd_frame_t *frame)
{
    const rush_game_t *snap = &g_app.game.rush;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
    char tmp[24];

    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case RUSH_STATE_START:
        memcpy(row0, " HIGHWAY RUSH   ", LCD_COLS);
        memcpy(row1, "0:UP 1:DN 2:NITR", LCD_COLS);
        break;

    case RUSH_STATE_PLAYING: {
        for (int col = 1; col < (int)ARCADE_FIELD_COLS; col++) {
            row0[col] = rush_pack_pair(snap->lanes[0][col], snap->lanes[1][col]);
            row1[col] = rush_pack_pair(snap->lanes[2][col], snap->lanes[3][col]);
        }
        row0[0] = rush_pack_pair(snap->lanes[0][0], snap->lanes[1][0]);
        row1[0] = rush_pack_pair(snap->lanes[2][0], snap->lanes[3][0]);

        const bool pro = (app_get_skin_for_game(GAME_MODE_RUSH) > 0U);
        const bool is_top_half = ((snap->player_lane & 1U) == 0U);
        const uint8_t *car_glyph = is_top_half
                                       ? (pro ? GLYPH_SKIN_CAR_TOP : GLYPH_SHOOTER_CAR_TOP)
                                       : (pro ? GLYPH_SKIN_CAR_BOT : GLYPH_SHOOTER_CAR_BOT);
        uint8_t other_lane = (uint8_t)(snap->player_lane ^ 1U);
        uint8_t other_cell = snap->lanes[other_lane][0];
        const uint8_t *overlay = NULL;
        if (other_cell == RUSH_CELL_ENEMY) {
            overlay = is_top_half ? GLYPH_RUSH_OBS_BOT : GLYPH_RUSH_OBS_TOP;
        } else if (other_cell == RUSH_CELL_COIN) {
            overlay = is_top_half ? GLYPH_RUSH_COIN_BOT : GLYPH_RUSH_COIN_TOP;
        }

        frame->dyn.has_dyn_glyph = true;
        frame->dyn.dyn_slot = RUSH_CAR_DYN;
        logic_compose_glyph_or(car_glyph, overlay, frame->dyn.dyn_bitmap);

        if (snap->player_lane < 2U) {
            row0[0] = RUSH_CAR_DYN;
        } else {
            row1[0] = RUSH_CAR_DYN;
        }

        logic_hud_draw_level(row0, (snap->nitro_ticks > 0U) ? (uint8_t)'N' : RUSH_WALL,
                             snap->level);
        logic_hud_draw_money(row1, snap->money);
        break;
    }

    case RUSH_STATE_END:
        snprintf(tmp, sizeof(tmp), "CRASHED!   LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        logic_format_earned_retry(snap->money, row1);
        break;
    }
}

const game_ops_t g_rush_ops = {
    .menu_title = "6.HIGHWAY RUSH",
    .pack = SYM_PACK_RUSH,
    .enter = rush_enter,
    .stop = rush_stop,
    .on_input = rush_on_input,
    .on_timer = rush_on_timer,
    .render = rush_render,
};
