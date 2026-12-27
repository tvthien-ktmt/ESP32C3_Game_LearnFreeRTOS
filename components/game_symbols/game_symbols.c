#include "game_symbols.h"

const uint8_t GLYPH_PLAY_ARROW[8] = {
    0x08, 0x0C, 0x0E, 0x0F, 0x0E, 0x0C, 0x08, 0x00
};

const uint8_t GLYPH_HUD_WALL[8] = {
    0x15, 0x0A, 0x15, 0x0A, 0x15, 0x0A, 0x15, 0x0A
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
 * Game 3: Brick Shooter & Player Car Skins
 * -------------------------------------------------------------------------- */
const uint8_t GLYPH_SHOOTER_CAR_TOP[8] = {
    0x00, 0x1E, 0x0F, 0x1E, 0x00, 0x00, 0x00, 0x00
};

const uint8_t GLYPH_SHOOTER_CAR_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1E, 0x0F, 0x1E
};

/* Distinct winged jet racer skin */
const uint8_t GLYPH_SKIN_CAR_TOP[8] = {
    0x18, 0x1E, 0x1F, 0x18, 0x00, 0x00, 0x00, 0x00
};

const uint8_t GLYPH_SKIN_CAR_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x18, 0x1F, 0x1E, 0x18
};

/* Full-cell centered preview for Shop/Inventory */
const uint8_t GLYPH_SKIN_CAR_PREVIEW[8] = {
    0x00, 0x18, 0x1C, 0x1F, 0x1F, 0x1C, 0x18, 0x00
};

static const uint8_t GLYPH_SHOOTER_BRICK_BRICK[8] = {
    0x0E, 0x0A, 0x0E, 0x00, 0x00, 0x0E, 0x0A, 0x0E
};

static const uint8_t GLYPH_SHOOTER_BRICK_BULLET[8] = {
    0x0E, 0x0A, 0x0E, 0x00, 0x00, 0x00, 0x0E, 0x00
};

static const uint8_t GLYPH_SHOOTER_BULLET_BRICK[8] = {
    0x00, 0x0E, 0x00, 0x00, 0x00, 0x0E, 0x0A, 0x0E
};

static const uint8_t GLYPH_SHOOTER_EMPTY_BULLET[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x00
};

static const uint8_t GLYPH_SHOOTER_BULLET_EMPTY[8] = {
    0x00, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t GLYPH_SHOOTER_BULLET_BULLET[8] = {
    0x00, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x00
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
/* Distinct crowned/armored Dino skin */
const uint8_t GLYPH_SKIN_DINO_A[8] = {
    0x0A, 0x0F, 0x0B, 0x1F, 0x1E, 0x0E, 0x0A, 0x0E
};
const uint8_t GLYPH_SKIN_DINO_B[8] = {
    0x0A, 0x0F, 0x0B, 0x1F, 0x1E, 0x0E, 0x04, 0x07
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
const uint8_t GLYPH_RUSH_OBS_TOP[8] = {
    0x1F, 0x11, 0x1F, 0x00, 0x00, 0x00, 0x00, 0x00
};
const uint8_t GLYPH_RUSH_OBS_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0x11, 0x1F
};
const uint8_t GLYPH_RUSH_COIN_TOP[8] = {
    0x04, 0x0E, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00
};
const uint8_t GLYPH_RUSH_COIN_BOT[8] = {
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
const uint8_t GLYPH_FLAP_BIRD_TOP[8] = {
    0x06, 0x1F, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00
};
const uint8_t GLYPH_FLAP_BIRD_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x1F, 0x0E
};
/* Distinct crowned Phoenix bird skin */
const uint8_t GLYPH_SKIN_BIRD_TOP[8] = {
    0x15, 0x1F, 0x0E, 0x04, 0x00, 0x00, 0x00, 0x00
};
const uint8_t GLYPH_SKIN_BIRD_BOT[8] = {
    0x00, 0x00, 0x00, 0x00, 0x15, 0x1F, 0x0E, 0x04
};

/* Full-cell centered preview for Shop/Inventory */
const uint8_t GLYPH_SKIN_BIRD_PREVIEW[8] = {
    0x00, 0x12, 0x1F, 0x1B, 0x1F, 0x0E, 0x04, 0x00
};
static const uint8_t GLYPH_FLAP_PIPE_BOTH[8] = {
    0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F
};
const uint8_t GLYPH_FLAP_PIPE_TOP[8] = {
    0x1F, 0x1F, 0x1F, 0x0E, 0x00, 0x00, 0x00, 0x00
};
const uint8_t GLYPH_FLAP_PIPE_BOT[8] = {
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

/* --------------------------------------------------------------------------
 * FX / Boot / Achievement / Game Over Custom Icons (5x8 CGRAM)
 * -------------------------------------------------------------------------- */
static const uint8_t GLYPH_FX_SPARK_1[8] = {
    0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00, 0x00
};
static const uint8_t GLYPH_FX_SPARK_2[8] = {
    0x15, 0x0E, 0x04, 0x1F, 0x04, 0x0E, 0x15, 0x00
};
static const uint8_t GLYPH_FX_SPARK_3[8] = {
    0x11, 0x00, 0x04, 0x00, 0x04, 0x00, 0x11, 0x00
};
const uint8_t GLYPH_FX_TROPHY[8] = {
    0x1F, 0x1F, 0x0E, 0x0E, 0x04, 0x04, 0x0E, 0x1F
};
static const uint8_t GLYPH_FX_JOY_L[8] = {
    0x07, 0x0F, 0x19, 0x1D, 0x19, 0x1F, 0x18, 0x00
};
static const uint8_t GLYPH_FX_JOY_R[8] = {
    0x1C, 0x1E, 0x15, 0x1F, 0x15, 0x1F, 0x03, 0x00
};
static const uint8_t GLYPH_FX_SKULL[8] = {
    0x0E, 0x1F, 0x15, 0x1F, 0x0E, 0x0A, 0x0E, 0x00
};

typedef struct {
    uint8_t slot;
    const uint8_t *glyph;
} cgram_entry_t;

static esp_err_t upload_entries(CLCD_I2C_Name *lcd, const cgram_entry_t *entries, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        esp_err_t err = CLCD_I2C_CreateChar(lcd, entries[i].slot, entries[i].glyph);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

esp_err_t game_symbols_load_pack(CLCD_I2C_Name *lcd, game_symbol_pack_t pack, uint8_t skin_id)
{
    if (!lcd) {
        return ESP_ERR_INVALID_ARG;
    }

    const bool pro = (skin_id > 0U);

    switch (pack) {
    case SYM_PACK_MENU: {
        const cgram_entry_t e[] = {
            {MENU_SYM_CURSOR, GLYPH_PLAY_ARROW},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_RPS: {
        const cgram_entry_t e[] = {
            {RPS_SYM_SCISSORS, GLYPH_RPS_SCISSORS},
            {RPS_SYM_ROCK, GLYPH_RPS_ROCK},
            {RPS_SYM_PAPER, GLYPH_RPS_PAPER},
            {RPS_SYM_LEVEL, GLYPH_PLAY_ARROW},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_MEMORY: {
        const cgram_entry_t e[] = {
            {MEM_CGRAM_SQUARE, GLYPH_MEM_SQUARE},
            {MEM_CGRAM_TRIANGLE, GLYPH_MEM_TRIANGLE},
            {MEM_CGRAM_CROSS, GLYPH_MEM_CROSS},
            {MEM_CGRAM_CURSOR, GLYPH_PLAY_ARROW},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_SHOOTER: {
        const cgram_entry_t e[] = {
            {SHOOTER_CAR_TOP, pro ? GLYPH_SKIN_CAR_TOP : GLYPH_SHOOTER_CAR_TOP},
            {SHOOTER_CAR_BOT, pro ? GLYPH_SKIN_CAR_BOT : GLYPH_SHOOTER_CAR_BOT},
            {SHOOTER_BRICK_BRICK, GLYPH_SHOOTER_BRICK_BRICK},
            {SHOOTER_BRICK_BULLET, GLYPH_SHOOTER_BRICK_BULLET},
            {SHOOTER_BULLET_BRICK, GLYPH_SHOOTER_BULLET_BRICK},
            {SHOOTER_EMPTY_BULLET, GLYPH_SHOOTER_EMPTY_BULLET},
            {SHOOTER_BULLET_EMPTY, GLYPH_SHOOTER_BULLET_EMPTY},
            {SHOOTER_BULLET_BULLET, GLYPH_SHOOTER_BULLET_BULLET},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_DINO: {
        const cgram_entry_t e[] = {
            {DINO_SYM_RUN_A, pro ? GLYPH_SKIN_DINO_A : GLYPH_DINO_RUN_A},
            {DINO_SYM_RUN_B, pro ? GLYPH_SKIN_DINO_B : GLYPH_DINO_RUN_B},
            {DINO_SYM_DUCK, GLYPH_DINO_DUCK},
            {DINO_SYM_CACTUS_1, GLYPH_DINO_CACTUS_1},
            {DINO_SYM_CACTUS_2, GLYPH_DINO_CACTUS_2},
            {DINO_SYM_BIRD, GLYPH_DINO_BIRD},
            {DINO_SYM_LEVEL, GLYPH_PLAY_ARROW},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_MOLE: {
        const cgram_entry_t e[] = {
            {MOLE_SYM_HOLE, GLYPH_MOLE_HOLE},
            {MOLE_SYM_NORMAL, GLYPH_MOLE_NORMAL},
            {MOLE_SYM_GOLD, GLYPH_MOLE_GOLD},
            {MOLE_SYM_BOMB, GLYPH_MOLE_BOMB},
            {MOLE_SYM_HIT, GLYPH_MOLE_HIT},
            {MOLE_SYM_BAR, GLYPH_MOLE_BAR},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_RUSH: {
        const cgram_entry_t e[] = {
            {RUSH_CAR_DYN, pro ? GLYPH_SKIN_CAR_TOP : GLYPH_SHOOTER_CAR_TOP},
            {RUSH_OBS_BOTH, GLYPH_RUSH_OBS_BOTH},
            {RUSH_OBS_TOP, GLYPH_RUSH_OBS_TOP},
            {RUSH_OBS_BOT, GLYPH_RUSH_OBS_BOT},
            {RUSH_COIN_TOP, GLYPH_RUSH_COIN_TOP},
            {RUSH_COIN_BOT, GLYPH_RUSH_COIN_BOT},
            {RUSH_WALL, GLYPH_HUD_WALL},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_RHYTHM: {
        const cgram_entry_t e[] = {
            {RHY_SYM_HEART, GLYPH_RHY_HEART},
            {RHY_SYM_NOTE_TOP, GLYPH_RHY_NOTE_TOP},
            {RHY_SYM_NOTE_BOT, GLYPH_RHY_NOTE_BOT},
            {RHY_SYM_NOTE_LOW, GLYPH_RHY_NOTE_LOW},
            {RHY_SYM_COIN_TOP, GLYPH_RHY_COIN_TOP},
            {RHY_SYM_COIN_BOT, GLYPH_RUSH_COIN_BOT},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_FLAPPY: {
        const cgram_entry_t e[] = {
            {FLAP_BIRD_DYN, pro ? GLYPH_SKIN_BIRD_TOP : GLYPH_FLAP_BIRD_TOP},
            {FLAP_PIPE_BOTH, GLYPH_FLAP_PIPE_BOTH},
            {FLAP_PIPE_TOP, GLYPH_FLAP_PIPE_TOP},
            {FLAP_PIPE_BOT, GLYPH_FLAP_PIPE_BOT},
            {FLAP_COIN_TOP, GLYPH_RUSH_COIN_TOP},
            {FLAP_COIN_BOT, GLYPH_RUSH_COIN_BOT},
            {FLAP_WALL, GLYPH_HUD_WALL},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_SLOTS: {
        const cgram_entry_t e[] = {
            {SLOT_SYM_STAR, GLYPH_SLOT_STAR},
            {SLOT_SYM_DIAMOND, GLYPH_SLOT_DIAMOND},
            {SLOT_SYM_HEART, GLYPH_RHY_HEART},
            {SLOT_SYM_CROWN, GLYPH_SLOT_CROWN},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }

    case SYM_PACK_FX: {
        const cgram_entry_t e[] = {
            {FX_SYM_SPARK_1, GLYPH_FX_SPARK_1},
            {FX_SYM_SPARK_2, GLYPH_FX_SPARK_2},
            {FX_SYM_SPARK_3, GLYPH_FX_SPARK_3},
            {FX_SYM_TROPHY,  GLYPH_FX_TROPHY},
            {FX_SYM_JOY_L,   GLYPH_FX_JOY_L},
            {FX_SYM_JOY_R,   GLYPH_FX_JOY_R},
            {FX_SYM_SKULL,   GLYPH_FX_SKULL},
            {FX_SYM_HEART,   GLYPH_RHY_HEART},
        };
        return upload_entries(lcd, e, sizeof(e) / sizeof(e[0]));
    }
    }

    return ESP_OK;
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
    case RPS_NONE:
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
    case RPS_NONE:
    default:
        return "NONE";
    }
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
    case MEM_SYM_NONE:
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
    case MEM_SYM_NONE:
    default:
        return "NONE";
    }
}
