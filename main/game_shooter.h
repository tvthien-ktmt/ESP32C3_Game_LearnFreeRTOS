#ifndef GAME_SHOOTER_H
#define GAME_SHOOTER_H

#include "app_core.h"

typedef enum {
    SHOOTER_STATE_START = 0,
    SHOOTER_STATE_PLAYING,
    SHOOTER_STATE_END
} shooter_state_t;

typedef struct {
    shooter_state_t state;
    uint32_t level;
    uint32_t score;
    uint32_t money;
    uint8_t all_lane[4][ARCADE_FIELD_COLS];
    uint8_t top_lane[ARCADE_FIELD_COLS];
    uint8_t bot_lane[ARCADE_FIELD_COLS];
} shooter_game_t;

extern const game_ops_t g_shooter_ops;

#endif // GAME_SHOOTER_H
