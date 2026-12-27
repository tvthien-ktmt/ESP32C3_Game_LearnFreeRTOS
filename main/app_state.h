#ifndef APP_STATE_H
#define APP_STATE_H

#include "app_core.h"
#include "app_screens.h"
#include "game_dino.h"
#include "game_flappy.h"
#include "game_memory.h"
#include "game_mole.h"
#include "game_rhythm.h"
#include "game_rps.h"
#include "game_rush.h"
#include "game_shooter.h"
#include "game_slots.h"

typedef struct {
    game_mode_t active_game;
    uint8_t menu_cursor;
    bool paused;
    console_save_t save;
    union {
        rps_game_t rps;
        mem_game_t mem;
        shooter_game_t shooter;
        dino_game_t dino;
        mole_game_t mole;
        rush_game_t rush;
        rhythm_game_t rhythm;
        flappy_game_t flappy;
        slots_game_t slots;
        shop_state_t shop;
        settings_state_t settings;
        stats_state_t stats;
        ach_state_t ach;
        inv_state_t inv;
    } game;
} app_state_t;

extern app_state_t g_app;

extern TimerHandle_t g_input_timeout_timer;
extern TimerHandle_t g_phase_timer;
extern TimerHandle_t g_shooter_bullet_timer;
extern TimerHandle_t g_shooter_wave_timer;
extern TimerHandle_t g_arcade_tick_timer;
extern TimerHandle_t g_fx_timer;

#endif // APP_STATE_H
