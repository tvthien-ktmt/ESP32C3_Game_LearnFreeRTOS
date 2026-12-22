#ifndef GAME_RPS_H
#define GAME_RPS_H

#include "app_core.h"

typedef enum {
    RPS_STATE_START = 0,
    RPS_STATE_PLAYING,
    RPS_STATE_ROUND_WIN,
    RPS_STATE_LOSE
} rps_state_t;

typedef enum {
    RPS_LOSE_NONE = 0,
    RPS_LOSE_TIMEOUT,
    RPS_LOSE_SCORE
} rps_lose_reason_t;

typedef struct {
    rps_state_t state;
    rps_lose_reason_t lose_reason;
    uint32_t level;
    uint32_t score;
    uint32_t money;
    uint32_t last_reward;
    uint8_t turn_idx;
    uint8_t win_count;
    uint8_t lose_count;
    uint8_t draw_count;
    uint32_t turn_timeout_sec;
    rps_choice_t comp_seq[GAME_SEQ_LEN];
    rps_choice_t user_seq[GAME_SEQ_LEN];
    rps_outcome_t outcomes[GAME_SEQ_LEN];
    rps_choice_t last_user_choice;
} rps_game_t;

extern const game_ops_t g_rps_ops;

#endif // GAME_RPS_H
