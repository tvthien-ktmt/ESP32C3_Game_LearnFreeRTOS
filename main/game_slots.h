#ifndef GAME_SLOTS_H
#define GAME_SLOTS_H

#include "app_core.h"

typedef enum {
    SLOTS_STATE_BET = 0,
    SLOTS_STATE_SPINNING,
    SLOTS_STATE_RESULT
} slots_state_t;

typedef struct {
    slots_state_t state;
    uint8_t bet_idx;
    uint32_t current_bet;
    int32_t last_net;
    uint8_t reels[3];
    uint8_t spin_left[3];
    uint8_t result_code;
} slots_game_t;

extern const game_ops_t g_slots_ops;

#endif // GAME_SLOTS_H
