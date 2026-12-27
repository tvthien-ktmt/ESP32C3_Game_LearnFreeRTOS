#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

static const char *TAG = "GAME_MEMORY";

#define MEM_MAX_LEVEL       10U
#define MEM_ALL_CLEAR_BONUS 25U

static uint32_t mem_reward_for_level(uint32_t level)
{
    return level * 5U;
}

/* Base: Lv1-4 => 4s, Lv5-7 => 7s, Lv8-10 => 10s (per-key reset!) */
static uint32_t mem_timeout_for_level(uint32_t level)
{
    uint32_t base = (level <= 4U) ? 4U : ((level <= 7U) ? 7U : 10U);
    if (app_get_difficulty() == GAME_DIFF_EASY) {
        base += 2U;
    } else if (app_get_difficulty() == GAME_DIFF_HARD && base > 2U) {
        base -= 1U;
    }
    return base;
}

static uint8_t mem_seq_len_for_level(uint32_t level)
{
    uint32_t len = level + 2U;
    if (len > GAME_SEQ_LEN) {
        len = GAME_SEQ_LEN;
    }
    return (uint8_t)len;
}

static uint32_t mem_show_ms_for_level(uint8_t seq_len)
{
    return 1500U + ((uint32_t)seq_len * 350U);
}

static mem_symbol_t action_to_mem_sym(btn_action_t act)
{
    switch (act) {
    case BTN_ACT_0:
        return MEM_SYM_SQUARE;
    case BTN_ACT_1:
        return MEM_SYM_TRIANGLE;
    case BTN_ACT_2:
        return MEM_SYM_CROSS;
    case BTN_ACT_PAUSE:
    case BTN_ACT_EXIT_MENU:
    case BTN_ACT_INVALID:
    default:
        return MEM_SYM_NONE;
    }
}

static void mem_start_round(uint32_t level, uint32_t score, uint32_t money)
{
    uint8_t seq_len = mem_seq_len_for_level(level);
    uint32_t show_ms = mem_show_ms_for_level(seq_len);
    mem_game_t *g = &g_app.game.mem;

    g->state = MEM_STATE_SHOW;
    g->lose_reason = MEM_LOSE_NONE;
    g->level = level;
    g->score = score;
    g->money = money;
    g->last_reward = 0U;
    g->seq_len = seq_len;
    g->input_idx = 0U;
    g->last_user_sym = MEM_SYM_NONE;

    for (int i = 0; i < (int)GAME_SEQ_LEN; i++) {
        g->seq[i] = (mem_symbol_t)(esp_random() % 3U);
        g->revealed[i] = false;
    }

    ESP_LOGI(TAG, "Level %lu started (len=%u, show=%lums)",
             (unsigned long)level, seq_len, (unsigned long)show_ms);

    app_mark_screen_enter();
    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_start_oneshot(g_phase_timer, show_ms, GAME_MODE_MEMORY);
}

static void memory_enter(void)
{
    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_stop_checked(g_phase_timer);

    memset(&g_app.game.mem, 0, sizeof(g_app.game.mem));
    g_app.game.mem.state = MEM_STATE_START;
    g_app.game.mem.level = 1U;
    g_app.game.mem.last_user_sym = MEM_SYM_NONE;
    app_mark_screen_enter();
}

static void memory_stop(void)
{
    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_stop_checked(g_phase_timer);
}

static void memory_on_input(const user_input_msg_t *msg)
{
    mem_game_t *g = &g_app.game.mem;
    mem_symbol_t user_sym = action_to_mem_sym(msg->action);
    if (user_sym == MEM_SYM_NONE) {
        return;
    }

    if (g->state == MEM_STATE_START || g->state == MEM_STATE_ALL_CLEAR) {
        app_record_game_start();
        mem_start_round(1U, 0U, 0U);
        return;
    }
    if (g->state == MEM_STATE_LOSE) {
        app_record_game_start();
        mem_start_round(g->level, g->score, g->money);
        return;
    }
    if (g->state != MEM_STATE_INPUT || g->input_idx >= g->seq_len) {
        return;
    }

    uint8_t idx = g->input_idx;
    mem_symbol_t expected = g->seq[idx];
    bool matched = (user_sym == expected);
    g->last_user_sym = user_sym;

    if (!matched) {
        g->state = MEM_STATE_LOSE;
        g->lose_reason = MEM_LOSE_WRONG;
        app_timer_stop_checked(g_input_timeout_timer);
        app_record_score(1U, g->level, false);
        app_arm_end_lockout();
        app_play_sfx(SFX_GAME_OVER);
        return;
    }

    g->revealed[idx] = true;
    g->input_idx++;
    g->score++;

    if (g->input_idx >= g->seq_len) {
        app_timer_stop_checked(g_input_timeout_timer);
        uint32_t reward = mem_reward_for_level(g->level);
        if (g->level >= MEM_MAX_LEVEL) {
            reward += MEM_ALL_CLEAR_BONUS;
            g->state = MEM_STATE_ALL_CLEAR;
            meta_on_stat_progress(ACH_MEMORY_CLEAR, 1U);
            app_arm_end_lockout();
            app_play_sfx(SFX_WIN);
        } else {
            g->state = MEM_STATE_ROUND_WIN;
            app_play_sfx(SFX_LEVEL_UP);
            app_timer_start_oneshot(g_phase_timer, 1500U, GAME_MODE_MEMORY);
        }
        g->last_reward = reward;
        g->money += reward;
        app_wallet_add(reward);
        meta_quest_add(QUEST_MEMORY_LEVELS, 1U);
        app_record_score(1U, g->level, true);
    } else {
        app_play_sfx(SFX_HIT);
        /* Restart input timer with full period after every correct button press */
        app_timer_start_oneshot(g_input_timeout_timer,
                                mem_timeout_for_level(g->level) * 1000U, GAME_MODE_MEMORY);
    }
}

static void memory_on_timer(timer_evt_type_t evt)
{
    mem_game_t *g = &g_app.game.mem;

    if (evt == TIMER_EVT_PHASE_DONE) {
        if (g->state == MEM_STATE_SHOW) {
            g->state = MEM_STATE_INPUT;
            app_mark_screen_enter();
            uint32_t limit_sec = mem_timeout_for_level(g->level);
            app_timer_start_oneshot(g_input_timeout_timer, limit_sec * 1000U, GAME_MODE_MEMORY);
        } else if (g->state == MEM_STATE_ROUND_WIN) {
            mem_start_round(g->level + 1U, g->score, g->money);
        }
    } else if (evt == TIMER_EVT_INPUT_TIMEOUT) {
        if (g->state == MEM_STATE_INPUT) {
            g->state = MEM_STATE_LOSE;
            g->lose_reason = MEM_LOSE_TIMEOUT;
            app_record_score(1U, g->level, false);
            app_arm_end_lockout();
            app_play_sfx(SFX_GAME_OVER);
            ESP_LOGW(TAG, "Timeout on Level %lu!", (unsigned long)g->level);
        }
    }
}

static void memory_render(lcd_frame_t *frame)
{
    const mem_game_t *snap = &g_app.game.mem;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
    char tmp[32];

    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    switch (snap->state) {
    case MEM_STATE_START:
        memcpy(row0, " MEMORY SYMBOL  ", LCD_COLS);
        if (g_app.save.high_scores[1] > 0U) {
            snprintf(tmp, sizeof(tmp), "BEST LV:%02lu  [GO]",
                     (unsigned long)(g_app.save.high_scores[1] % 100U));
            memcpy(row1, tmp, LCD_COLS);
        } else {
            memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
        }
        break;

    case MEM_STATE_SHOW:
        for (uint8_t i = 0; i < snap->seq_len && i < GAME_SEQ_LEN; i++) {
            row0[i] = game_symbols_mem_to_char(snap->seq[i]);
        }
        snprintf(tmp, sizeof(tmp), "LV%02u", (unsigned)(snap->level % 100U));
        memcpy(&row0[12], tmp, 4U);

        memcpy(row1, "MEMORIZE!       ", LCD_COLS);
        logic_format_money_4cols(snap->money, &row1[12]);
        break;

    case MEM_STATE_INPUT:
        for (uint8_t i = 0; i < snap->seq_len && i < GAME_SEQ_LEN; i++) {
            row0[i] = snap->revealed[i] ? game_symbols_mem_to_char(snap->seq[i]) : SYM_HIDDEN;
        }
        snprintf(tmp, sizeof(tmp), "LV%02u", (unsigned)(snap->level % 100U));
        memcpy(&row0[12], tmp, 4U);

        row1[0] = MEM_CGRAM_CURSOR;
        row1[1] = MEM_CGRAM_SQUARE;
        row1[4] = MEM_CGRAM_TRIANGLE;
        row1[7] = MEM_CGRAM_CROSS;
        logic_format_money_4cols(snap->money, &row1[12]);
        break;

    case MEM_STATE_ROUND_WIN:
        snprintf(tmp, sizeof(tmp), "LV%02u CLEAR! +$%2lu",
                 (unsigned)(snap->level % 100U),
                 (unsigned long)(snap->last_reward % 100U));
        memcpy(row0, tmp, LCD_COLS);
        snprintf(tmp, sizeof(tmp), "TOTAL: $%-8lu", (unsigned long)snap->money);
        memcpy(row1, tmp, LCD_COLS);
        break;

    case MEM_STATE_ALL_CLEAR:
        memcpy(row0, "ALL 10 LV CLEAR!", LCD_COLS);
        logic_format_earned_retry(snap->money, row1);
        break;

    case MEM_STATE_LOSE:
        if (snap->lose_reason == MEM_LOSE_TIMEOUT) {
            snprintf(tmp, sizeof(tmp), "TIME OUT!  LV%02u ", (unsigned)(snap->level % 100U));
        } else {
            snprintf(tmp, sizeof(tmp), "WRONG!     LV%02u ", (unsigned)(snap->level % 100U));
        }
        memcpy(row0, tmp, LCD_COLS);
        logic_format_earned_retry(snap->money, row1);
        break;
    }
}

const game_ops_t g_memory_ops = {
    .menu_title = "2.MEMORY SYMBOL",
    .pack = SYM_PACK_MEMORY,
    .enter = memory_enter,
    .stop = memory_stop,
    .on_input = memory_on_input,
    .on_timer = memory_on_timer,
    .render = memory_render,
};
