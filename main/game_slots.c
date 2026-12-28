#include <stdio.h>
#include <string.h>

#include "esp_random.h"
#include "app_state.h"

#define SLOTS_SPIN_MS  90U
#define SLOTS_GIFT_AMT 10U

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

static void slots_evaluate(slots_game_t *g)
{
    uint8_t code = 0U;
    uint32_t payout = logic_slots_payout(g->reels, g->current_bet, &code);
    g->result_code = code;

    if (payout > 0U) {
        app_wallet_add(payout);
        g->last_net = (int32_t)payout;
    } else {
        g->last_net = -(int32_t)g->current_bet;
    }
    if (code == SLOTS_RES_JACKPOT) {
        meta_on_stat_progress(ACH_SLOTS_777, 1U);
    }
    g->state = SLOTS_STATE_RESULT;
    app_record_score(8U, payout, payout > g->current_bet);
    app_arm_end_lockout();
}

static void slots_enter(void)
{
    app_arcade_timer_stop();
    slots_game_t *g = &g_app.game.slots;
    memset(g, 0, sizeof(*g));
    g->state = SLOTS_STATE_BET;
    g->bet_idx = 0U;
    g->current_bet = k_slot_bets[0];
    g->reels[0] = 0U;
    g->reels[1] = 1U;
    g->reels[2] = 0U;
    app_mark_screen_enter();
}

static void slots_stop(void)
{
    app_arcade_timer_stop();
}

static void slots_on_input(const user_input_msg_t *msg)
{
    slots_game_t *g = &g_app.game.slots;

    if (g->state == SLOTS_STATE_BET) {
        if (msg->action == BTN_ACT_0) {
            g->bet_idx = (uint8_t)((g->bet_idx + 2U) % 3U);
            g->current_bet = k_slot_bets[g->bet_idx];
            app_play_sfx(SFX_CLICK);
        } else if (msg->action == BTN_ACT_1) {
            g->bet_idx = (uint8_t)((g->bet_idx + 1U) % 3U);
            g->current_bet = k_slot_bets[g->bet_idx];
            app_play_sfx(SFX_CLICK);
        } else if (msg->action == BTN_ACT_2) {
            if (app_wallet_get() < k_slot_bets[0]) {
                app_wallet_add_raw(SLOTS_GIFT_AMT);
                app_play_sfx(SFX_COIN);
            } else if (app_wallet_try_spend(g->current_bet)) {
                app_record_game_start();
                g->state = SLOTS_STATE_SPINNING;
                g->spin_left[0] = 10U;
                g->spin_left[1] = 18U;
                g->spin_left[2] = 26U;
                app_arcade_timer_start(SLOTS_SPIN_MS, GAME_MODE_SLOTS);
                app_play_sfx(SFX_SHOOT);
            } else {
                g->bet_idx = 0U;
                g->current_bet = k_slot_bets[0];
                app_play_sfx(SFX_CLICK);
            }
        }
    } else if (g->state == SLOTS_STATE_SPINNING) {
        if (msg->action == BTN_ACT_2) {
            for (int i = 0; i < 3; i++) {
                if (g->spin_left[i] > 1U) {
                    g->spin_left[i] = 1U;
                    app_play_sfx(SFX_CLICK);
                    break;
                }
            }
        }
    } else if (g->state == SLOTS_STATE_RESULT) {
        g->state = SLOTS_STATE_BET;
        while (g->bet_idx > 0U && app_wallet_get() < k_slot_bets[g->bet_idx]) {
            g->bet_idx--;
        }
        g->current_bet = k_slot_bets[g->bet_idx];
        app_play_sfx(SFX_CLICK);
    }
}

static void slots_on_timer(timer_evt_type_t evt)
{
    if (evt != TIMER_EVT_ARCADE_TICK) {
        return;
    }

    slots_game_t *g = &g_app.game.slots;
    if (g->state != SLOTS_STATE_SPINNING) {
        return;
    }

    bool any_left = false;
    bool reel_stopped = false;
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
        app_arcade_timer_stop();
        slots_evaluate(g);
        if (g->result_code >= SLOTS_RES_TRIPLE) {
            app_play_sfx(SFX_WIN);
        } else if (g->result_code == SLOTS_RES_PAIR) {
            app_play_sfx(SFX_COIN);
        } else {
            app_play_sfx(SFX_GAME_OVER);
        }
    } else if (reel_stopped) {
        app_play_sfx(SFX_HIT);
    }
}

static void slots_render(lcd_frame_t *frame)
{
    const slots_game_t *snap = &g_app.game.slots;
    uint8_t *row0 = frame->row[0];
    uint8_t *row1 = frame->row[1];
    char tmp[24];

    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    snprintf(tmp, sizeof(tmp), "[ ] [ ] [ ] ");
    memcpy(row0, tmp, 12U);
    row0[1] = slot_sym_to_char(snap->reels[0]);
    row0[5] = slot_sym_to_char(snap->reels[1]);
    row0[9] = slot_sym_to_char(snap->reels[2]);
    logic_format_money_4cols(app_wallet_get(), &row0[12]);

    switch (snap->state) {
    case SLOTS_STATE_BET:
        if (app_wallet_get() < k_slot_bets[0]) {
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
        if (snap->result_code == SLOTS_RES_JACKPOT) {
            snprintf(tmp, sizeof(tmp), "777 JACK!+$%-5ld", (long)snap->last_net);
        } else if (snap->result_code == SLOTS_RES_MEGA) {
            snprintf(tmp, sizeof(tmp), "MEGA $$$!+$%-5ld", (long)snap->last_net);
        } else if (snap->result_code == SLOTS_RES_TRIPLE) {
            snprintf(tmp, sizeof(tmp), "BIG WIN! +$%-5ld", (long)snap->last_net);
        } else if (snap->result_code == SLOTS_RES_PAIR) {
            snprintf(tmp, sizeof(tmp), "PAIR BACK $%-5ld", (long)snap->last_net);
        } else {
            snprintf(tmp, sizeof(tmp), "NO LUCK! -$%-5ld", (long)(-snap->last_net));
        }
        memcpy(row1, tmp, LCD_COLS);
        break;
    }
}

const game_ops_t g_slots_ops = {
    .menu_title = "9.LUCKY 777",
    .pack = SYM_PACK_SLOTS,
    .enter = slots_enter,
    .stop = slots_stop,
    .on_input = slots_on_input,
    .on_timer = slots_on_timer,
    .render = slots_render,
};
