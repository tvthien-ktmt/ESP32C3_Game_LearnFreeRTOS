#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

static const char *TAG = "GAME_RHYTHM";

#define RHY_HIT_COL       1U
#define RHY_SPAWN_COL     9U
#define RHY_LEVEL_REWARD  15U
#define RHY_COIN_BASE     3U
#define RHY_TICK_BASE_MS  220U
#define RHY_TICK_MIN_MS   130U

static uint32_t rhythm_period_for_level(uint32_t level)
{
    return logic_scale_period_ms(RHY_TICK_BASE_MS, RHY_TICK_MIN_MS, 15U,
                                 level, app_get_difficulty());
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

static void rhythm_start_round(uint32_t level, uint32_t money, uint8_t start_lives)
{
    rhythm_game_t *g = &g_app.game.rhythm;
    memset(g, 0, sizeof(*g));
    g->state = RHYTHM_STATE_PLAYING;
    g->level = level;
    g->money = money;
    g->lives = start_lives;
    g->beats_target = rhythm_target_for_level(level);
    g->spawn_cd = 1U;

    app_mark_screen_enter();
    app_timer_stop_checked(g_phase_timer);
    app_arcade_timer_start(rhythm_period_for_level(level), GAME_MODE_RHYTHM);
    ESP_LOGI(TAG, "Rhythm Beat Level %lu started!", (unsigned long)level);
}

static void rhythm_enter(void)
{
    app_arcade_timer_stop();
    app_timer_stop_checked(g_phase_timer);

    memset(&g_app.game.rhythm, 0, sizeof(g_app.game.rhythm));
    g_app.game.rhythm.state = RHYTHM_STATE_START;
    g_app.game.rhythm.level = 1U;
    g_app.game.rhythm.lives = 3U;
    app_mark_screen_enter();
}

static void rhythm_stop(void)
{
    app_arcade_timer_stop();
    app_timer_stop_checked(g_phase_timer);
}

static void rhythm_on_input(const user_input_msg_t *msg)
{
    rhythm_game_t *g = &g_app.game.rhythm;

    if (g->state == RHYTHM_STATE_START || g->state == RHYTHM_STATE_END) {
        app_record_game_start();
        uint8_t lives = app_try_consume_extra_life() ? 4U : 3U;
        rhythm_start_round(1U, 0U, lives);
        return;
    }
    if (g->state != RHYTHM_STATE_PLAYING) {
        return;
    }

    uint8_t lane = 0xFFU;
    if (msg->action == BTN_ACT_0)      lane = 0U;
    else if (msg->action == BTN_ACT_1) lane = 1U;
    else if (msg->action == BTN_ACT_2) lane = 2U;
    if (lane >= 3U) {
        return;
    }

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
        meta_on_stat_progress(ACH_RHYTHM_30, g->combo);
        meta_quest_add(QUEST_RHYTHM_BEATS, 1U);
        if (kind == 2U) {
            uint32_t coin = RHY_COIN_BASE * rhythm_combo_mult(g->combo);
            g->money += coin;
            app_wallet_add(coin);
            app_play_sfx(SFX_COIN);
        } else {
            app_play_sfx(SFX_HIT);
        }

        if (g->beats_done >= g->beats_target) {
            g->state = RHYTHM_STATE_ROUND_WIN;
            g->last_reward = RHY_LEVEL_REWARD;
            g->money += RHY_LEVEL_REWARD;
            app_wallet_add(RHY_LEVEL_REWARD);
            app_record_score(6U, g->level, true);
            app_arcade_timer_stop();
            app_play_sfx(SFX_LEVEL_UP);
            app_timer_start_oneshot(g_phase_timer, 1500U, GAME_MODE_RHYTHM);
        }
    } else {
        g->combo = 0U;
        if (g->lives > 0U) {
            g->lives--;
        }
        if (g->lives == 0U) {
            g->state = RHYTHM_STATE_END;
            app_arcade_timer_stop();
            app_record_score(6U, g->level, false);
            app_arm_end_lockout();
            app_play_sfx(SFX_GAME_OVER);
        } else {
            app_play_sfx(SFX_CLICK);
        }
    }
}

static void rhythm_on_timer(timer_evt_type_t evt)
{
    rhythm_game_t *g = &g_app.game.rhythm;

    if (evt == TIMER_EVT_PHASE_DONE) {
        if (g->state == RHYTHM_STATE_ROUND_WIN) {
            rhythm_start_round(g->level + 1U, g->money, g->lives > 3U ? g->lives : 3U);
        }
        return;
    }

    if (evt != TIMER_EVT_ARCADE_TICK || g->state != RHYTHM_STATE_PLAYING) {
        return;
    }

    bool missed = false;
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
            app_arcade_timer_stop();
            app_record_score(6U, g->level, false);
            app_arm_end_lockout();
            app_play_sfx(SFX_GAME_OVER);
            return;
        }
        app_play_sfx(SFX_CLICK);
    }

    if (g->spawn_cd > 0U) {
        g->spawn_cd--;
    } else {
        uint8_t lane = (uint8_t)(esp_random() % 3U);
        uint8_t kind = ((esp_random() % 5U) == 0U) ? 2U : 1U;
        g->notes[lane][RHY_SPAWN_COL] = kind;
        g->spawn_cd = (g->level >= 4U) ? 1U : (1U + (uint8_t)(esp_random() % 2U));
    }
}

static void rhythm_render(lcd_frame_t *frame)
{
    const rhythm_game_t *snap = &g_app.game.rhythm;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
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
        logic_format_money_4cols(snap->money, &row1[12]);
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
        logic_format_earned_retry(snap->money, row1);
        break;
    }
}

const game_ops_t g_rhythm_ops = {
    .menu_title = "7.RHYTHM BEAT",
    .pack = SYM_PACK_RHYTHM,
    .enter = rhythm_enter,
    .stop = rhythm_stop,
    .on_input = rhythm_on_input,
    .on_timer = rhythm_on_timer,
    .render = rhythm_render,
};
