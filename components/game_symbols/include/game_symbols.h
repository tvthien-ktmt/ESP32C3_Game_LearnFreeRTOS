#ifndef GAME_SYMBOLS_H
#define GAME_SYMBOLS_H

#include <stdint.h>
#include "CLCD_I2C.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SYM_PACK_MENU = 0,
    SYM_PACK_RPS,
    SYM_PACK_MEMORY,
    SYM_PACK_SHOOTER
} game_symbol_pack_t;

/* --------------------------------------------------------------------------
 * Common HD44780 CGROM Characters
 * -------------------------------------------------------------------------- */
#define SYM_EMPTY       ((uint8_t)' ')
#define SYM_HIDDEN      ((uint8_t)0xFF) // Solid 5x8 block
#define SYM_ARROW_RIGHT ((uint8_t)0x7E) // Right arrow '->' in CGROM
#define SYM_SCORE_ICON  ((uint8_t)'$')

/* --------------------------------------------------------------------------
 * Menu Custom Icons (CGRAM 1)
 * -------------------------------------------------------------------------- */
#define MENU_SYM_CURSOR ((uint8_t)1)

/* --------------------------------------------------------------------------
 * Game 1: Rock-Paper-Scissors (CGRAM 1..4)
 * -------------------------------------------------------------------------- */
#define RPS_SYM_SCISSORS ((uint8_t)1)
#define RPS_SYM_ROCK     ((uint8_t)2)
#define RPS_SYM_PAPER    ((uint8_t)3)
#define RPS_SYM_LEVEL    ((uint8_t)4)

typedef enum {
    RPS_SCISSORS = 0,
    RPS_ROCK     = 1,
    RPS_PAPER    = 2,
    RPS_NONE     = 0xFF
} rps_choice_t;

typedef enum {
    RPS_OUTCOME_PENDING = 0,
    RPS_OUTCOME_WIN,
    RPS_OUTCOME_LOSE,
    RPS_OUTCOME_DRAW
} rps_outcome_t;

/* --------------------------------------------------------------------------
 * Game 2: Memory Sequence (CGRAM 1..4)
 * -------------------------------------------------------------------------- */
#define MEM_CGRAM_SQUARE   ((uint8_t)1)
#define MEM_CGRAM_TRIANGLE ((uint8_t)2)
#define MEM_CGRAM_CROSS    ((uint8_t)3)
#define MEM_CGRAM_CURSOR   ((uint8_t)4)

typedef enum {
    MEM_SYM_SQUARE   = 0,
    MEM_SYM_TRIANGLE = 1,
    MEM_SYM_CROSS    = 2,
    MEM_SYM_NONE     = 0xFF
} mem_symbol_t;

/* --------------------------------------------------------------------------
 * Game 3: Brick Shooter (CGRAM 0..7 + CGROM)
 * -------------------------------------------------------------------------- */
#define SHOOTER_CAR_TOP       ((uint8_t)0)    // Top: player car, Bottom: empty
#define SHOOTER_CAR_BOT       ((uint8_t)1)    // Top: empty, Bottom: player car
#define SHOOTER_BRICK_BRICK   ((uint8_t)2)    // Top: brick, Bottom: brick
#define SHOOTER_BRICK_BULLET  ((uint8_t)3)    // Top: brick, Bottom: bullet
#define SHOOTER_BULLET_BRICK  ((uint8_t)4)    // Top: bullet, Bottom: brick
#define SHOOTER_EMPTY_BULLET  ((uint8_t)5)    // Top: empty, Bottom: bullet
#define SHOOTER_BULLET_EMPTY  ((uint8_t)6)    // Top: bullet, Bottom: empty
#define SHOOTER_WALL          ((uint8_t)7)    // Checkerboard wall
#define SHOOTER_BRICK_TOP     ((uint8_t)0xDF) // CGROM top brick dot
#define SHOOTER_BRICK_BOT     ((uint8_t)0xA1) // CGROM bottom brick dot
#define SHOOTER_SPACE         ((uint8_t)0x20) // Space

/* --------------------------------------------------------------------------
 * Glyph Tables & Helpers
 * -------------------------------------------------------------------------- */
extern const uint8_t GLYPH_PLAY_ARROW[8];

/* Rock-Paper-Scissors glyphs */
extern const uint8_t GLYPH_RPS_SCISSORS[8];
extern const uint8_t GLYPH_RPS_ROCK[8];
extern const uint8_t GLYPH_RPS_PAPER[8];

/* Memory Sequence glyphs */
extern const uint8_t GLYPH_MEM_SQUARE[8];
extern const uint8_t GLYPH_MEM_TRIANGLE[8];
extern const uint8_t GLYPH_MEM_CROSS[8];

/* Brick Shooter glyphs */
extern const uint8_t GLYPH_SHOOTER_CAR_TOP[8];
extern const uint8_t GLYPH_SHOOTER_CAR_BOT[8];
extern const uint8_t GLYPH_SHOOTER_BRICK_BRICK[8];
extern const uint8_t GLYPH_SHOOTER_BRICK_BULLET[8];
extern const uint8_t GLYPH_SHOOTER_BULLET_BRICK[8];
extern const uint8_t GLYPH_SHOOTER_EMPTY_BULLET[8];
extern const uint8_t GLYPH_SHOOTER_BULLET_EMPTY[8];
extern const uint8_t GLYPH_SHOOTER_WALL[8];

/**
 * @brief Upload the CGRAM character set required by the active screen/game.
 */
void game_symbols_load_pack(CLCD_I2C_Name *lcd, game_symbol_pack_t pack);

/* Rock-Paper-Scissors helpers */
uint8_t game_symbols_rps_to_char(rps_choice_t choice);
const char *game_symbols_rps_name(rps_choice_t choice);
rps_outcome_t game_symbols_rps_evaluate(rps_choice_t user, rps_choice_t comp);

/* Memory Sequence helpers */
uint8_t game_symbols_mem_to_char(mem_symbol_t sym);
const char *game_symbols_mem_name(mem_symbol_t sym);

#ifdef __cplusplus
}
#endif

#endif // GAME_SYMBOLS_H
