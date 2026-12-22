#include "game_logic.h"

#include <stdio.h>
#include <string.h>

/* Local character code constants matching game_symbols.h for host-independent builds */
#define GL_SPACE                ((uint8_t)0x20)
#define GL_SHOOTER_BRICK_BRICK  ((uint8_t)2)
#define GL_SHOOTER_BRICK_BULLET ((uint8_t)3)
#define GL_SHOOTER_BULLET_BRICK ((uint8_t)4)
#define GL_SHOOTER_EMPTY_BULLET ((uint8_t)5)
#define GL_SHOOTER_BULLET_EMPTY ((uint8_t)6)
#define GL_SHOOTER_BULLET_BOTH  ((uint8_t)7)
#define GL_SHOOTER_BRICK_TOP    ((uint8_t)0xDF)
#define GL_SHOOTER_BRICK_BOT    ((uint8_t)0xA1)

uint32_t logic_slots_payout(const uint8_t reels[3], uint32_t bet, uint8_t *out_result_code)
{
    uint8_t a = (uint8_t)(reels[0] % 5U);
    uint8_t b = (uint8_t)(reels[1] % 5U);
    uint8_t c = (uint8_t)(reels[2] % 5U);
    uint32_t payout = 0U;
    uint8_t code = SLOTS_RES_LOSE;

    if (a == b && b == c) {
        if (a == 0U) {
            payout = bet * 20U;
            code = SLOTS_RES_JACKPOT;
        } else if (a == 1U) {
            payout = bet * 10U;
            code = SLOTS_RES_MEGA;
        } else {
            payout = bet * 5U;
            code = SLOTS_RES_TRIPLE;
        }
    } else if (a == b || b == c || a == c) {
        payout = bet * 1U;
        code = SLOTS_RES_PAIR;
    }

    if (out_result_code != NULL) {
        *out_result_code = code;
    }
    return payout;
}

uint8_t logic_rps_evaluate(uint8_t user, uint8_t comp)
{
    if (user == LOGIC_RPS_NONE || comp == LOGIC_RPS_NONE) {
        return LOGIC_RPS_PENDING;
    }
    if (user == comp) {
        return LOGIC_RPS_DRAW;
    }
    if ((user == LOGIC_RPS_SCISSORS && comp == LOGIC_RPS_PAPER) ||
        (user == LOGIC_RPS_ROCK && comp == LOGIC_RPS_SCISSORS) ||
        (user == LOGIC_RPS_PAPER && comp == LOGIC_RPS_ROCK)) {
        return LOGIC_RPS_WIN;
    }
    return LOGIC_RPS_LOSE;
}

bool logic_rps_is_round_won(uint8_t win_count, uint8_t lose_count)
{
    return win_count > lose_count;
}

uint8_t logic_rush_next_safe_lane(uint8_t last_safe, uint32_t rand_val)
{
    int32_t cur = (last_safe <= 3U) ? (int32_t)last_safe : 1;
    int32_t delta = (int32_t)(rand_val % 3U) - 1;
    int32_t next = cur + delta;
    if (next < 0) {
        next = 0;
    } else if (next > 3) {
        next = 3;
    }
    return (uint8_t)next;
}

uint8_t logic_shooter_pack_cell(uint8_t top, uint8_t bot)
{
    static const uint8_t k_pair[3][3] = {
        {GL_SPACE,                GL_SHOOTER_EMPTY_BULLET, GL_SHOOTER_BRICK_BOT},
        {GL_SHOOTER_BULLET_EMPTY, GL_SHOOTER_BULLET_BOTH,  GL_SHOOTER_BULLET_BRICK},
        {GL_SHOOTER_BRICK_TOP,    GL_SHOOTER_BRICK_BULLET, GL_SHOOTER_BRICK_BRICK},
    };
    if (top < 3U && bot < 3U) {
        return k_pair[top][bot];
    }
    return GL_SPACE;
}

void logic_compose_glyph_or(const uint8_t base[8], const uint8_t overlay[8], uint8_t out[8])
{
    for (int r = 0; r < 8; r++) {
        uint8_t b = (base != NULL) ? base[r] : 0U;
        uint8_t o = (overlay != NULL) ? overlay[r] : 0U;
        out[r] = (uint8_t)(b | o);
    }
}

void logic_format_money_4cols(uint32_t money, uint8_t dst[4])
{
    char tmp[16];
    dst[0] = (uint8_t)'$';
    if (money < 100U) {
        snprintf(tmp, sizeof(tmp), " %02lu", (unsigned long)money);
        memcpy(&dst[1], tmp, 3U);
    } else if (money < 1000U) {
        snprintf(tmp, sizeof(tmp), "%03lu", (unsigned long)money);
        memcpy(&dst[1], tmp, 3U);
    } else if (money < 100000U) {
        snprintf(tmp, sizeof(tmp), "%2luk", (unsigned long)(money / 1000U));
        memcpy(&dst[1], tmp, 3U);
    } else {
        dst[1] = (uint8_t)'9';
        dst[2] = (uint8_t)'9';
        dst[3] = (uint8_t)'k';
    }
}

void logic_format_earned_retry(uint32_t money, uint8_t row[LOGIC_LCD_COLS])
{
    char tmp[24];
    if (money < 1000U) {
        snprintf(tmp, sizeof(tmp), "EARN: $%-3lu RETRY", (unsigned long)money);
    } else if (money < 10000U) {
        snprintf(tmp, sizeof(tmp), "EARN:$%-4lu RETRY", (unsigned long)money);
    } else {
        snprintf(tmp, sizeof(tmp), "EARN:$%-5lu  RTY",
                 (unsigned long)(money % 100000UL));
    }
    memcpy(row, tmp, LOGIC_LCD_COLS);
}

void logic_hud_draw_level(uint8_t row0[LOGIC_LCD_COLS], uint8_t divider_char, uint32_t level)
{
    char tmp[8];
    row0[13] = divider_char;
    snprintf(tmp, sizeof(tmp), "%2u", (unsigned)(level % 100U));
    row0[14] = (uint8_t)tmp[0];
    row0[15] = (uint8_t)tmp[1];
}

void logic_hud_draw_money(uint8_t row1[LOGIC_LCD_COLS], uint32_t money)
{
    char tmp[8];
    if (money < 100U) {
        row1[13] = (uint8_t)'$';
        snprintf(tmp, sizeof(tmp), "%2u", (unsigned)money);
        row1[14] = (uint8_t)tmp[0];
        row1[15] = (uint8_t)tmp[1];
    } else {
        uint32_t disp = (money > 999U) ? 999U : money;
        snprintf(tmp, sizeof(tmp), "%3u", (unsigned)disp);
        memcpy(&row1[13], tmp, 3U);
    }
}

uint32_t logic_scale_period_ms(uint32_t base_ms, uint32_t min_ms, uint32_t step_ms,
                               uint32_t level, game_difficulty_t diff)
{
    uint32_t adj_base = base_ms;
    uint32_t adj_min = min_ms;

    if (diff == GAME_DIFF_EASY) {
        adj_base += 30U;
        adj_min += 20U;
    } else if (diff == GAME_DIFF_HARD) {
        adj_base = (adj_base > 25U) ? (adj_base - 25U) : adj_min;
    }

    uint32_t dec = (level > 1U) ? ((level - 1U) * step_ms) : 0U;
    if (adj_base <= dec + adj_min) {
        return adj_min;
    }
    return adj_base - dec;
}
