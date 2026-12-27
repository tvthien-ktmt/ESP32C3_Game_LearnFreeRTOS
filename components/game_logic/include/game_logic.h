#ifndef GAME_LOGIC_H
#define GAME_LOGIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LOGIC_LCD_COLS     16U
#define LOGIC_LCD_ROWS     2U
#define LOGIC_ARCADE_COLS  13U
#define LOGIC_SEQ_LEN      10U
#define LOGIC_MAX_WALLET   99999UL

typedef enum {
    GAME_DIFF_EASY   = 0,
    GAME_DIFF_NORMAL = 1,
    GAME_DIFF_HARD   = 2
} game_difficulty_t;

typedef enum {
    SHOOTER_CELL_EMPTY  = 0,
    SHOOTER_CELL_BULLET = 1,
    SHOOTER_CELL_BRICK  = 2,
    SHOOTER_CELL_PLAYER = 3
} shooter_cell_t;

typedef enum {
    RUSH_CELL_EMPTY = 0,
    RUSH_CELL_ENEMY = 1,
    RUSH_CELL_COIN  = 2
} rush_cell_t;

typedef enum {
    FLAPPY_CELL_EMPTY = 0,
    FLAPPY_CELL_PIPE  = 1,
    FLAPPY_CELL_COIN  = 2
} flappy_cell_t;

typedef enum {
    DINO_SKY_EMPTY = 0,
    DINO_SKY_BIRD  = 1,
    DINO_SKY_COIN  = 2
} dino_sky_cell_t;

typedef enum {
    DINO_GND_EMPTY    = 0,
    DINO_GND_CACTUS1  = 1,
    DINO_GND_CACTUS2  = 2,
    DINO_GND_COIN     = 3,
    DINO_GND_LOW_BIRD = 4
} dino_gnd_cell_t;

/* Pure RPS outcomes (matches rps_outcome_t values) */
enum {
    LOGIC_RPS_PENDING = 0,
    LOGIC_RPS_WIN     = 1,
    LOGIC_RPS_LOSE    = 2,
    LOGIC_RPS_DRAW    = 3
};

/* Pure RPS choices (matches rps_choice_t values) */
enum {
    LOGIC_RPS_SCISSORS = 0,
    LOGIC_RPS_ROCK     = 1,
    LOGIC_RPS_PAPER    = 2,
    LOGIC_RPS_NONE     = 0xFF
};

/* Pure Slots result codes */
enum {
    SLOTS_RES_LOSE    = 0,
    SLOTS_RES_PAIR    = 1,
    SLOTS_RES_TRIPLE  = 2,
    SLOTS_RES_MEGA    = 3,
    SLOTS_RES_JACKPOT = 4
};

/* Shared Shooter LCD character codes (verified via _Static_assert against game_symbols.h) */
enum {
    LOGIC_SHOOTER_SPACE         = 0x20,
    LOGIC_SHOOTER_BRICK_BRICK   = 2,
    LOGIC_SHOOTER_BRICK_BULLET  = 3,
    LOGIC_SHOOTER_BULLET_BRICK  = 4,
    LOGIC_SHOOTER_EMPTY_BULLET  = 5,
    LOGIC_SHOOTER_BULLET_EMPTY  = 6,
    LOGIC_SHOOTER_BULLET_BULLET = 7,
    LOGIC_SHOOTER_BRICK_BOT     = 0xA1,
    LOGIC_SHOOTER_BRICK_TOP     = 0xDF
};

/**
 * @brief Compute Slots payout for 3 reels (0..4) and bet.
 *        House edge: expected return = 105 / 125 = 84%.
 */
uint32_t logic_slots_payout(const uint8_t reels[3], uint32_t bet, uint8_t *out_result_code);

/**
 * @brief Evaluate one RPS turn; returns LOGIC_RPS_*.
 */
uint8_t logic_rps_evaluate(uint8_t user, uint8_t comp);

/**
 * @brief Round is won strictly when wins > loses.
 */
bool logic_rps_is_round_won(uint8_t win_count, uint8_t lose_count);

/**
 * @brief Pick next safe lane in Highway Rush with |next - last_safe| <= 1, clamped 0..3.
 */
uint8_t logic_rush_next_safe_lane(uint8_t last_safe, uint32_t rand_val);

/**
 * @brief Map two stacked Shooter cells (top, bot) to LCD character code.
 */
uint8_t logic_shooter_pack_cell(uint8_t top, uint8_t bot);

/**
 * @brief Bitwise-OR two 5x8 glyph bitmaps to compose player + obstacle in one CGRAM slot.
 */
void logic_compose_glyph_or(const uint8_t base[8], const uint8_t overlay[8], uint8_t out[8]);

/**
 * @brief Format wallet/money into 4 LCD columns: "$ 05", "$120", "$ 1k", "$99k".
 */
void logic_format_money_4cols(uint32_t money, uint8_t dst[4]);

/**
 * @brief Format 16-col game-over earned money line ("EARN: $xxx RETRY").
 */
void logic_format_earned_retry(uint32_t money, uint8_t row[LOGIC_LCD_COLS]);

/**
 * @brief Draw 3-column level HUD on row0[13..15] (divider + 2-digit level).
 */
void logic_hud_draw_level(uint8_t row0[LOGIC_LCD_COLS], uint8_t divider_char, uint32_t level);

/**
 * @brief Draw 3-column money HUD on row1[13..15] ("$99" or "999").
 */
void logic_hud_draw_money(uint8_t row1[LOGIC_LCD_COLS], uint32_t money);

/**
 * @brief Compute tick period scaled by level and difficulty, clamped at min_ms.
 */
uint32_t logic_scale_period_ms(uint32_t base_ms, uint32_t min_ms, uint32_t step_ms,
                               uint32_t level, game_difficulty_t diff);

#ifdef __cplusplus
}
#endif

#endif // GAME_LOGIC_H
