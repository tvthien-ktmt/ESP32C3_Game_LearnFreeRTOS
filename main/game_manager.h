#ifndef GAME_MANAGER_H
#define GAME_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"

#include "game_symbols.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAME_SEQ_LEN            10
#define LCD_COLS                16
#define LCD_ROWS                2
#define APP_MUTEX_TIMEOUT_MS    200U
#define APP_QUEUE_SEND_MS       20U
#define APP_STARTER_WALLET      20U

/* Rock-Paper-Scissors & default notify masks */
#define BTN_NOTIFY_0            0x0001U
#define BTN_NOTIFY_RPS_1        0x0008U
#define BTN_NOTIFY_RPS_2        0x0040U

/* Memory Sequence notify masks */
#define BTN_NOTIFY_MEM_1        0x0010U
#define BTN_NOTIFY_MEM_2        0x0100U

/* Hold BTN0+BTN1 for 1s to exit back to the Game Selection Menu */
#define BTN_NOTIFY_MENU_EXIT    0x8000U

typedef enum {
    GAME_MODE_MENU = 0,
    GAME_MODE_RPS,
    GAME_MODE_MEMORY,
    GAME_MODE_SHOOTER,
    GAME_MODE_DINO,
    GAME_MODE_MOLE,
    GAME_MODE_RUSH,
    GAME_MODE_RHYTHM,
    GAME_MODE_FLAPPY,
    GAME_MODE_SLOTS
} game_mode_t;

typedef enum {
    BTN_ACT_0 = 0,       // Up / Left / Action 0
    BTN_ACT_1 = 1,       // Down / Mid / Action 1
    BTN_ACT_2 = 2,       // Select / Shoot / Right / Action 2
    BTN_ACT_EXIT_MENU = 0xFE,
    BTN_ACT_INVALID   = 0xFF
} btn_action_t;

typedef struct {
    uint32_t notify_id;
    btn_action_t action;
} user_input_msg_t;

typedef enum {
    TIMER_EVT_INPUT_TIMEOUT = 1,
    TIMER_EVT_PHASE_DONE    = 2,
    TIMER_EVT_ARCADE_TICK   = 3
} timer_evt_type_t;

typedef struct {
    timer_evt_type_t type;
    game_mode_t target_mode;
    uint32_t token;
} timer_evt_t;

typedef enum {
    APP_EVT_USER_INPUT = 1,
    APP_EVT_TIMER      = 2
} app_evt_type_t;

typedef enum {
    SFX_NONE = 0,
    SFX_CLICK,
    SFX_JUMP,
    SFX_SHOOT,
    SFX_COIN,
    SFX_HIT,
    SFX_LEVEL_UP,
    SFX_WIN,
    SFX_GAME_OVER
} sfx_id_t;

typedef struct {
    app_evt_type_t type;
    union {
        user_input_msg_t user;
        timer_evt_t timer;
    } payload;
} app_evt_t;

/* --------------------------------------------------------------------------
 * Game 1: Rock - Paper - Scissors
 * -------------------------------------------------------------------------- */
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

/* --------------------------------------------------------------------------
 * Game 2: Memory Sequence
 * -------------------------------------------------------------------------- */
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

/* --------------------------------------------------------------------------
 * Game 3: Brick Shooter
 * -------------------------------------------------------------------------- */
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
    uint8_t all_lane[4][13];
    uint8_t top_lane[13];
    uint8_t bot_lane[13];
} shooter_game_t;

/* --------------------------------------------------------------------------
 * Game 4: Dino Run
 * -------------------------------------------------------------------------- */
typedef enum {
    DINO_STATE_START = 0,
    DINO_STATE_PLAYING,
    DINO_STATE_END
} dino_state_t;

#define DINO_TRACK_COLS 12

typedef struct {
    dino_state_t state;
    uint32_t level;
    uint32_t distance;
    uint32_t money;
    uint8_t dino_row;     /* 0 = sky (jumping), 1 = ground */
    uint8_t air_ticks;
    uint8_t duck_ticks;
    uint8_t dash_ticks;
    uint8_t dash_cd;
    uint8_t step_frame;
    uint8_t spawn_cd;
    uint8_t sky_obs[DINO_TRACK_COLS]; /* 0=empty, 1=bird, 2=coin */
    uint8_t gnd_obs[DINO_TRACK_COLS]; /* 0=empty, 1=cactus1, 2=cactus2, 3=coin */
} dino_game_t;

/* --------------------------------------------------------------------------
 * Game 5: Whack-a-Mole
 * -------------------------------------------------------------------------- */
typedef enum {
    MOLE_STATE_START = 0,
    MOLE_STATE_PLAYING,
    MOLE_STATE_ROUND_WIN,
    MOLE_STATE_LOSE
} mole_state_t;

typedef enum {
    MOLE_LOSE_NONE = 0,
    MOLE_LOSE_TIMEOUT,
    MOLE_LOSE_BOMB
} mole_lose_reason_t;

typedef enum {
    MOLE_CELL_EMPTY = 0,
    MOLE_CELL_NORMAL,
    MOLE_CELL_GOLD,
    MOLE_CELL_BOMB,
    MOLE_CELL_HIT
} mole_cell_t;

typedef struct {
    mole_state_t state;
    mole_lose_reason_t lose_reason;
    uint32_t level;
    uint32_t money;
    uint32_t last_reward;
    uint8_t hits;
    uint8_t target_hits;
    uint8_t time_ticks_left;
    uint8_t time_ticks_total;
    uint8_t spawn_cd;
    mole_cell_t holes[3];
    uint8_t hole_ttl[3];
} mole_game_t;

/* --------------------------------------------------------------------------
 * Game 6: Highway Rush (4-lane dodge + Nitro)
 * -------------------------------------------------------------------------- */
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
    uint8_t player_lane;  /* 0..3 */
    uint8_t nitro_ticks;
    uint8_t nitro_cd;
    uint8_t spawn_cd;
    uint8_t lanes[4][13]; /* 0=empty, 1=enemy car, 2=coin */
} rush_game_t;

/* --------------------------------------------------------------------------
 * Game 7: Rhythm Beat (3 lanes + Combo)
 * -------------------------------------------------------------------------- */
typedef enum {
    RHYTHM_STATE_START = 0,
    RHYTHM_STATE_PLAYING,
    RHYTHM_STATE_ROUND_WIN,
    RHYTHM_STATE_END
} rhythm_state_t;

#define RHYTHM_TRACK_COLS 11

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
    uint8_t notes[3][RHYTHM_TRACK_COLS]; /* 0=none, 1=normal note, 2=gold $ note */
} rhythm_game_t;

/* --------------------------------------------------------------------------
 * Game 8: Flappy Cave (4 sub-pixel heights)
 * -------------------------------------------------------------------------- */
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
    uint8_t bird_y;       /* 0..3 sub-pixel height */
    uint8_t grav_div;
    uint8_t pipe_cd;
    uint8_t cols[4][13];  /* 0=empty, 1=pipe, 2=coin */
} flappy_game_t;

/* --------------------------------------------------------------------------
 * Game 9: Lucky 777 Slots
 * -------------------------------------------------------------------------- */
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
    uint8_t reels[3];       /* 0..4 symbol index */
    uint8_t spin_left[3];   /* ticks left before each reel stops */
    uint8_t result_code;    /* 0=lose, 1=pair, 2=triple, 3=mega $, 4=jackpot 777 */
} slots_game_t;

/* --------------------------------------------------------------------------
 * Unified Application State (protected by g_game_mutex)
 * -------------------------------------------------------------------------- */
typedef struct {
    game_mode_t active_game;
    uint8_t menu_cursor;
    uint32_t wallet_money;
    rps_game_t rps;
    mem_game_t mem;
    shooter_game_t shooter;
    dino_game_t dino;
    mole_game_t mole;
    rush_game_t rush;
    rhythm_game_t rhythm;
    flappy_game_t flappy;
    slots_game_t slots;
} app_state_t;

/* Shared RTOS handles owned by main.c */
extern SemaphoreHandle_t g_game_mutex;

extern SemaphoreHandle_t g_shooter_bullet_sem;
extern SemaphoreHandle_t g_shooter_wave_sem;

extern QueueHandle_t g_app_evt_queue;
extern QueueHandle_t g_rps_comp_queue;
extern QueueHandle_t g_mem_seq_queue;

extern TimerHandle_t g_input_timeout_timer;
extern TimerHandle_t g_phase_timer;
extern TimerHandle_t g_shooter_bullet_timer;
extern TimerHandle_t g_shooter_wave_timer;
extern TimerHandle_t g_arcade_tick_timer;

extern app_state_t g_app;

void app_request_lcd_update(void);
bool app_post_user_input(const user_input_msg_t *msg, TickType_t wait_ticks);
void app_set_isr_game_mode(game_mode_t mode);
game_mode_t app_get_isr_game_mode(void);

void app_timer_start_oneshot(TimerHandle_t timer, uint32_t period_ms, game_mode_t mode);
void app_timer_reset_oneshot(TimerHandle_t timer, game_mode_t mode);
void app_timer_stop_checked(TimerHandle_t timer);
void app_timer_start_checked(TimerHandle_t timer);
void app_timer_change_period_checked(TimerHandle_t timer, uint32_t period_ms);
void app_arcade_timer_start(uint32_t period_ms, game_mode_t mode);
void app_arcade_timer_set_period(uint32_t period_ms);
void app_arcade_timer_stop(void);
bool app_timer_token_valid(timer_evt_type_t type, uint32_t token);
void app_log_diag_stats(const char *tag);

/* Must be called with g_game_mutex held */
void app_wallet_add_locked(uint32_t amount);
bool app_wallet_try_spend_locked(uint32_t amount);
void app_wallet_request_save(void);

void app_sound_init(void);
void app_play_sfx(sfx_id_t sfx);

void app_format_money_4cols(uint32_t money, uint8_t dst[4]);
void app_format_earned_retry(uint32_t money, uint8_t row[LCD_COLS]);

/**
 * @brief Drain all pending events from g_app_evt_queue safely.
 * @return true if BTN_ACT_EXIT_MENU was seen while draining.
 */
bool app_drain_event_queues(void);

/* Game module interfaces */
void game_rps_enter(void);
void game_rps_handle_input(const user_input_msg_t *msg);
void game_rps_handle_timer(timer_evt_type_t evt);
void game_rps_render(const rps_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

void game_memory_enter(void);
void game_memory_handle_input(const user_input_msg_t *msg);
void game_memory_handle_timer(timer_evt_type_t evt);
void game_memory_render(const mem_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

void game_shooter_enter(void);
void game_shooter_stop(void);
void game_shooter_handle_input(const user_input_msg_t *msg);
void game_shooter_render(const shooter_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);
void task_bullet(void *pvParameters);
void task_quiz(void *pvParameters);

void game_dino_enter(void);
void game_dino_handle_input(const user_input_msg_t *msg);
void game_dino_handle_timer(timer_evt_type_t evt);
void game_dino_render(const dino_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

void game_mole_enter(void);
void game_mole_handle_input(const user_input_msg_t *msg);
void game_mole_handle_timer(timer_evt_type_t evt);
void game_mole_render(const mole_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

void game_rush_enter(void);
void game_rush_handle_input(const user_input_msg_t *msg);
void game_rush_handle_timer(timer_evt_type_t evt);
void game_rush_render(const rush_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

void game_rhythm_enter(void);
void game_rhythm_handle_input(const user_input_msg_t *msg);
void game_rhythm_handle_timer(timer_evt_type_t evt);
void game_rhythm_render(const rhythm_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

void game_flappy_enter(void);
void game_flappy_handle_input(const user_input_msg_t *msg);
void game_flappy_handle_timer(timer_evt_type_t evt);
void game_flappy_render(const flappy_game_t *snap, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

void game_slots_enter(void);
void game_slots_handle_input(const user_input_msg_t *msg);
void game_slots_handle_timer(timer_evt_type_t evt);
void game_slots_render(const slots_game_t *snap, uint32_t wallet_money, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS]);

#ifdef __cplusplus
}
#endif

#endif // GAME_MANAGER_H
