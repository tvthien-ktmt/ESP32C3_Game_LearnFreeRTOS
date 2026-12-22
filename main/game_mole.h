#ifndef GAME_MOLE_H
#define GAME_MOLE_H

#include "app_core.h"

typedef enum {
    MOLE_STATE_START = 0,
    MOLE_STATE_PLAYING,
    MOLE_STATE_ROUND_WIN,
    MOLE_STATE_LOSE
} mole_state_t;

typedef enum {
    MOLE_LOSE_NONE = 0,
    MOLE_LOSE_TIMEOUT,
    MOLE_LOSE_BOMB
} mole_lose_reason_t;

typedef enum {
    MOLE_CELL_EMPTY = 0,
    MOLE_CELL_NORMAL,
    MOLE_CELL_GOLD,
    MOLE_CELL_BOMB,
    MOLE_CELL_HIT
} mole_cell_t;

typedef struct {
    mole_state_t state;
    mole_lose_reason_t lose_reason;
    uint32_t level;
    uint32_t money;
    uint32_t last_reward;
    uint8_t hits;
    uint8_t target_hits;
    uint8_t time_ticks_left;
    uint8_t time_ticks_total;
    uint8_t spawn_cd;
    mole_cell_t holes[3];
    uint8_t hole_ttl[3];
} mole_game_t;

extern const game_ops_t g_mole_ops;

#endif // GAME_MOLE_H
