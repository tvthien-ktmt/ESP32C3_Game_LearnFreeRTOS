#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game_logic.h"

static void test_slots_house_edge(void)
{
    uint32_t total = 0U;
    for (uint8_t a = 0U; a < 5U; a++) {
        for (uint8_t b = 0U; b < 5U; b++) {
            for (uint8_t c = 0U; c < 5U; c++) {
                uint8_t reels[3] = {a, b, c};
                uint8_t code = 0U;
                total += logic_slots_payout(reels, 1U, &code);
            }
        }
    }
    /* 1*20 + 1*10 + 3*5 + 60*1 = 105 < 125 (84% RTP) */
    assert(total == 105U);
    assert(total < 125U);

    uint8_t code = 0U;
    uint8_t r777[3] = {0, 0, 0};
    assert(logic_slots_payout(r777, 20U, &code) == 400U && code == SLOTS_RES_JACKPOT);
    uint8_t rpair[3] = {2, 2, 4};
    assert(logic_slots_payout(rpair, 20U, &code) == 20U && code == SLOTS_RES_PAIR);
    uint8_t rmiss[3] = {1, 2, 3};
    assert(logic_slots_payout(rmiss, 20U, &code) == 0U && code == SLOTS_RES_LOSE);
}

static void test_rps_rules(void)
{
    assert(logic_rps_evaluate(LOGIC_RPS_SCISSORS, LOGIC_RPS_PAPER) == LOGIC_RPS_WIN);
    assert(logic_rps_evaluate(LOGIC_RPS_ROCK, LOGIC_RPS_SCISSORS) == LOGIC_RPS_WIN);
    assert(logic_rps_evaluate(LOGIC_RPS_PAPER, LOGIC_RPS_ROCK) == LOGIC_RPS_WIN);
    assert(logic_rps_evaluate(LOGIC_RPS_ROCK, LOGIC_RPS_ROCK) == LOGIC_RPS_DRAW);
    assert(logic_rps_evaluate(LOGIC_RPS_SCISSORS, LOGIC_RPS_ROCK) == LOGIC_RPS_LOSE);

    assert(!logic_rps_is_round_won(0U, 0U));
    assert(!logic_rps_is_round_won(3U, 3U));
    assert(logic_rps_is_round_won(4U, 3U));
    assert(!logic_rps_is_round_won(2U, 3U));
}

static void test_rush_safe_lane(void)
{
    for (uint8_t cur = 0U; cur <= 3U; cur++) {
        for (uint32_t rv = 0U; rv < 12U; rv++) {
            uint8_t next = logic_rush_next_safe_lane(cur, rv);
            assert(next <= 3U);
            int diff = (int)next - (int)cur;
            assert(diff >= -1 && diff <= 1);
        }
    }
}

static void test_shooter_pack_cell(void)
{
    assert(logic_shooter_pack_cell(SHOOTER_CELL_EMPTY, SHOOTER_CELL_EMPTY) == (uint8_t)' ');
    assert(logic_shooter_pack_cell(SHOOTER_CELL_BULLET, SHOOTER_CELL_BULLET) == 7U);
    assert(logic_shooter_pack_cell(SHOOTER_CELL_BRICK, SHOOTER_CELL_BULLET) == 3U);
    assert(logic_shooter_pack_cell(SHOOTER_CELL_BULLET, SHOOTER_CELL_BRICK) == 4U);
    assert(logic_shooter_pack_cell(SHOOTER_CELL_BRICK, SHOOTER_CELL_BRICK) == 2U);
    assert(logic_shooter_pack_cell(99U, 0U) == (uint8_t)' ');
}

static void test_compose_glyph_or(void)
{
    const uint8_t bird[8] = {0x06, 0x1F, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t pipe[8] = {0x00, 0x00, 0x00, 0x00, 0x0E, 0x1F, 0x1F, 0x1F};
    uint8_t out[8] = {0};
    logic_compose_glyph_or(bird, pipe, out);
    assert(out[0] == 0x06);
    assert(out[1] == 0x1F);
    assert(out[4] == 0x0E);
    assert(out[7] == 0x1F);
}

static void test_money_and_hud_formatting(void)
{
    uint8_t buf[4];
    logic_format_money_4cols(5U, buf);
    assert(memcmp(buf, "$ 05", 4) == 0);

    logic_format_money_4cols(250U, buf);
    assert(memcmp(buf, "$250", 4) == 0);

    logic_format_money_4cols(1000U, buf);
    assert(memcmp(buf, "$ 1k", 4) == 0);

    logic_format_money_4cols(99999U, buf);
    assert(memcmp(buf, "$99k", 4) == 0);

    logic_format_money_4cols(150000U, buf);
    assert(memcmp(buf, "$99k", 4) == 0);

    uint8_t row0[16];
    uint8_t row1[16];
    memset(row0, ' ', sizeof(row0));
    memset(row1, ' ', sizeof(row1));
    logic_hud_draw_level(row0, '|', 7U);
    assert(memcmp(&row0[13], "| 7", 3) == 0);

    logic_hud_draw_money(row1, 42U);
    assert(memcmp(&row1[13], "$42", 3) == 0);

    logic_hud_draw_money(row1, 1234U);
    assert(memcmp(&row1[13], "999", 3) == 0);

    uint8_t retry_row[16];
    logic_format_earned_retry(25U, retry_row);
    assert(memcmp(retry_row, "EARN: $25  RETRY", 16) == 0);
    logic_format_earned_retry(1250U, retry_row);
    assert(memcmp(retry_row, "EARN:$1250 RETRY", 16) == 0);
}

static void test_period_scaling(void)
{
    assert(logic_scale_period_ms(220U, 130U, 15U, 1U, GAME_DIFF_NORMAL) == 220U);
    assert(logic_scale_period_ms(220U, 130U, 15U, 20U, GAME_DIFF_NORMAL) == 130U);
    assert(logic_scale_period_ms(220U, 130U, 15U, 1U, GAME_DIFF_EASY) == 250U);
    assert(logic_scale_period_ms(220U, 130U, 15U, 1U, GAME_DIFF_HARD) == 195U);
}

int main(void)
{
    test_slots_house_edge();
    test_rps_rules();
    test_rush_safe_lane();
    test_shooter_pack_cell();
    test_compose_glyph_or();
    test_money_and_hud_formatting();
    test_period_scaling();
    printf("All host unit tests passed!\n");
    return 0;
}
