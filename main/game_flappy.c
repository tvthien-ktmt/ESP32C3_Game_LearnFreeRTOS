#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

static const char *TAG = "GAME_FLAPPY";

#define FLAP_BIRD_COL        1U
#define FLAP_PIPE_REWARD     1U
#define FLAP_COIN_REWARD     3U
#define FLAP_LEVEL_BONUS     10U
#define FLAP_PIPES_PER_LEVEL 5U
#define FLAP_TICK_BASE_MS    220U
#define FLAP_TICK_MIN_MS     130U

static uint32_t flappy_period_for_level(uint32_t level)
{
    return logic_scale_period_ms(FLAP_TICK_BASE_MS, FLAP_TICK_MIN_MS, 15U,
                                 level, app_get_difficulty());
}

static void flappy_start_game(void)
{
    flappy_game_t *g = &g_app.game.flappy;
    memset(g, 0, sizeof(*g));
    g->state = FLAPPY_STATE_PLAYING;
    g->level = 1U;
    g->bird_y = 1U;
    g->pipe_cd = 4U;

    app_record_game_start();
    app_mark_screen_enter();
    app_arcade_timer_start(flappy_period_for_level(1U), GAME_MODE_FLAPPY);
    ESP_LOGI(TAG, "Flappy Cave started!");
}

static void flappy_enter(void)
{
    app_arcade_timer_stop();
    memset(&g_app.game.flappy, 0, sizeof(g_app.game.flappy));
    g_app.game.flappy.state = FLAPPY_STATE_START;
    g_app.game.flappy.level = 1U;
    g_app.game.flappy.bird_y = 1U;
    app_mark_screen_enter();
}

static void flappy_stop(void)
{
    app_arcade_timer_stop();
}

static bool flappy_check_bird_cell(flappy_game_t *g, sfx_id_t *out_sfx)
{
    uint8_t cell = g->cols[g->bird_y][FLAP_BIRD_COL];
    if (cell == FLAPPY_CELL_PIPE) {
        if (app_try_consume_shield()) {
            g->cols[g->bird_y][FLAP_BIRD_COL] = FLAPPY_CELL_EMPTY;
            *out_sfx = SFX_HIT;
            return false;
        }
        g->state = FLAPPY_STATE_END;
        app_arcade_timer_stop();
        app_record_score(7U, g->pipes_passed, false);
        app_arm_end_lockout();
        app_play_sfx(SFX_GAME_OVER);
        return true;
    }
    if (cell == FLAPPY_CELL_COIN) {
        g->cols[g->bird_y][FLAP_BIRD_COL] = FLAPPY_CELL_EMPTY;
        g->money += FLAP_COIN_REWARD;
        app_wallet_add(FLAP_COIN_REWARD);
        *out_sfx = SFX_COIN;
    }
    return false;
}

static void flappy_on_input(const user_input_msg_t *msg)
{
    flappy_game_t *g = &g_app.game.flappy;

    if (g->state != FLAPPY_STATE_PLAYING) {
        flappy_start_game();
        return;
    }

    bool moved = false;
    sfx_id_t sfx = SFX_NONE;

    if (msg->action == BTN_ACT_0 || msg->action == BTN_ACT_2) {
        if (g->bird_y > 0U) {
            g->bird_y--;
        }
        g->grav_div = 0U;
        sfx = SFX_JUMP;
        moved = true;
    } else if (msg->action == BTN_ACT_1) {
        if (g->bird_y < 3U) {
            g->bird_y++;
        }
        g->grav_div = 0U;
        sfx = SFX_CLICK;
        moved = true;
    }

    if (moved) {
        if (flappy_check_bird_cell(g, &sfx)) {
            return;
        }
        if (sfx != SFX_NONE) {
            app_play_sfx(sfx);
        }
    }
}

static void flappy_on_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    flappy_game_t *g = &g_app.game.flappy;
    if (g->state != FLAPPY_STATE_PLAYING) {
        return;
    }

    sfx_id_t sfx = SFX_NONE;

    g->grav_div++;
    if (g->grav_div >= 2U) {
        g->grav_div = 0U;
        if (g->bird_y < 3U) {
            g->bird_y++;
        }
    }

    if (flappy_check_bird_cell(g, &sfx)) {
        return;
    }

    bool had_pipe_at_bird = false;
    for (int y = 0; y < 4; y++) {
        if (g->cols[y][FLAP_BIRD_COL] == FLAPPY_CELL_PIPE) {
            had_pipe_at_bird = true;
        }
    }

    for (int y = 0; y < 4; y++) {
        for (int c = 0; c < (int)ARCADE_FIELD_COLS - 1; c++) {
            g->cols[y][c] = g->cols[y][c + 1];
        }
        g->cols[y][ARCADE_FIELD_COLS - 1U] = FLAPPY_CELL_EMPTY;
    }

    if (g->pipe_cd > 0U) {
        g->pipe_cd--;
    } else {
        uint8_t gap_top = (uint8_t)(esp_random() % 3U);
        for (uint8_t y = 0; y < 4U; y++) {
            if (y != gap_top && y != gap_top + 1U) {
                g->cols[y][ARCADE_FIELD_COLS - 1U] = FLAPPY_CELL_PIPE;
            }
        }
        if ((esp_random() % 2U) == 0U) {
            uint8_t coin_y = gap_top + (uint8_t)(esp_random() % 2U);
            g->cols[coin_y][ARCADE_FIELD_COLS - 1U] = FLAPPY_CELL_COIN;
        }
        g->pipe_cd = 3U;
    }

    if (flappy_check_bird_cell(g, &sfx)) {
        return;
    }

    if (had_pipe_at_bird) {
        g->pipes_passed++;
        meta_on_stat_progress(ACH_FLAPPY_10, g->pipes_passed);
        meta_quest_add(QUEST_FLAPPY_PIPES, 1U);
        uint32_t earned = FLAP_PIPE_REWARD;
        uint32_t nl = 1U + (g->pipes_passed / FLAP_PIPES_PER_LEVEL);
        if (nl > g->level) {
            g->level = nl;
            earned += FLAP_LEVEL_BONUS;
            app_arcade_timer_set_period(flappy_period_for_level(nl));
            sfx = SFX_LEVEL_UP;
        }
        g->money += earned;
        app_wallet_add(earned);
    }

    if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }
}

static uint8_t flappy_pack_cell(uint8_t top, uint8_t bot)
{
    if (top == FLAPPY_CELL_PIPE && bot == FLAPPY_CELL_PIPE) return FLAP_PIPE_BOTH;
    if (top == FLAPPY_CELL_PIPE)                            return FLAP_PIPE_TOP;
    if (bot == FLAPPY_CELL_PIPE)                            return FLAP_PIPE_BOT;
    if (top == FLAPPY_CELL_COIN)                            return FLAP_COIN_TOP;
    if (bot == FLAPPY_CELL_COIN)                            return FLAP_COIN_BOT;
    return SYM_EMPTY;
}

static void flappy_render(lcd_frame_t *frame)
{
    const flappy_game_t *snap = &g_app.game.flappy;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
    char tmp[24];

    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case FLAPPY_STATE_START:
        memcpy(row0, "  FLAPPY CAVE   ", LCD_COLS);
        memcpy(row1, "0/2:UP  1:DOWN  ", LCD_COLS);
        break;

    case FLAPPY_STATE_PLAYING: {
        for (int c = 0; c < (int)ARCADE_FIELD_COLS; c++) {
            row0[c] = flappy_pack_cell(snap->cols[0][c], snap->cols[1][c]);
            row1[c] = flappy_pack_cell(snap->cols[2][c], snap->cols[3][c]);
        }

        const bool pro = (app_get_skin_for_game(GAME_MODE_FLAPPY) > 0U);
        const bool is_top_half = ((snap->bird_y & 1U) == 0U);
        const uint8_t *bird_glyph = is_top_half
                                        ? (pro ? GLYPH_SKIN_BIRD_TOP : GLYPH_FLAP_BIRD_TOP)
                                        : (pro ? GLYPH_SKIN_BIRD_BOT : GLYPH_FLAP_BIRD_BOT);
        uint8_t other_y = (uint8_t)(snap->bird_y ^ 1U);
        uint8_t other_cell = snap->cols[other_y][FLAP_BIRD_COL];
        const uint8_t *overlay = NULL;
        if (other_cell == FLAPPY_CELL_PIPE) {
            overlay = is_top_half ? GLYPH_FLAP_PIPE_BOT : GLYPH_FLAP_PIPE_TOP;
        } else if (other_cell == FLAPPY_CELL_COIN) {
            overlay = is_top_half ? GLYPH_RUSH_COIN_BOT : GLYPH_RUSH_COIN_TOP;
        }

        frame->dyn.has_dyn_glyph = true;
        frame->dyn.dyn_slot = FLAP_BIRD_DYN;
        logic_compose_glyph_or(bird_glyph, overlay, frame->dyn.dyn_bitmap);

        if (snap->bird_y < 2U) {
            row0[FLAP_BIRD_COL] = FLAP_BIRD_DYN;
        } else {
            row1[FLAP_BIRD_COL] = FLAP_BIRD_DYN;
        }

        logic_hud_draw_level(row0, FLAP_WALL, snap->level);
        logic_hud_draw_money(row1, snap->money);
        break;
    }

    case FLAPPY_STATE_END:
        snprintf(tmp, sizeof(tmp), "PIPE HIT!  LV%02u ", (unsigned)(snap->level % 100U));
        memcpy(row0, tmp, LCD_COLS);
        logic_format_earned_retry(snap->money, row1);
        break;
    }
}

const game_ops_t g_flappy_ops = {
    .menu_title = "8.FLAPPY CAVE",
    .pack = SYM_PACK_FLAPPY,
    .enter = flappy_enter,
    .stop = flappy_stop,
    .on_input = flappy_on_input,
    .on_timer = flappy_on_timer,
    .render = flappy_render,
};
