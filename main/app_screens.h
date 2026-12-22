#ifndef APP_SCREENS_H
#define APP_SCREENS_H

#include "app_core.h"

typedef struct {
    uint8_t cursor;
    bool feedback_ok;
    uint8_t feedback_msg;
} shop_state_t;

typedef struct {
    uint8_t cursor;
    bool confirm_reset;
} settings_state_t;

typedef struct {
    uint8_t page;
    bool logged_once;
} stats_state_t;

extern const game_ops_t g_shop_ops;
extern const game_ops_t g_settings_ops;
extern const game_ops_t g_stats_ops;

#endif // APP_SCREENS_H
