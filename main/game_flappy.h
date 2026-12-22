#ifndef GAME_FLAPPY_H
#define GAME_FLAPPY_H

#include "app_core.h"

typedef enum {
    FLAPPY_STATE_START = 0,
    FLAPPY_STATE_PLAYING,
    FLAPPY_STATE_END
} flappy_state_t;

typedef struct {
    flappy_state_t state;
    uint32_t level;
    uint32_t pipes_passed;
    uint32_t money;
    uint8_t bird_y;
    uint8_t grav_div;
    uint8_t pipe_cd;
    uint8_t cols[4][ARCADE_FIELD_COLS];
} flappy_game_t;

extern const game_ops_t g_flappy_ops;

#endif // GAME_FLAPPY_H
