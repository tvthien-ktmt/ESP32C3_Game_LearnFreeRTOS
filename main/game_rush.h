#ifndef GAME_RUSH_H
#define GAME_RUSH_H

#include "app_core.h"

typedef enum {
    RUSH_STATE_START = 0,
    RUSH_STATE_PLAYING,
    RUSH_STATE_END
} rush_state_t;

typedef struct {
    rush_state_t state;
    uint32_t level;
    uint32_t distance;
    uint32_t money;
    uint8_t player_lane;
    uint8_t last_safe_lane;
    uint8_t nitro_ticks;
    uint8_t nitro_cd;
    uint8_t spawn_cd;
    uint8_t lanes[4][ARCADE_FIELD_COLS];
} rush_game_t;

extern const game_ops_t g_rush_ops;

#endif // GAME_RUSH_H
