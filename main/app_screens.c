#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "app_state.h"

/* --------------------------------------------------------------------------
 * Shop Screen (Spend wallet money on Shields, Extra Lives, Pro Skin)
 * -------------------------------------------------------------------------- */
#define SHOP_ITEMS         4U
#define PRICE_SHIELD       15U
#define PRICE_EXTRA_LIFE   20U
#define PRICE_PRO_SKIN     30U

static void shop_enter(void)
{
    memset(&g_app.game.shop, 0, sizeof(g_app.game.shop));
    app_mark_screen_enter();
}

static void shop_stop(void)
{
}

static void shop_on_input(const user_input_msg_t *msg)
{
    shop_state_t *s = &g_app.game.shop;
    if (msg->action == BTN_ACT_0) {
        s->cursor = (uint8_t)((s->cursor + SHOP_ITEMS - 1U) % SHOP_ITEMS);
        s->feedback_msg = 0U;
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        s->cursor = (uint8_t)((s->cursor + 1U) % SHOP_ITEMS);
        s->feedback_msg = 0U;
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        if (s->cursor == 0U) {
            if (g_app.save.shields >= 3U) {
                s->feedback_msg = 3U; /* MAX */
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_SHIELD)) {
                g_app.save.shields++;
                app_request_save();
                s->feedback_msg = 1U; /* BOUGHT */
                app_play_sfx(SFX_COIN);
            } else {
                s->feedback_msg = 2U; /* NO $ */
                app_play_sfx(SFX_HIT);
            }
        } else if (s->cursor == 1U) {
            if (g_app.save.extra_lives >= 3U) {
                s->feedback_msg = 3U;
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_EXTRA_LIFE)) {
                g_app.save.extra_lives++;
                app_request_save();
                s->feedback_msg = 1U;
                app_play_sfx(SFX_COIN);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
        } else if (s->cursor == 2U) {
            if (g_app.save.skin_id > 0U) {
                s->feedback_msg = 3U; /* OWNED */
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_PRO_SKIN)) {
                g_app.save.skin_id = 1U;
                app_request_save();
                s->feedback_msg = 1U;
                app_play_sfx(SFX_WIN);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
        } else {
            app_play_sfx(SFX_CLICK);
            app_enter_menu();
        }
    }
}

static void shop_on_timer(timer_evt_type_t evt)
{
    (void)evt;
}

static void shop_render(lcd_frame_t *frame)
{
    const shop_state_t *s = &g_app.game.shop;
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));

    frame->row[0][0] = MENU_SYM_CURSOR;
    if (s->cursor == 0U) {
        snprintf(tmp, sizeof(tmp), "SHIELD $15 [%u]", (unsigned)g_app.save.shields);
        memcpy(&frame->row[0][1], tmp, strlen(tmp));
    } else if (s->cursor == 1U) {
        snprintf(tmp, sizeof(tmp), "X-LIFE $20 [%u]", (unsigned)g_app.save.extra_lives);
        memcpy(&frame->row[0][1], tmp, strlen(tmp));
    } else if (s->cursor == 2U) {
        snprintf(tmp, sizeof(tmp), "PRO SKIN $30 %s",
                 (g_app.save.skin_id > 0U) ? "OK" : "  ");
        memcpy(&frame->row[0][1], tmp, strlen(tmp));
    } else {
        memcpy(&frame->row[0][1], "BACK TO MENU", 12U);
    }

    if (s->feedback_msg == 1U) {
        memcpy(frame->row[1], "PURCHASED!  ", 12U);
    } else if (s->feedback_msg == 2U) {
        memcpy(frame->row[1], "NOT ENOUGH $", 12U);
    } else if (s->feedback_msg == 3U) {
        memcpy(frame->row[1], "ALREADY MAX ", 12U);
    } else {
        memcpy(frame->row[1], "[2]BUY/ACT  ", 12U);
    }
    logic_format_money_4cols(g_app.save.wallet_money, &frame->row[1][12]);
}

const game_ops_t g_shop_ops = {
    .menu_title = "10.SHOP",
    .pack = SYM_PACK_MENU,
    .enter = shop_enter,
    .stop = shop_stop,
    .on_input = shop_on_input,
    .on_timer = shop_on_timer,
    .render = shop_render,
};

/* --------------------------------------------------------------------------
 * Settings Screen (Sound, Backlight, Difficulty, BGM, Reset Save)
 * -------------------------------------------------------------------------- */
#define SETTINGS_ITEMS 6U

static void settings_enter(void)
{
    memset(&g_app.game.settings, 0, sizeof(g_app.game.settings));
    app_mark_screen_enter();
}

static void settings_stop(void)
{
}

static void settings_on_input(const user_input_msg_t *msg)
{
    settings_state_t *s = &g_app.game.settings;
    if (msg->action == BTN_ACT_0) {
        s->cursor = (uint8_t)((s->cursor + SETTINGS_ITEMS - 1U) % SETTINGS_ITEMS);
        s->confirm_reset = false;
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        s->cursor = (uint8_t)((s->cursor + 1U) % SETTINGS_ITEMS);
        s->confirm_reset = false;
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        switch (s->cursor) {
        case 0U:
            g_app.save.sound_enabled = g_app.save.sound_enabled ? 0U : 1U;
            app_sound_set_muted(g_app.save.sound_enabled == 0U);
            app_request_save();
            app_play_sfx(SFX_CLICK);
            break;
        case 1U:
            g_app.save.backlight_enabled = g_app.save.backlight_enabled ? 0U : 1U;
            app_request_save();
            app_play_sfx(SFX_CLICK);
            break;
        case 2U:
            g_app.save.difficulty = (uint8_t)((g_app.save.difficulty + 1U) % 3U);
            app_request_save();
            app_play_sfx(SFX_CLICK);
            break;
        case 3U:
            g_app.save.menu_bgm = g_app.save.menu_bgm ? 0U : 1U;
            app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U, false);
            app_request_save();
            app_play_sfx(SFX_CLICK);
            break;
        case 4U:
            if (!s->confirm_reset) {
                s->confirm_reset = true;
                app_play_sfx(SFX_HIT);
            } else {
                app_reset_save_data();
                s->confirm_reset = false;
                app_play_sfx(SFX_LEVEL_UP);
            }
            break;
        default:
            app_play_sfx(SFX_CLICK);
            app_enter_menu();
            break;
        }
    }
}

static void settings_on_timer(timer_evt_type_t evt)
{
    (void)evt;
}

static void settings_render(lcd_frame_t *frame)
{
    const settings_state_t *s = &g_app.game.settings;
    static const char *const k_diff_names[3] = {"EASY", "NORM", "HARD"};
    char tmp[24];

    memset(frame->row, SYM_EMPTY, sizeof(frame->row));
    frame->row[0][0] = MENU_SYM_CURSOR;

    switch (s->cursor) {
    case 0U:
        snprintf(tmp, sizeof(tmp), "SOUND: %s", g_app.save.sound_enabled ? "ON" : "OFF");
        memcpy(&frame->row[0][1], tmp, strlen(tmp));
        memcpy(frame->row[1], "[2]TOGGLE AUDIO ", LCD_COLS);
        break;
    case 1U:
        snprintf(tmp, sizeof(tmp), "BACKLIGHT: %s",
                 g_app.save.backlight_enabled ? "ON" : "OFF");
        memcpy(&frame->row[0][1], tmp, strlen(tmp));
        memcpy(frame->row[1], "[2]TOGGLE LIGHT ", LCD_COLS);
        break;
    case 2U:
        snprintf(tmp, sizeof(tmp), "DIFFICULTY:%s",
                 k_diff_names[g_app.save.difficulty % 3U]);
        memcpy(&frame->row[0][1], tmp, strlen(tmp));
        memcpy(frame->row[1], "[2]CYCLE LEVEL  ", LCD_COLS);
        break;
    case 3U:
        snprintf(tmp, sizeof(tmp), "MENU BGM: %s", g_app.save.menu_bgm ? "ON" : "OFF");
        memcpy(&frame->row[0][1], tmp, strlen(tmp));
        memcpy(frame->row[1], "[2]TOGGLE MUSIC ", LCD_COLS);
        break;
    case 4U:
        memcpy(&frame->row[0][1], "RESET SAVE DATA", 15U);
        if (s->confirm_reset) {
            memcpy(frame->row[1], "SURE? [2]CONFIRM", LCD_COLS);
        } else {
            memcpy(frame->row[1], "[2]ERASE ALL    ", LCD_COLS);
        }
        break;
    default:
        memcpy(&frame->row[0][1], "BACK TO MENU", 12U);
        memcpy(frame->row[1], "[2]EXIT SETTINGS", LCD_COLS);
        break;
    }
}

const game_ops_t g_settings_ops = {
    .menu_title = "11.SETTINGS",
    .pack = SYM_PACK_MENU,
    .enter = settings_enter,
    .stop = settings_stop,
    .on_input = settings_on_input,
    .on_timer = settings_on_timer,
    .render = settings_render,
};

/* --------------------------------------------------------------------------
 * Stats & RTOS Diagnostics Screen
 * -------------------------------------------------------------------------- */
#define STATS_PAGES (GAME_COUNT + 2U)

static void stats_enter(void)
{
    memset(&g_app.game.stats, 0, sizeof(g_app.game.stats));
    app_mark_screen_enter();
}

static void stats_stop(void)
{
}

static void stats_on_input(const user_input_msg_t *msg)
{
    stats_state_t *s = &g_app.game.stats;
    if (msg->action == BTN_ACT_0) {
        s->page = (uint8_t)((s->page + STATS_PAGES - 1U) % STATS_PAGES);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        s->page = (uint8_t)((s->page + 1U) % STATS_PAGES);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        if (s->page == 0U) {
            app_log_rtos_stats();
            s->logged_once = true;
            app_play_sfx(SFX_HIT);
        } else if (s->page == STATS_PAGES - 1U) {
            app_play_sfx(SFX_CLICK);
            app_enter_menu();
        }
    }
}

static void stats_on_timer(timer_evt_type_t evt)
{
    (void)evt;
}

static void stats_render(lcd_frame_t *frame)
{
    static const char *const k_short_names[GAME_COUNT] = {
        "OAN TU TI",
        "MEMORY",
        "SHOOTER",
        "DINO RUN",
        "WHACK MOLE",
        "HIGHWAY",
        "RHYTHM",
        "FLAPPY",
        "LUCKY 777",
    };

    const stats_state_t *s = &g_app.game.stats;
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));

    if (s->page == 0U) {
        snprintf(tmp, sizeof(tmp), "PLAY:%-3lu WIN:%-3lu",
                 (unsigned long)(g_app.save.games_played % 1000U),
                 (unsigned long)(g_app.save.total_wins % 1000U));
        memcpy(frame->row[0], tmp, LCD_COLS);
        if (s->logged_once) {
            snprintf(tmp, sizeof(tmp), "LOGGED! H:%5luB",
                     (unsigned long)(esp_get_free_heap_size() % 100000U));
        } else {
            snprintf(tmp, sizeof(tmp), "HEAP:%5lu [2]LG",
                     (unsigned long)(esp_get_free_heap_size() % 100000U));
        }
        memcpy(frame->row[1], tmp, LCD_COLS);
    } else if (s->page <= GAME_COUNT) {
        uint8_t idx = (uint8_t)(s->page - 1U);
        snprintf(tmp, sizeof(tmp), "BEST %u.%s", (unsigned)(idx + 1U), k_short_names[idx]);
        size_t l = strlen(tmp);
        if (l > LCD_COLS) {
            l = LCD_COLS;
        }
        memcpy(frame->row[0], tmp, l);

        snprintf(tmp, sizeof(tmp), "HIGH SCORE:%-5lu",
                 (unsigned long)(g_app.save.high_scores[idx] % 100000UL));
        memcpy(frame->row[1], tmp, LCD_COLS);
    } else {
        frame->row[0][0] = MENU_SYM_CURSOR;
        memcpy(&frame->row[0][1], "BACK TO MENU", 12U);
        memcpy(frame->row[1], "[2]EXIT STATS   ", LCD_COLS);
    }
}

const game_ops_t g_stats_ops = {
    .menu_title = "12.STATS & RTOS",
    .pack = SYM_PACK_MENU,
    .enter = stats_enter,
    .stop = stats_stop,
    .on_input = stats_on_input,
    .on_timer = stats_on_timer,
    .render = stats_render,
};
