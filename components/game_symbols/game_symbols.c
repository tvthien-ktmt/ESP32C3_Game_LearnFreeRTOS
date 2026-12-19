#include "game_symbols.h"

const uint8_t GLYPH_PLAY_ARROW[8] = {
    0x08, 0x0C, 0x0E, 0x0F, 0x0E, 0x0C, 0x08, 0x00
};

/* --------------------------------------------------------------------------
 * Game 1: Rock - Paper - Scissors
 * -------------------------------------------------------------------------- */
const uint8_t GLYPH_RPS_SCISSORS[8] = {
    0x11, 0x0A, 0x04, 0x0E, 0x15, 0x15, 0x0A, 0x00
};

const uint8_t GLYPH_RPS_ROCK[8] = {
    0x1F, 0x1F, 0x1F, 0x04, 0x04, 0x04, 0x04, 0x00
};

const uint8_t GLYPH_RPS_PAPER[8] = {
    0x0E, 0x11, 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x00
};

/* --------------------------------------------------------------------------
 * Game 2: Memory Sequence (Square - Triangle - Cross)
 * -------------------------------------------------------------------------- */
const uint8_t GLYPH_MEM_SQUARE[8] = {
    0x00, 0x1F, 0x11, 0x11, 0x11, 0x1F, 0x00, 0x00
};

const uint8_t GLYPH_MEM_TRIANGLE[8] = {
    0x00, 0x01, 0x03, 0x07, 0x0F, 0x1F, 0x00, 0x00
};

const uint8_t GLYPH_MEM_CROSS[8] = {
    0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00, 0x00
};

/* --------------------------------------------------------------------------
 * Game 3: Brick Shooter
 * -------------------------------------------------------------------------- */
const uint8_t GLYPH_SHOOTER_CAR_TOP[8] = {
    0x00, 0x1E, 0x0F, 0x1E, 0x00, 0x00, 0x00, 0x00
};

const uint8_t GLYPH_SHOOTER_CAR_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1E, 0x0F, 0x1E
};

const uint8_t GLYPH_SHOOTER_BRICK_BRICK[8] = {
    0x0E, 0x0A, 0x0E, 0x00, 0x00, 0x0E, 0x0A, 0x0E
};

const uint8_t GLYPH_SHOOTER_BRICK_BULLET[8] = {
    0x0E, 0x0A, 0x0E, 0x00, 0x00, 0x00, 0x0E, 0x00
};

const uint8_t GLYPH_SHOOTER_BULLET_BRICK[8] = {
    0x00, 0x0E, 0x00, 0x00, 0x00, 0x0E, 0x0A, 0x0E
};

const uint8_t GLYPH_SHOOTER_EMPTY_BULLET[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x00
};

const uint8_t GLYPH_SHOOTER_BULLET_EMPTY[8] = {
    0x00, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

const uint8_t GLYPH_SHOOTER_WALL[8] = {
    0x15, 0x0A, 0x15, 0x0A, 0x15, 0x0A, 0x15, 0x0A
};

/* --------------------------------------------------------------------------
 * Game 4: Dino Run
 * -------------------------------------------------------------------------- */
static const uint8_t GLYPH_DINO_RUN_A[8] = {
    0x07, 0x05, 0x07, 0x16, 0x1F, 0x0E, 0x08, 0x0C
};
static const uint8_t GLYPH_DINO_RUN_B[8] = {
    0x07, 0x05, 0x07, 0x16, 0x1F, 0x0E, 0x02, 0x03
};
static const uint8_t GLYPH_DINO_DUCK[8] = {
    0x00, 0x00, 0x00, 0x07, 0x1D, 0x1F, 0x0A, 0x0A
};
static const uint8_t GLYPH_DINO_CACTUS_1[8] = {
    0x04, 0x05, 0x15, 0x15, 0x1E, 0x04, 0x04, 0x0E
};
static const uint8_t GLYPH_DINO_CACTUS_2[8] = {
    0x04, 0x15, 0x15, 0x0E, 0x04, 0x17, 0x14, 0x1F
};
static const uint8_t GLYPH_DINO_BIRD[8] = {
    0x00, 0x0C, 0x1E, 0x0F, 0x06, 0x00, 0x00, 0x00
};

/* --------------------------------------------------------------------------
 * Game 5: Whack-a-Mole
 * -------------------------------------------------------------------------- */
static const uint8_t GLYPH_MOLE_HOLE[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x1F, 0x1F
};
static const uint8_t GLYPH_MOLE_NORMAL[8] = {
    0x0E, 0x1F, 0x15, 0x1F, 0x1B, 0x1F, 0x0E, 0x1F
};
static const uint8_t GLYPH_MOLE_GOLD[8] = {
    0x15, 0x1F, 0x0E, 0x15, 0x1F, 0x1B, 0x0E, 0x1F
};
static const uint8_t GLYPH_MOLE_BOMB[8] = {
    0x02, 0x04, 0x0E, 0x1F, 0x1B, 0x1F, 0x0E, 0x00
};
static const uint8_t GLYPH_MOLE_HIT[8] = {
    0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x00, 0x0E, 0x1F
};
static const uint8_t GLYPH_MOLE_BAR[8] = {
    0x00, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x00, 0x00
};

/* --------------------------------------------------------------------------
 * Game 6: Highway Rush (4-lane sub-cell)
 * -------------------------------------------------------------------------- */
static const uint8_t GLYPH_RUSH_OBS_BOTH[8] = {
    0x1F, 0x11, 0x1F, 0x00, 0x00, 0x1F, 0x11, 0x1F
};
static const uint8_t GLYPH_RUSH_OBS_TOP[8] = {
    0x1F, 0x11, 0x1F, 0x00, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t GLYPH_RUSH_OBS_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0x11, 0x1F
};
static const uint8_t GLYPH_RUSH_COIN_TOP[8] = {
    0x04, 0x0E, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t GLYPH_RUSH_COIN_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x0E, 0x04
};

/* --------------------------------------------------------------------------
 * Game 7: Rhythm Beat
 * -------------------------------------------------------------------------- */
static const uint8_t GLYPH_RHY_HEART[8] = {
    0x00, 0x0A, 0x1F, 0x1F, 0x1F, 0x0E, 0x04, 0x00
};
static const uint8_t GLYPH_RHY_NOTE_TOP[8] = {
    0x0E, 0x1F, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t GLYPH_RHY_NOTE_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x1F, 0x0E
};
static const uint8_t GLYPH_RHY_NOTE_LOW[8] = {
    0x00, 0x0E, 0x1F, 0x1F, 0x1F, 0x0E, 0x00, 0x00
};
static const uint8_t GLYPH_RHY_COIN_TOP[8] = {
    0x04, 0x0E, 0x15, 0x0E, 0x04, 0x00, 0x00, 0x00
};

/* --------------------------------------------------------------------------
 * Game 8: Flappy Cave
 * -------------------------------------------------------------------------- */
static const uint8_t GLYPH_FLAP_BIRD_TOP[8] = {
    0x06, 0x1F, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t GLYPH_FLAP_BIRD_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x1F, 0x0E
};
static const uint8_t GLYPH_FLAP_PIPE_BOTH[8] = {
    0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F
};
static const uint8_t GLYPH_FLAP_PIPE_TOP[8] = {
    0x1F, 0x1F, 0x1F, 0x0E, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t GLYPH_FLAP_PIPE_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x0E, 0x1F, 0x1F, 0x1F
};

/* --------------------------------------------------------------------------
 * Game 9: Lucky 777 Slots
 * -------------------------------------------------------------------------- */
static const uint8_t GLYPH_SLOT_STAR[8] = {
    0x04, 0x04, 0x1F, 0x0E, 0x0E, 0x15, 0x00, 0x00
};
static const uint8_t GLYPH_SLOT_DIAMOND[8] = {
    0x04, 0x0E, 0x1F, 0x1F, 0x0E, 0x04, 0x00, 0x00
};
static const uint8_t GLYPH_SLOT_CROWN[8] = {
    0x00, 0x15, 0x15, 0x1F, 0x1F, 0x1F, 0x00, 0x00
};

void game_symbols_load_pack(CLCD_I2C_Name *lcd, game_symbol_pack_t pack)
{
    if (!lcd) {
        return;
    }

    switch (pack) {
    case SYM_PACK_MENU:
        CLCD_I2C_CreateChar(lcd, MENU_SYM_CURSOR, GLYPH_PLAY_ARROW);
        break;

    case SYM_PACK_RPS:
        CLCD_I2C_CreateChar(lcd, RPS_SYM_SCISSORS, GLYPH_RPS_SCISSORS);
        CLCD_I2C_CreateChar(lcd, RPS_SYM_ROCK, GLYPH_RPS_ROCK);
        CLCD_I2C_CreateChar(lcd, RPS_SYM_PAPER, GLYPH_RPS_PAPER);
        CLCD_I2C_CreateChar(lcd, RPS_SYM_LEVEL, GLYPH_PLAY_ARROW);
        break;

    case SYM_PACK_MEMORY:
        CLCD_I2C_CreateChar(lcd, MEM_CGRAM_SQUARE, GLYPH_MEM_SQUARE);
        CLCD_I2C_CreateChar(lcd, MEM_CGRAM_TRIANGLE, GLYPH_MEM_TRIANGLE);
        CLCD_I2C_CreateChar(lcd, MEM_CGRAM_CROSS, GLYPH_MEM_CROSS);
        CLCD_I2C_CreateChar(lcd, MEM_CGRAM_CURSOR, GLYPH_PLAY_ARROW);
        break;

    case SYM_PACK_SHOOTER:
        CLCD_I2C_CreateChar(lcd, SHOOTER_CAR_TOP, GLYPH_SHOOTER_CAR_TOP);
        CLCD_I2C_CreateChar(lcd, SHOOTER_CAR_BOT, GLYPH_SHOOTER_CAR_BOT);
        CLCD_I2C_CreateChar(lcd, SHOOTER_BRICK_BRICK, GLYPH_SHOOTER_BRICK_BRICK);
        CLCD_I2C_CreateChar(lcd, SHOOTER_BRICK_BULLET, GLYPH_SHOOTER_BRICK_BULLET);
        CLCD_I2C_CreateChar(lcd, SHOOTER_BULLET_BRICK, GLYPH_SHOOTER_BULLET_BRICK);
        CLCD_I2C_CreateChar(lcd, SHOOTER_EMPTY_BULLET, GLYPH_SHOOTER_EMPTY_BULLET);
        CLCD_I2C_CreateChar(lcd, SHOOTER_BULLET_EMPTY, GLYPH_SHOOTER_BULLET_EMPTY);
        CLCD_I2C_CreateChar(lcd, SHOOTER_WALL, GLYPH_SHOOTER_WALL);
        break;

    case SYM_PACK_DINO:
        CLCD_I2C_CreateChar(lcd, DINO_SYM_RUN_A, GLYPH_DINO_RUN_A);
        CLCD_I2C_CreateChar(lcd, DINO_SYM_RUN_B, GLYPH_DINO_RUN_B);
        CLCD_I2C_CreateChar(lcd, DINO_SYM_DUCK, GLYPH_DINO_DUCK);
        CLCD_I2C_CreateChar(lcd, DINO_SYM_CACTUS_1, GLYPH_DINO_CACTUS_1);
        CLCD_I2C_CreateChar(lcd, DINO_SYM_CACTUS_2, GLYPH_DINO_CACTUS_2);
        CLCD_I2C_CreateChar(lcd, DINO_SYM_BIRD, GLYPH_DINO_BIRD);
        CLCD_I2C_CreateChar(lcd, DINO_SYM_LEVEL, GLYPH_PLAY_ARROW);
        break;

    case SYM_PACK_MOLE:
        CLCD_I2C_CreateChar(lcd, MOLE_SYM_HOLE, GLYPH_MOLE_HOLE);
        CLCD_I2C_CreateChar(lcd, MOLE_SYM_NORMAL, GLYPH_MOLE_NORMAL);
        CLCD_I2C_CreateChar(lcd, MOLE_SYM_GOLD, GLYPH_MOLE_GOLD);
        CLCD_I2C_CreateChar(lcd, MOLE_SYM_BOMB, GLYPH_MOLE_BOMB);
        CLCD_I2C_CreateChar(lcd, MOLE_SYM_HIT, GLYPH_MOLE_HIT);
        CLCD_I2C_CreateChar(lcd, MOLE_SYM_BAR, GLYPH_MOLE_BAR);
        break;

    case SYM_PACK_RUSH:
        CLCD_I2C_CreateChar(lcd, RUSH_CAR_TOP, GLYPH_SHOOTER_CAR_TOP);
        CLCD_I2C_CreateChar(lcd, RUSH_CAR_BOT, GLYPH_SHOOTER_CAR_BOT);
        CLCD_I2C_CreateChar(lcd, RUSH_OBS_BOTH, GLYPH_RUSH_OBS_BOTH);
        CLCD_I2C_CreateChar(lcd, RUSH_OBS_TOP, GLYPH_RUSH_OBS_TOP);
        CLCD_I2C_CreateChar(lcd, RUSH_OBS_BOT, GLYPH_RUSH_OBS_BOT);
        CLCD_I2C_CreateChar(lcd, RUSH_COIN_TOP, GLYPH_RUSH_COIN_TOP);
        CLCD_I2C_CreateChar(lcd, RUSH_COIN_BOT, GLYPH_RUSH_COIN_BOT);
        CLCD_I2C_CreateChar(lcd, RUSH_WALL, GLYPH_SHOOTER_WALL);
        break;

    case SYM_PACK_RHYTHM:
        CLCD_I2C_CreateChar(lcd, RHY_SYM_HEART, GLYPH_RHY_HEART);
        CLCD_I2C_CreateChar(lcd, RHY_SYM_NOTE_TOP, GLYPH_RHY_NOTE_TOP);
        CLCD_I2C_CreateChar(lcd, RHY_SYM_NOTE_BOT, GLYPH_RHY_NOTE_BOT);
        CLCD_I2C_CreateChar(lcd, RHY_SYM_NOTE_LOW, GLYPH_RHY_NOTE_LOW);
        CLCD_I2C_CreateChar(lcd, RHY_SYM_COIN_TOP, GLYPH_RHY_COIN_TOP);
        CLCD_I2C_CreateChar(lcd, RHY_SYM_COIN_BOT, GLYPH_RUSH_COIN_BOT);
        break;

    case SYM_PACK_FLAPPY:
        CLCD_I2C_CreateChar(lcd, FLAP_BIRD_TOP, GLYPH_FLAP_BIRD_TOP);
        CLCD_I2C_CreateChar(lcd, FLAP_BIRD_BOT, GLYPH_FLAP_BIRD_BOT);
        CLCD_I2C_CreateChar(lcd, FLAP_PIPE_BOTH, GLYPH_FLAP_PIPE_BOTH);
        CLCD_I2C_CreateChar(lcd, FLAP_PIPE_TOP, GLYPH_FLAP_PIPE_TOP);
        CLCD_I2C_CreateChar(lcd, FLAP_PIPE_BOT, GLYPH_FLAP_PIPE_BOT);
        CLCD_I2C_CreateChar(lcd, FLAP_COIN_TOP, GLYPH_RUSH_COIN_TOP);
        CLCD_I2C_CreateChar(lcd, FLAP_COIN_BOT, GLYPH_RUSH_COIN_BOT);
        CLCD_I2C_CreateChar(lcd, FLAP_WALL, GLYPH_SHOOTER_WALL);
        break;

    case SYM_PACK_SLOTS:
        CLCD_I2C_CreateChar(lcd, SLOT_SYM_STAR, GLYPH_SLOT_STAR);
        CLCD_I2C_CreateChar(lcd, SLOT_SYM_DIAMOND, GLYPH_SLOT_DIAMOND);
        CLCD_I2C_CreateChar(lcd, SLOT_SYM_HEART, GLYPH_RHY_HEART);
        CLCD_I2C_CreateChar(lcd, SLOT_SYM_CROWN, GLYPH_SLOT_CROWN);
        break;
    }
}

uint8_t game_symbols_rps_to_char(rps_choice_t choice)
{
    switch (choice) {
    case RPS_SCISSORS:
        return RPS_SYM_SCISSORS;
    case RPS_ROCK:
        return RPS_SYM_ROCK;
    case RPS_PAPER:
        return RPS_SYM_PAPER;
    default:
        return SYM_EMPTY;
    }
}

const char *game_symbols_rps_name(rps_choice_t choice)
{
    switch (choice) {
    case RPS_SCISSORS:
        return "SCISSORS";
    case RPS_ROCK:
        return "ROCK";
    case RPS_PAPER:
        return "PAPER";
    default:
        return "NONE";
    }
}

rps_outcome_t game_symbols_rps_evaluate(rps_choice_t user, rps_choice_t comp)
{
    if (user == RPS_NONE || comp == RPS_NONE) {
        return RPS_OUTCOME_PENDING;
    }
    if (user == comp) {
        return RPS_OUTCOME_DRAW;
    }
    if ((user == RPS_SCISSORS && comp == RPS_PAPER) ||
        (user == RPS_ROCK && comp == RPS_SCISSORS) ||
        (user == RPS_PAPER && comp == RPS_ROCK)) {
        return RPS_OUTCOME_WIN;
    }
    return RPS_OUTCOME_LOSE;
}

uint8_t game_symbols_mem_to_char(mem_symbol_t sym)
{
    switch (sym) {
    case MEM_SYM_SQUARE:
        return MEM_CGRAM_SQUARE;
    case MEM_SYM_TRIANGLE:
        return MEM_CGRAM_TRIANGLE;
    case MEM_SYM_CROSS:
        return MEM_CGRAM_CROSS;
    default:
        return SYM_EMPTY;
    }
}

const char *game_symbols_mem_name(mem_symbol_t sym)
{
    switch (sym) {
    case MEM_SYM_SQUARE:
        return "SQUARE";
    case MEM_SYM_TRIANGLE:
        return "TRIANGLE";
    case MEM_SYM_CROSS:
        return "CROSS";
    default:
        return "NONE";
    }
}
