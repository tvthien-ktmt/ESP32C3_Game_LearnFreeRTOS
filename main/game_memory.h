#ifndef GAME_MEMORY_H
#define GAME_MEMORY_H

#include "app_core.h"

typedef enum {
    MEM_STATE_START = 0,
    MEM_STATE_SHOW,
    MEM_STATE_INPUT,
    MEM_STATE_ROUND_WIN,
    MEM_STATE_ALL_CLEAR,
    MEM_STATE_LOSE
} mem_state_t;

typedef enum {
    MEM_LOSE_NONE = 0,
    MEM_LOSE_TIMEOUT,
    MEM_LOSE_WRONG
} mem_lose_reason_t;

typedef struct {
    mem_state_t state;
    mem_lose_reason_t lose_reason;
    uint32_t level;
    uint32_t score;
    uint32_t money;
    uint32_t last_reward;
    uint8_t seq_len;
    uint8_t input_idx;
    mem_symbol_t seq[GAME_SEQ_LEN];
    bool revealed[GAME_SEQ_LEN];
    mem_symbol_t last_user_sym;
} mem_game_t;

extern const game_ops_t g_memory_ops;

#endif // GAME_MEMORY_H
