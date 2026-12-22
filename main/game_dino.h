#ifndef GAME_DINO_H
#define GAME_DINO_H

#include "app_core.h"

#define DINO_TRACK_COLS 12

typedef enum {
    DINO_STATE_START = 0,
    DINO_STATE_PLAYING,
    DINO_STATE_END
} dino_state_t;

typedef struct {
    dino_state_t state;
    uint32_t level;
    uint32_t distance;
    uint32_t money;
    uint8_t dino_row;
    uint8_t air_ticks;
    uint8_t duck_ticks;
    uint8_t dash_ticks;
    uint8_t dash_cd;
    uint8_t step_frame;
    uint8_t spawn_cd;
    uint8_t sky_obs[DINO_TRACK_COLS];
    uint8_t gnd_obs[DINO_TRACK_COLS];
} dino_game_t;

extern const game_ops_t g_dino_ops;

#endif // GAME_DINO_H
