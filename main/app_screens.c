#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_random.h"
#include "app_state.h"

/* Helper to copy string cleanly into a 16-col row without overflowing */
static void put_str(uint8_t row[LCD_COLS], uint8_t col, const char *str)
{
    if (col >= LCD_COLS || str == NULL) {
        return;
    }
    size_t len = strlen(str);
    if (col + len > LCD_COLS) {
        len = LCD_COLS - col;
    }
    memcpy(&row[col], str, len);
}

/* --------------------------------------------------------------------------
 * Shop Screen (Items, Per-Game Skins, BGM/SFX Packs, Mystery Box, 2x Coins)
 * -------------------------------------------------------------------------- */
#define SHOP_ITEMS       10U
#define PRICE_SHIELD     15U
#define PRICE_EXTRA_LIFE 20U
#define PRICE_DINO_SKIN  50U
#define PRICE_CAR_SKIN   100U
#define PRICE_BIRD_SKIN  150U
#define PRICE_BGM_PACK   40U
#define PRICE_SFX_PACK   60U
#define PRICE_MYSTERY    25U
#define PRICE_DOUBLE     30U

static char s_mystery_text[13] = "";

static void shop_enter(void)
{
    memset(&g_app.game.shop, 0, sizeof(g_app.game.shop));
    s_mystery_text[0] = '\0';
    app_mark_screen_enter();
}

static void shop_stop(void)
{
}

static void open_mystery_box(shop_state_t *s)
{
    /*
     * Cash EV check (strictly < $25 to prevent infinite coin farming):
     *   50% -> $5..$15 (avg $10 => $5.00 EV)
     *   25% -> $20             (=> $5.00 EV)
     *   15% -> Shield (or $10 if max)
     *    8% -> X-Life (or $12 if max)
     *    2% -> Random unowned skin (or $20 if all owned)
     */
    uint32_t r = esp_random() % 100U;
    if (r < 50U) {
        uint32_t coin = 5U + (esp_random() % 11U);
        app_wallet_add_raw(coin);
        snprintf(s_mystery_text, sizeof(s_mystery_text), "GOT +$%-2lu!   ",
                 (unsigned long)coin);
        app_play_sfx(SFX_COIN);
    } else if (r < 75U) {
        app_wallet_add_raw(20U);
        snprintf(s_mystery_text, sizeof(s_mystery_text), "GOT +$20!   ");
        app_play_sfx(SFX_COIN);
    } else if (r < 90U) {
        if (g_app.save.shields < 3U) {
            g_app.save.shields++;
            snprintf(s_mystery_text, sizeof(s_mystery_text), "GOT SHIELD! ");
        } else {
            app_wallet_add_raw(10U);
            snprintf(s_mystery_text, sizeof(s_mystery_text), "MAX>+$10!   ");
        }
        app_play_sfx(SFX_HIT);
    } else if (r < 98U) {
        if (g_app.save.extra_lives < 3U) {
            g_app.save.extra_lives++;
            snprintf(s_mystery_text, sizeof(s_mystery_text), "GOT X-LIFE! ");
        } else {
            app_wallet_add_raw(12U);
            snprintf(s_mystery_text, sizeof(s_mystery_text), "MAX>+$12!   ");
        }
        app_play_sfx(SFX_LEVEL_UP);
    } else {
        uint8_t missing = (uint8_t)(SKIN_BIT_ALL & (~g_app.save.skins_owned));
        if (missing != 0U) {
            if (missing & SKIN_BIT_DINO) {
                g_app.save.skins_owned |= SKIN_BIT_DINO;
                g_app.save.skin_dino = 1U;
                snprintf(s_mystery_text, sizeof(s_mystery_text), "DINO SKIN!  ");
            } else if (missing & SKIN_BIT_CAR) {
                g_app.save.skins_owned |= SKIN_BIT_CAR;
                g_app.save.skin_car = 1U;
                snprintf(s_mystery_text, sizeof(s_mystery_text), "CAR SKIN!   ");
            } else {
                g_app.save.skins_owned |= SKIN_BIT_BIRD;
                g_app.save.skin_bird = 1U;
                snprintf(s_mystery_text, sizeof(s_mystery_text), "BIRD SKIN!  ");
            }
            app_play_sfx(SFX_WIN);
        } else {
            app_wallet_add_raw(20U);
            snprintf(s_mystery_text, sizeof(s_mystery_text), "ALL>+$20!   ");
            app_play_sfx(SFX_WIN);
        }
    }
    s->feedback_msg = 4U;
    app_request_save();
    app_flush_save_if_dirty();
    meta_check_achievements();
}

static void shop_try_buy_skin(shop_state_t *s, uint8_t bit, uint32_t price)
{
    if ((g_app.save.skins_owned & bit) != 0U) {
        s->feedback_msg = 3U;
        app_play_sfx(SFX_CLICK);
    } else if (app_wallet_try_spend(price)) {
        g_app.save.skins_owned |= bit;
        if (bit == SKIN_BIT_DINO) g_app.save.skin_dino = 1U;
        if (bit == SKIN_BIT_CAR)  g_app.save.skin_car = 1U;
        if (bit == SKIN_BIT_BIRD) g_app.save.skin_bird = 1U;
        app_request_save();
        app_flush_save_if_dirty();
        meta_check_achievements();
        s->feedback_msg = 1U;
        app_play_sfx(SFX_WIN);
    } else {
        s->feedback_msg = 2U;
        app_play_sfx(SFX_HIT);
    }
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
        switch (s->cursor) {
        case 0U:
            if (g_app.save.shields >= 3U) {
                s->feedback_msg = 3U;
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_SHIELD)) {
                g_app.save.shields++;
                app_request_save();
                app_flush_save_if_dirty();
                s->feedback_msg = 1U;
                app_play_sfx(SFX_COIN);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
            break;
        case 1U:
            if (g_app.save.extra_lives >= 3U) {
                s->feedback_msg = 3U;
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_EXTRA_LIFE)) {
                g_app.save.extra_lives++;
                app_request_save();
                app_flush_save_if_dirty();
                s->feedback_msg = 1U;
                app_play_sfx(SFX_COIN);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
            break;
        case 2U:
            shop_try_buy_skin(s, SKIN_BIT_DINO, PRICE_DINO_SKIN);
            break;
        case 3U:
            shop_try_buy_skin(s, SKIN_BIT_CAR, PRICE_CAR_SKIN);
            break;
        case 4U:
            shop_try_buy_skin(s, SKIN_BIT_BIRD, PRICE_BIRD_SKIN);
            break;
        case 5U:
            if (g_app.save.bgm_pack_owned) {
                s->feedback_msg = 3U;
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_BGM_PACK)) {
                g_app.save.bgm_pack_owned = 1U;
                app_request_save();
                app_flush_save_if_dirty();
                s->feedback_msg = 1U;
                app_play_sfx(SFX_WIN);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
            break;
        case 6U:
            if (g_app.save.sfx_pack_owned) {
                s->feedback_msg = 3U;
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_SFX_PACK)) {
                g_app.save.sfx_pack_owned = 1U;
                g_app.save.sfx_style = 1U;
                app_sound_set_sfx_style(1U);
                app_request_save();
                app_flush_save_if_dirty();
                s->feedback_msg = 1U;
                app_play_sfx(SFX_WIN);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
            break;
        case 7U:
            if (app_wallet_try_spend(PRICE_MYSTERY)) {
                open_mystery_box(s);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
            break;
        case 8U:
            if (g_app.save.coin_double_ready) {
                s->feedback_msg = 3U;
                app_play_sfx(SFX_CLICK);
            } else if (app_wallet_try_spend(PRICE_DOUBLE)) {
                g_app.save.coin_double_ready = 1U;
                app_request_save();
                app_flush_save_if_dirty();
                s->feedback_msg = 1U;
                app_play_sfx(SFX_COIN);
            } else {
                s->feedback_msg = 2U;
                app_play_sfx(SFX_HIT);
            }
            break;
        default:
            app_play_sfx(SFX_CLICK);
            app_enter_menu();
            break;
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
    switch (s->cursor) {
    case 0U:
        snprintf(tmp, sizeof(tmp), "SHIELD $15 [%u]", (unsigned)g_app.save.shields);
        break;
    case 1U:
        snprintf(tmp, sizeof(tmp), "X-LIFE $20 [%u]", (unsigned)g_app.save.extra_lives);
        break;
    case 2U:
        snprintf(tmp, sizeof(tmp), "DINO $50  %s",
                 (g_app.save.skins_owned & SKIN_BIT_DINO) ? "OK" : "  ");
        frame->dyn.has_dyn_glyph = true;
        frame->dyn.dyn_slot = MENU_SYM_PREVIEW;
        memcpy(frame->dyn.dyn_bitmap, GLYPH_SKIN_DINO_A, 8U);
        break;
    case 3U:
        snprintf(tmp, sizeof(tmp), "CAR  $100 %s",
                 (g_app.save.skins_owned & SKIN_BIT_CAR) ? "OK" : "  ");
        frame->dyn.has_dyn_glyph = true;
        frame->dyn.dyn_slot = MENU_SYM_PREVIEW;
        memcpy(frame->dyn.dyn_bitmap, GLYPH_SKIN_CAR_PREVIEW, 8U);
        break;
    case 4U:
        snprintf(tmp, sizeof(tmp), "BIRD $150 %s",
                 (g_app.save.skins_owned & SKIN_BIT_BIRD) ? "OK" : "  ");
        frame->dyn.has_dyn_glyph = true;
        frame->dyn.dyn_slot = MENU_SYM_PREVIEW;
        memcpy(frame->dyn.dyn_bitmap, GLYPH_SKIN_BIRD_PREVIEW, 8U);
        break;
    case 5U:
        snprintf(tmp, sizeof(tmp), "BGM PK $40  %s",
                 g_app.save.bgm_pack_owned ? "OK" : "  ");
        break;
    case 6U:
        snprintf(tmp, sizeof(tmp), "SFX PK $60  %s",
                 g_app.save.sfx_pack_owned ? "OK" : "  ");
        break;
    case 7U:
        snprintf(tmp, sizeof(tmp), "MYSTERY BOX $25");
        break;
    case 8U:
        snprintf(tmp, sizeof(tmp), "2X COIN $30 %s",
                 g_app.save.coin_double_ready ? "ON" : "  ");
        break;
    default:
        snprintf(tmp, sizeof(tmp), "BACK TO MENU");
        break;
    }
    put_str(frame->row[0], 1U, tmp);
    if (frame->dyn.has_dyn_glyph) {
        frame->row[0][15] = MENU_SYM_PREVIEW;
    }

    if (s->feedback_msg == 1U) {
        put_str(frame->row[1], 0U, "PURCHASED!  ");
    } else if (s->feedback_msg == 2U) {
        put_str(frame->row[1], 0U, "NOT ENOUGH $");
    } else if (s->feedback_msg == 3U) {
        put_str(frame->row[1], 0U, "ALREADY MAX ");
    } else if (s->feedback_msg == 4U) {
        put_str(frame->row[1], 0U, s_mystery_text);
    } else {
        put_str(frame->row[1], 0U, "[2]BUY/ACT  ");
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
            app_flush_save_if_dirty();
            app_play_sfx(SFX_CLICK);
            break;
        case 1U:
            g_app.save.backlight_enabled = g_app.save.backlight_enabled ? 0U : 1U;
            app_request_save();
            app_flush_save_if_dirty();
            app_play_sfx(SFX_CLICK);
            break;
        case 2U:
            g_app.save.difficulty = (uint8_t)((g_app.save.difficulty + 1U) % 3U);
            app_request_save();
            app_flush_save_if_dirty();
            app_play_sfx(SFX_CLICK);
            break;
        case 3U:
            g_app.save.menu_bgm = g_app.save.menu_bgm ? 0U : 1U;
            app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U, false);
            app_request_save();
            app_flush_save_if_dirty();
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
        put_str(frame->row[0], 1U, tmp);
        put_str(frame->row[1], 0U, "[2]TOGGLE AUDIO ");
        break;
    case 1U:
        snprintf(tmp, sizeof(tmp), "BACKLIGHT: %s",
                 g_app.save.backlight_enabled ? "ON" : "OFF");
        put_str(frame->row[0], 1U, tmp);
        put_str(frame->row[1], 0U, "[2]TOGGLE LIGHT ");
        break;
    case 2U:
        snprintf(tmp, sizeof(tmp), "DIFFICULTY:%s",
                 k_diff_names[g_app.save.difficulty % 3U]);
        put_str(frame->row[0], 1U, tmp);
        put_str(frame->row[1], 0U, "[2]CYCLE LEVEL  ");
        break;
    case 3U:
        snprintf(tmp, sizeof(tmp), "MENU BGM: %s", g_app.save.menu_bgm ? "ON" : "OFF");
        put_str(frame->row[0], 1U, tmp);
        put_str(frame->row[1], 0U, "[2]TOGGLE MUSIC ");
        break;
    case 4U:
        put_str(frame->row[0], 1U, "RESET SAVE DATA");
        if (s->confirm_reset) {
            put_str(frame->row[1], 0U, "SURE? [2]CONFIRM");
        } else {
            put_str(frame->row[1], 0U, "[2]ERASE ALL    ");
        }
        break;
    default:
        put_str(frame->row[0], 1U, "BACK TO MENU");
        put_str(frame->row[1], 0U, "[2]EXIT SETTINGS");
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
 * Stats, Top 3 Leaderboard & RTOS Diagnostics Screen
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
        s->rank = 0U;
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        s->page = (uint8_t)((s->page + 1U) % STATS_PAGES);
        s->rank = 0U;
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        if (s->page == 0U) {
            app_log_rtos_stats();
            s->logged_once = true;
            app_play_sfx(SFX_HIT);
        } else if (s->page <= TOP3_GAME_COUNT) {
            s->rank = (uint8_t)((s->rank + 1U) % TOP3_SLOTS);
            app_play_sfx(SFX_CLICK);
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
        "OAN TU TI", "MEMORY",   "SHOOTER",
        "DINO RUN",  "MOLE",     "HIGHWAY",
        "RHYTHM",    "FLAPPY",   "LUCKY 777",
    };

    const stats_state_t *s = &g_app.game.stats;
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));

    if (s->page == 0U) {
        snprintf(tmp, sizeof(tmp), "PLAY:%-3lu WIN:%-3lu",
                 (unsigned long)(g_app.save.games_played % 1000U),
                 (unsigned long)(g_app.save.total_wins % 1000U));
        put_str(frame->row[0], 0U, tmp);
        if (s->logged_once) {
            snprintf(tmp, sizeof(tmp), "LOGGED! H:%5luB",
                     (unsigned long)(esp_get_free_heap_size() % 100000U));
        } else {
            snprintf(tmp, sizeof(tmp), "HEAP:%5lu [2]LG",
                     (unsigned long)(esp_get_free_heap_size() % 100000U));
        }
        put_str(frame->row[1], 0U, tmp);
    } else if (s->page <= TOP3_GAME_COUNT) {
        uint8_t idx = (uint8_t)(s->page - 1U);
        uint8_t r = (uint8_t)(s->rank % TOP3_SLOTS);
        const top3_entry_t *e = &g_app.save.top3[idx][r];
        snprintf(tmp, sizeof(tmp), "TOP%u %s", (unsigned)(r + 1U), k_short_names[idx]);
        put_str(frame->row[0], 0U, tmp);
        snprintf(tmp, sizeof(tmp), "#%u %-3.3s %5lu [2]",
                 (unsigned)(r + 1U), e->name,
                 (unsigned long)(e->score % 100000UL));
        put_str(frame->row[1], 0U, tmp);
    } else if (s->page == GAME_COUNT) {
        put_str(frame->row[0], 0U, "BEST 9.LUCKY 777");
        snprintf(tmp, sizeof(tmp), "HIGH SCORE:%-5lu",
                 (unsigned long)(g_app.save.high_scores[8] % 100000UL));
        put_str(frame->row[1], 0U, tmp);
    } else {
        frame->row[0][0] = MENU_SYM_CURSOR;
        put_str(frame->row[0], 1U, "BACK TO MENU");
        put_str(frame->row[1], 0U, "[2]EXIT STATS   ");
    }
}

const game_ops_t g_stats_ops = {
    .menu_title = "12.STATS & TOP3",
    .pack = SYM_PACK_MENU,
    .enter = stats_enter,
    .stop = stats_stop,
    .on_input = stats_on_input,
    .on_timer = stats_on_timer,
    .render = stats_render,
};

/* --------------------------------------------------------------------------
 * Quest & Achievements Viewer (page 0 = Active Quest detail, then 12 Ach)
 * -------------------------------------------------------------------------- */
#define ACH_PAGES (ACH_COUNT + 2U)

static void ach_enter(void)
{
    memset(&g_app.game.ach, 0, sizeof(g_app.game.ach));
    meta_check_achievements();
    app_mark_screen_enter();
}

static void ach_stop(void)
{
}

static void ach_on_input(const user_input_msg_t *msg)
{
    ach_state_t *s = &g_app.game.ach;
    if (msg->action == BTN_ACT_0) {
        s->page = (uint8_t)((s->page + ACH_PAGES - 1U) % ACH_PAGES);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        s->page = (uint8_t)((s->page + 1U) % ACH_PAGES);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2 && s->page == ACH_PAGES - 1U) {
        app_play_sfx(SFX_CLICK);
        app_enter_menu();
    }
}

static void ach_on_timer(timer_evt_type_t evt)
{
    (void)evt;
}

static void ach_render(lcd_frame_t *frame)
{
    const ach_state_t *s = &g_app.game.ach;
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));

    if (s->page == 0U) {
        char q0[LCD_COLS];
        char q1[LCD_COLS];
        meta_quest_format_detail(q0, q1);
        memcpy(frame->row[0], q0, LCD_COLS);
        memcpy(frame->row[1], q1, LCD_COLS);
    } else if (s->page <= ACH_COUNT) {
        uint8_t i = (uint8_t)(s->page - 1U);
        snprintf(tmp, sizeof(tmp), "%2u.%s", (unsigned)(i + 1U), meta_ach_name(i));
        put_str(frame->row[0], 0U, tmp);
        if (meta_ach_is_done(i)) {
            snprintf(tmp, sizeof(tmp), "DONE!    +$%-4lu",
                     (unsigned long)meta_ach_reward(i));
            frame->dyn.has_dyn_glyph = true;
            frame->dyn.dyn_slot = MENU_SYM_PREVIEW;
            memcpy(frame->dyn.dyn_bitmap, GLYPH_FX_TROPHY, 8U);
            put_str(frame->row[1], 0U, tmp);
            frame->row[1][15] = MENU_SYM_PREVIEW;
        } else {
            snprintf(tmp, sizeof(tmp), "%lu/%lu +$%lu",
                     (unsigned long)meta_ach_progress(i),
                     (unsigned long)meta_ach_target(i),
                     (unsigned long)meta_ach_reward(i));
            put_str(frame->row[1], 0U, tmp);
        }
    } else {
        frame->row[0][0] = MENU_SYM_CURSOR;
        put_str(frame->row[0], 1U, "BACK TO MENU");
        put_str(frame->row[1], 0U, "[2]EXIT QUEST   ");
    }
}

const game_ops_t g_ach_ops = {
    .menu_title = "13.QUEST & ACH",
    .pack = SYM_PACK_MENU,
    .enter = ach_enter,
    .stop = ach_stop,
    .on_input = ach_on_input,
    .on_timer = ach_on_timer,
    .render = ach_render,
};

/* --------------------------------------------------------------------------
 * Inventory Screen (Equip Skins, BGM Melody, SFX Style, 2x Coin Booster)
 * -------------------------------------------------------------------------- */
#define INV_ITEMS 7U

static void inv_enter(void)
{
    memset(&g_app.game.inv, 0, sizeof(g_app.game.inv));
    app_mark_screen_enter();
}

static void inv_stop(void)
{
}

static void inv_on_input(const user_input_msg_t *msg)
{
    inv_state_t *s = &g_app.game.inv;
    if (msg->action == BTN_ACT_0) {
        s->cursor = (uint8_t)((s->cursor + INV_ITEMS - 1U) % INV_ITEMS);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        s->cursor = (uint8_t)((s->cursor + 1U) % INV_ITEMS);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        switch (s->cursor) {
        case 0U:
            if (g_app.save.skins_owned & SKIN_BIT_DINO) {
                g_app.save.skin_dino = g_app.save.skin_dino ? 0U : 1U;
                app_request_save();
                app_flush_save_if_dirty();
                app_play_sfx(SFX_CLICK);
            }
            break;
        case 1U:
            if (g_app.save.skins_owned & SKIN_BIT_CAR) {
                g_app.save.skin_car = g_app.save.skin_car ? 0U : 1U;
                app_request_save();
                app_flush_save_if_dirty();
                app_play_sfx(SFX_CLICK);
            }
            break;
        case 2U:
            if (g_app.save.skins_owned & SKIN_BIT_BIRD) {
                g_app.save.skin_bird = g_app.save.skin_bird ? 0U : 1U;
                app_request_save();
                app_flush_save_if_dirty();
                app_play_sfx(SFX_CLICK);
            }
            break;
        case 3U:
            if (g_app.save.bgm_pack_owned) {
                g_app.save.bgm_track = (uint8_t)((g_app.save.bgm_track + 1U) % 3U);
                app_sound_set_bgm_track(g_app.save.bgm_track);
                app_request_save();
                app_flush_save_if_dirty();
                app_play_sfx(SFX_COIN);
            }
            break;
        case 4U:
            if (g_app.save.sfx_pack_owned) {
                g_app.save.sfx_style = (uint8_t)((g_app.save.sfx_style + 1U) % 2U);
                app_sound_set_sfx_style(g_app.save.sfx_style);
                app_request_save();
                app_flush_save_if_dirty();
                app_play_sfx(SFX_HIT);
            }
            break;
        case 5U:
            app_play_sfx(SFX_CLICK);
            break;
        default:
            app_play_sfx(SFX_CLICK);
            app_enter_menu();
            break;
        }
    }
}

static void inv_on_timer(timer_evt_type_t evt)
{
    (void)evt;
}

static void inv_render(lcd_frame_t *frame)
{
    const inv_state_t *s = &g_app.game.inv;
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));
    frame->row[0][0] = MENU_SYM_CURSOR;

    switch (s->cursor) {
    case 0U:
        put_str(frame->row[0], 1U, "DINO SKIN");
        if (g_app.save.skins_owned & SKIN_BIT_DINO) {
            if (g_app.save.skin_dino) {
                frame->dyn.has_dyn_glyph = true;
                frame->dyn.dyn_slot = MENU_SYM_PREVIEW;
                memcpy(frame->dyn.dyn_bitmap, GLYPH_SKIN_DINO_A, 8U);
                frame->row[0][15] = MENU_SYM_PREVIEW;
            }
            snprintf(tmp, sizeof(tmp), "%s [2]TOG", g_app.save.skin_dino ? "EQUIPPED" : "DEFAULT ");
        } else {
            snprintf(tmp, sizeof(tmp), "LOCKED (SHOP)");
        }
        put_str(frame->row[1], 0U, tmp);
        break;
    case 1U:
        put_str(frame->row[0], 1U, "CAR SKIN");
        if (g_app.save.skins_owned & SKIN_BIT_CAR) {
            if (g_app.save.skin_car) {
                frame->dyn.has_dyn_glyph = true;
                frame->dyn.dyn_slot = MENU_SYM_PREVIEW;
                memcpy(frame->dyn.dyn_bitmap, GLYPH_SKIN_CAR_PREVIEW, 8U);
                frame->row[0][15] = MENU_SYM_PREVIEW;
            }
            snprintf(tmp, sizeof(tmp), "%s [2]TOG", g_app.save.skin_car ? "EQUIPPED" : "DEFAULT ");
        } else {
            snprintf(tmp, sizeof(tmp), "LOCKED (SHOP)");
        }
        put_str(frame->row[1], 0U, tmp);
        break;
    case 2U:
        put_str(frame->row[0], 1U, "BIRD SKIN");
        if (g_app.save.skins_owned & SKIN_BIT_BIRD) {
            if (g_app.save.skin_bird) {
                frame->dyn.has_dyn_glyph = true;
                frame->dyn.dyn_slot = MENU_SYM_PREVIEW;
                memcpy(frame->dyn.dyn_bitmap, GLYPH_SKIN_BIRD_PREVIEW, 8U);
                frame->row[0][15] = MENU_SYM_PREVIEW;
            }
            snprintf(tmp, sizeof(tmp), "%s [2]TOG", g_app.save.skin_bird ? "EQUIPPED" : "DEFAULT ");
        } else {
            snprintf(tmp, sizeof(tmp), "LOCKED (SHOP)");
        }
        put_str(frame->row[1], 0U, tmp);
        break;
    case 3U:
        put_str(frame->row[0], 1U, "MENU BGM TRACK");
        if (g_app.save.bgm_pack_owned) {
            snprintf(tmp, sizeof(tmp), "TRACK %u/3 [2]NXT", (unsigned)(g_app.save.bgm_track + 1U));
        } else {
            snprintf(tmp, sizeof(tmp), "TRACK 1 (LOCKED)");
        }
        put_str(frame->row[1], 0U, tmp);
        break;
    case 4U:
        put_str(frame->row[0], 1U, "SFX STYLE");
        if (g_app.save.sfx_pack_owned) {
            snprintf(tmp, sizeof(tmp), "%s [2]TOG", g_app.save.sfx_style ? "ARCADE" : "RETRO ");
        } else {
            snprintf(tmp, sizeof(tmp), "RETRO (LOCKED)");
        }
        put_str(frame->row[1], 0U, tmp);
        break;
    case 5U:
        put_str(frame->row[0], 1U, "2X COIN BOOST");
        put_str(frame->row[1], 0U, g_app.save.coin_double_ready ? "ACTIVE NEXT GAME" : "NONE (BUY SHOP)");
        break;
    default:
        put_str(frame->row[0], 1U, "BACK TO MENU");
        put_str(frame->row[1], 0U, "[2]EXIT INVENT. ");
        break;
    }
}

const game_ops_t g_inv_ops = {
    .menu_title = "14.INVENTORY",
    .pack = SYM_PACK_MENU,
    .enter = inv_enter,
    .stop = inv_stop,
    .on_input = inv_on_input,
    .on_timer = inv_on_timer,
    .render = inv_render,
};
