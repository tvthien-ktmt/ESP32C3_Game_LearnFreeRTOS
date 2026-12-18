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
