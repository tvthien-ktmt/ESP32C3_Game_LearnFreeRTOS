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
    GAME_MODE_SHOOTER
} game_mode_t;

typedef enum {
    BTN_ACT_0 = 0,       // RPS: Scissors | Memory: Square   | Shooter: Up    | Menu: Up
    BTN_ACT_1 = 1,       // RPS: Rock     | Memory: Triangle | Shooter: Down  | Menu: Down
    BTN_ACT_2 = 2,       // RPS: Paper    | Memory: Cross    | Shooter: Shoot | Menu: Select
    BTN_ACT_EXIT_MENU = 0xFE,
    BTN_ACT_INVALID   = 0xFF
} btn_action_t;

typedef struct {
    uint32_t notify_id;
    btn_action_t action;
} user_input_msg_t;

typedef enum {
    TIMER_EVT_INPUT_TIMEOUT = 1,
    TIMER_EVT_PHASE_DONE    = 2
} timer_evt_type_t;

typedef struct {
    timer_evt_type_t type;
    game_mode_t target_mode;
} timer_evt_t;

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
    uint8_t all_lane[4][13];
    uint8_t top_lane[13];
    uint8_t bot_lane[13];
} shooter_game_t;

/* --------------------------------------------------------------------------
 * Unified Application State (protected by g_game_mutex)
 * -------------------------------------------------------------------------- */
typedef struct {
    game_mode_t active_game;
    uint8_t menu_cursor;
    rps_game_t rps;
    mem_game_t mem;
    shooter_game_t shooter;
} app_state_t;

/* Shared RTOS handles owned by main.c */
extern SemaphoreHandle_t g_game_mutex;
extern SemaphoreHandle_t g_lcd_sync_sem;
extern SemaphoreHandle_t g_symbol_gen_sem;

extern SemaphoreHandle_t g_shooter_bullet_sem;
extern SemaphoreHandle_t g_shooter_wave_sem;

extern QueueHandle_t g_user_choice_queue;
extern QueueHandle_t g_rps_comp_queue;
extern QueueHandle_t g_mem_seq_queue;

extern TimerHandle_t g_input_timeout_timer;
extern TimerHandle_t g_phase_timer;
extern TimerHandle_t g_shooter_bullet_timer;
extern TimerHandle_t g_shooter_wave_timer;

extern app_state_t g_app;
extern volatile game_mode_t g_isr_game_mode;

static inline void app_request_lcd_update(void)
{
    xSemaphoreGive(g_lcd_sync_sem);
}

/**
 * @brief Drain all QueueSet member queues safely via xQueueSelectFromSet.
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

#ifdef __cplusplus
}
#endif

#endif // GAME_MANAGER_H
