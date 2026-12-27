#ifndef GAME_SYMBOLS_H
#define GAME_SYMBOLS_H

#include <stdint.h>
#include "CLCD_I2C.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SYM_PACK_MENU = 0,
    SYM_PACK_RPS,
    SYM_PACK_MEMORY,
    SYM_PACK_SHOOTER,
    SYM_PACK_DINO,
    SYM_PACK_MOLE,
    SYM_PACK_RUSH,
    SYM_PACK_RHYTHM,
    SYM_PACK_FLAPPY,
    SYM_PACK_SLOTS,
    SYM_PACK_FX
} game_symbol_pack_t;

/* --------------------------------------------------------------------------
 * Common HD44780 CGROM Characters
 * -------------------------------------------------------------------------- */
#define SYM_EMPTY       ((uint8_t)' ')
#define SYM_HIDDEN      ((uint8_t)0xFF) // Solid 5x8 block
#define SYM_ARROW_RIGHT ((uint8_t)0x7E) // Right arrow '->' in CGROM
#define SYM_SCORE_ICON  ((uint8_t)'$')

/* --------------------------------------------------------------------------
 * Menu Custom Icons (CGRAM 1, plus slot 7 for dynamic preview)
 * -------------------------------------------------------------------------- */
#define MENU_SYM_CURSOR  ((uint8_t)1)
#define MENU_SYM_PREVIEW ((uint8_t)7)

/* --------------------------------------------------------------------------
 * FX / Boot / Achievement / Game Over Icons (CGRAM 0..7)
 * -------------------------------------------------------------------------- */
#define FX_SYM_SPARK_1   ((uint8_t)0)
#define FX_SYM_SPARK_2   ((uint8_t)1)
#define FX_SYM_SPARK_3   ((uint8_t)2)
#define FX_SYM_TROPHY    ((uint8_t)3)
#define FX_SYM_JOY_L     ((uint8_t)4)
#define FX_SYM_JOY_R     ((uint8_t)5)
#define FX_SYM_SKULL     ((uint8_t)6)
#define FX_SYM_HEART     ((uint8_t)7)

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
#define SHOOTER_BULLET_BULLET ((uint8_t)7)    // Top: bullet, Bottom: bullet
#define SHOOTER_BRICK_TOP     ((uint8_t)0xDF) // CGROM top brick dot
#define SHOOTER_BRICK_BOT     ((uint8_t)0xA1) // CGROM bottom brick dot
#define SHOOTER_SPACE         ((uint8_t)0x20) // Space

/* --------------------------------------------------------------------------
 * Game 4: Dino Run (CGRAM 0..6)
 * -------------------------------------------------------------------------- */
#define DINO_SYM_RUN_A        ((uint8_t)0)
#define DINO_SYM_RUN_B        ((uint8_t)1)
#define DINO_SYM_DUCK         ((uint8_t)2)
#define DINO_SYM_CACTUS_1     ((uint8_t)3)
#define DINO_SYM_CACTUS_2     ((uint8_t)4)
#define DINO_SYM_BIRD         ((uint8_t)5)
#define DINO_SYM_LEVEL        ((uint8_t)6)

/* --------------------------------------------------------------------------
 * Game 5: Whack-a-Mole (CGRAM 0..5)
 * -------------------------------------------------------------------------- */
#define MOLE_SYM_HOLE         ((uint8_t)0)
#define MOLE_SYM_NORMAL       ((uint8_t)1)
#define MOLE_SYM_GOLD         ((uint8_t)2)
#define MOLE_SYM_BOMB         ((uint8_t)3)
#define MOLE_SYM_HIT          ((uint8_t)4)
#define MOLE_SYM_BAR          ((uint8_t)5)

/* --------------------------------------------------------------------------
 * Game 6: Highway Rush (CGRAM 0..7; slot 0 reused for dynamic composite)
 * -------------------------------------------------------------------------- */
#define RUSH_CAR_DYN          ((uint8_t)0)
#define RUSH_OBS_BOTH         ((uint8_t)2)
#define RUSH_OBS_TOP          ((uint8_t)3)
#define RUSH_OBS_BOT          ((uint8_t)4)
#define RUSH_COIN_TOP         ((uint8_t)5)
#define RUSH_COIN_BOT         ((uint8_t)6)
#define RUSH_WALL             ((uint8_t)7)

/* --------------------------------------------------------------------------
 * Game 7: Rhythm Beat (CGRAM 0..5)
 * -------------------------------------------------------------------------- */
#define RHY_SYM_HEART         ((uint8_t)0)
#define RHY_SYM_NOTE_TOP      ((uint8_t)1)
#define RHY_SYM_NOTE_BOT      ((uint8_t)2)
#define RHY_SYM_NOTE_LOW      ((uint8_t)3)
#define RHY_SYM_COIN_TOP      ((uint8_t)4)
#define RHY_SYM_COIN_BOT      ((uint8_t)5)

/* --------------------------------------------------------------------------
 * Game 8: Flappy Cave (CGRAM 0..7; slot 0 reused for dynamic composite)
 * -------------------------------------------------------------------------- */
#define FLAP_BIRD_DYN         ((uint8_t)0)
#define FLAP_PIPE_BOTH        ((uint8_t)2)
#define FLAP_PIPE_TOP         ((uint8_t)3)
#define FLAP_PIPE_BOT         ((uint8_t)4)
#define FLAP_COIN_TOP         ((uint8_t)5)
#define FLAP_COIN_BOT         ((uint8_t)6)
#define FLAP_WALL             ((uint8_t)7)

/* --------------------------------------------------------------------------
 * Game 9: Lucky 777 Slots (CGRAM 0..3)
 * -------------------------------------------------------------------------- */
#define SLOT_SYM_STAR         ((uint8_t)0)
#define SLOT_SYM_DIAMOND      ((uint8_t)1)
#define SLOT_SYM_HEART        ((uint8_t)2)
#define SLOT_SYM_CROWN        ((uint8_t)3)

/* --------------------------------------------------------------------------
 * Glyph Tables & Helpers
 * -------------------------------------------------------------------------- */
extern const uint8_t GLYPH_PLAY_ARROW[8];
extern const uint8_t GLYPH_HUD_WALL[8];

/* Rock-Paper-Scissors glyphs */
extern const uint8_t GLYPH_RPS_SCISSORS[8];
extern const uint8_t GLYPH_RPS_ROCK[8];
extern const uint8_t GLYPH_RPS_PAPER[8];

/* Memory Sequence glyphs */
extern const uint8_t GLYPH_MEM_SQUARE[8];
extern const uint8_t GLYPH_MEM_TRIANGLE[8];
extern const uint8_t GLYPH_MEM_CROSS[8];

/* Player & Composite glyphs for Shooter/Rush/Flappy */
extern const uint8_t GLYPH_SHOOTER_CAR_TOP[8];
extern const uint8_t GLYPH_SHOOTER_CAR_BOT[8];
extern const uint8_t GLYPH_SKIN_CAR_TOP[8];
extern const uint8_t GLYPH_SKIN_CAR_BOT[8];
extern const uint8_t GLYPH_RUSH_OBS_TOP[8];
extern const uint8_t GLYPH_RUSH_OBS_BOT[8];
extern const uint8_t GLYPH_RUSH_COIN_TOP[8];
extern const uint8_t GLYPH_RUSH_COIN_BOT[8];

extern const uint8_t GLYPH_FLAP_BIRD_TOP[8];
extern const uint8_t GLYPH_FLAP_BIRD_BOT[8];
extern const uint8_t GLYPH_SKIN_BIRD_TOP[8];
extern const uint8_t GLYPH_SKIN_BIRD_BOT[8];
extern const uint8_t GLYPH_FLAP_PIPE_TOP[8];
extern const uint8_t GLYPH_FLAP_PIPE_BOT[8];

/* Pro Skin preview glyphs */
extern const uint8_t GLYPH_SKIN_DINO_A[8];
extern const uint8_t GLYPH_SKIN_DINO_B[8];
extern const uint8_t GLYPH_FX_TROPHY[8];
extern const uint8_t GLYPH_SKIN_CAR_PREVIEW[8];
extern const uint8_t GLYPH_SKIN_BIRD_PREVIEW[8];

/**
 * @brief Upload the CGRAM character set required by the active screen/game.
 */
esp_err_t game_symbols_load_pack(CLCD_I2C_Name *lcd, game_symbol_pack_t pack, uint8_t skin_id);

/* Rock-Paper-Scissors helpers */
uint8_t game_symbols_rps_to_char(rps_choice_t choice);
const char *game_symbols_rps_name(rps_choice_t choice);

/* Memory Sequence helpers */
uint8_t game_symbols_mem_to_char(mem_symbol_t sym);
const char *game_symbols_mem_name(mem_symbol_t sym);

#ifdef __cplusplus
}
#endif

#endif // GAME_SYMBOLS_H
