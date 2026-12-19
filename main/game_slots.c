#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_SLOTS";

#define SLOTS_SPIN_MS   90U
#define SLOTS_GIFT_AMT  10U

static const uint32_t k_slot_bets[3] = {5U, 10U, 20U};

static uint8_t slot_sym_to_char(uint8_t sym_idx)
{
    switch (sym_idx % 5U) {
    case 0:  return (uint8_t)'7';
    case 1:  return SYM_SCORE_ICON;
    case 2:  return SLOT_SYM_STAR;
    case 3:  return SLOT_SYM_DIAMOND;
    default: return SLOT_SYM_CROWN;
    }
}

static void slots_evaluate_locked(slots_game_t *g)
{
    uint8_t a = g->reels[0];
    uint8_t b = g->reels[1];
    uint8_t c = g->reels[2];
    uint32_t payout = 0U;

    if (a == b && b == c) {
        if (a == 0U) {
            payout = g->current_bet * 20U;
            g->result_code = 4U; /* 777 JACKPOT */
        } else if (a == 1U) {
            payout = g->current_bet * 10U;
            g->result_code = 3U; /* $$$ MEGA WIN */
        } else {
            payout = g->current_bet * 5U;
            g->result_code = 2U; /* TRIPLE */
        }
    } else if (a == b || b == c || a == c) {
        payout = g->current_bet * 2U;
        g->result_code = 1U; /* PAIR */
    } else {
        g->result_code = 0U;
    }

    if (payout > 0U) {
        app_wallet_add_locked(payout);
        g->last_net = (int32_t)payout;
    } else {
        g->last_net = -(int32_t)g->current_bet;
    }
    g->state = SLOTS_STATE_RESULT;
}

void game_slots_enter(void)
{
    app_arcade_timer_stop();
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) == pdPASS) {
        slots_game_t *g = &g_app.slots;
        memset(g, 0, sizeof(*g));
        g->state = SLOTS_STATE_BET;
        g->bet_idx = 0U;
        g->current_bet = k_slot_bets[0];
        g->reels[0] = 0U;
        g->reels[1] = 1U;
        g->reels[2] = 0U;
        xSemaphoreGive(g_game_mutex);
    } else {
        ESP_LOGE(TAG, "game_slots_enter mutex timeout");
    }
    app_request_lcd_update();
}

void game_slots_handle_input(const user_input_msg_t *msg)
{
    bool start_spin = false;
    sfx_id_t sfx = SFX_NONE;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "game_slots_handle_input mutex timeout");
        return;
    }

    slots_game_t *g = &g_app.slots;
    if (g->state == SLOTS_STATE_BET) {
        if (msg->action == BTN_ACT_0) {
            g->bet_idx = (uint8_t)((g->bet_idx + 2U) % 3U);
            g->current_bet = k_slot_bets[g->bet_idx];
            sfx = SFX_CLICK;
        } else if (msg->action == BTN_ACT_1) {
            g->bet_idx = (uint8_t)((g->bet_idx + 1U) % 3U);
            g->current_bet = k_slot_bets[g->bet_idx];
            sfx = SFX_CLICK;
        } else if (msg->action == BTN_ACT_2) {
            if (g_app.wallet_money < k_slot_bets[0]) {
                /* Bailout gift when broke so player can always continue */
                app_wallet_add_locked(SLOTS_GIFT_AMT);
                sfx = SFX_COIN;
            } else if (app_wallet_try_spend_locked(g->current_bet)) {
                g->state = SLOTS_STATE_SPINNING;
                g->spin_left[0] = 10U;
                g->spin_left[1] = 18U;
                g->spin_left[2] = 26U;
                start_spin = true;
                sfx = SFX_SHOOT;
            } else {
                /* Auto-step down bet to match available wallet */
                g->bet_idx = 0U;
                g->current_bet = k_slot_bets[0];
                sfx = SFX_CLICK;
            }
        }
    } else if (g->state == SLOTS_STATE_SPINNING) {
        if (msg->action == BTN_ACT_2) {
            for (int i = 0; i < 3; i++) {
                if (g->spin_left[i] > 1U) {
                    g->spin_left[i] = 1U;
                    sfx = SFX_CLICK;
                    break;
                }
            }
        }
    } else if (g->state == SLOTS_STATE_RESULT) {
        g->state = SLOTS_STATE_BET;
        while (g->bet_idx > 0U && g_app.wallet_money < k_slot_bets[g->bet_idx]) {
            g->bet_idx--;
        }
        g->current_bet = k_slot_bets[g->bet_idx];
        sfx = SFX_CLICK;
    }

    xSemaphoreGive(g_game_mutex);

    if (start_spin) {
        app_arcade_timer_start(SLOTS_SPIN_MS, GAME_MODE_SLOTS);
    }
    if (sfx != SFX_NONE) {
        app_play_sfx(sfx);
    }

    app_request_lcd_update();
}

void game_slots_handle_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    bool done = false;
    uint8_t res = 0U;
    bool reel_stopped = false;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "game_slots_handle_timer mutex timeout");
        return;
    }

    slots_game_t *g = &g_app.slots;
    if (g->state != SLOTS_STATE_SPINNING) {
        xSemaphoreGive(g_game_mutex);
        return;
    }

    bool any_left = false;
    for (int i = 0; i < 3; i++) {
        if (g->spin_left[i] > 0U) {
            g->reels[i] = (uint8_t)(esp_random() % 5U);
            g->spin_left[i]--;
            if (g->spin_left[i] == 0U) {
                reel_stopped = true;
            } else {
                any_left = true;
            }
        }
    }

    if (!any_left) {
        slots_evaluate_locked(g);
        done = true;
        res = g->result_code;
    }

    xSemaphoreGive(g_game_mutex);

    if (done) {
        app_arcade_timer_stop();
        if (res >= 2U) {
            app_play_sfx(SFX_WIN);
        } else if (res == 1U) {
            app_play_sfx(SFX_COIN);
        } else {
            app_play_sfx(SFX_GAME_OVER);
        }
    } else if (reel_stopped) {
        app_play_sfx(SFX_HIT);
    }

    app_request_lcd_update();
}

void game_slots_render(const slots_game_t *snap, uint32_t wallet_money,
                       uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    char tmp[24];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    snprintf(tmp, sizeof(tmp), "[ ] [ ] [ ] ");
    memcpy(row0, tmp, 12U);
    row0[1] = slot_sym_to_char(snap->reels[0]);
    row0[5] = slot_sym_to_char(snap->reels[1]);
    row0[9] = slot_sym_to_char(snap->reels[2]);
    app_format_money_4cols(wallet_money, &row0[12]);

    switch (snap->state) {
    case SLOTS_STATE_BET:
        if (wallet_money < k_slot_bets[0]) {
            memcpy(row1, "NO $!  [2]+$10  ", LCD_COLS);
        } else {
            snprintf(tmp, sizeof(tmp), "BET:$%-2lu [2]SPIN ",
                     (unsigned long)snap->current_bet);
            memcpy(row1, tmp, LCD_COLS);
        }
        break;

    case SLOTS_STATE_SPINNING:
        memcpy(row1, "SPINNING [2]STOP", LCD_COLS);
        break;

    case SLOTS_STATE_RESULT:
        if (snap->result_code == 4U) {
            snprintf(tmp, sizeof(tmp), "777 JACK!+$%-5ld", (long)snap->last_net);
        } else if (snap->result_code == 3U) {
            snprintf(tmp, sizeof(tmp), "MEGA $$$!+$%-5ld", (long)snap->last_net);
        } else if (snap->result_code == 2U) {
            snprintf(tmp, sizeof(tmp), "BIG WIN! +$%-5ld", (long)snap->last_net);
        } else if (snap->result_code == 1U) {
            snprintf(tmp, sizeof(tmp), "PAIR WIN!+$%-5ld", (long)snap->last_net);
        } else {
            snprintf(tmp, sizeof(tmp), "NO LUCK! -$%-5ld", (long)(-snap->last_net));
        }
        memcpy(row1, tmp, LCD_COLS);
        break;
    }
}
