#ifndef GAME_RHYTHM_H
#define GAME_RHYTHM_H

#include "app_core.h"

#define RHYTHM_TRACK_COLS 11

typedef enum {
    RHYTHM_STATE_START = 0,
    RHYTHM_STATE_PLAYING,
    RHYTHM_STATE_ROUND_WIN,
    RHYTHM_STATE_END
} rhythm_state_t;

typedef struct {
    rhythm_state_t state;
    uint32_t level;
    uint32_t money;
    uint32_t last_reward;
    uint8_t lives;
    uint8_t combo;
    uint8_t beats_done;
    uint8_t beats_target;
    uint8_t spawn_cd;
    uint8_t notes[3][RHYTHM_TRACK_COLS];
} rhythm_game_t;

extern const game_ops_t g_rhythm_ops;

#endif // GAME_RHYTHM_H
