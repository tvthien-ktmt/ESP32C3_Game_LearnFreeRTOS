#ifndef APP_CORE_H
#define APP_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"

#include "game_logic.h"
#include "game_symbols.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAME_SEQ_LEN       LOGIC_SEQ_LEN
#define LCD_COLS           LOGIC_LCD_COLS
#define LCD_ROWS           LOGIC_LCD_ROWS
#define ARCADE_FIELD_COLS  LOGIC_ARCADE_COLS
#define APP_STARTER_WALLET 20U
#define APP_QUEUE_SEND_MS  20U
#define GAME_COUNT         9U
#define V2_GAME_COUNT      9U
#define V2_TOP3_GAME_COUNT 8U
#define TOP3_GAME_COUNT    8U
#define SAVE_GAME_SLOTS    24U
#define TOP3_SLOTS         3U
#define ACH_COUNT          12U
#define MENU_ITEM_COUNT    14U
#define SAVE_BLOB_VERSION  3U

typedef enum {
    GAME_MODE_MENU = 0,
    GAME_MODE_RPS = 1,
    GAME_MODE_MEMORY = 2,
    GAME_MODE_SHOOTER = 3,
    GAME_MODE_DINO = 4,
    GAME_MODE_MOLE = 5,
    GAME_MODE_RUSH = 6,
    GAME_MODE_RHYTHM = 7,
    GAME_MODE_FLAPPY = 8,
    GAME_MODE_SLOTS = 9,
    GAME_MODE_SHOP = 10,
    GAME_MODE_SETTINGS = 11,
    GAME_MODE_STATS = 12,
    GAME_MODE_ACHIEVEMENTS = 13,
    GAME_MODE_INVENTORY = 14
} game_mode_t;

typedef enum {
    BTN_ACT_0 = 0,
    BTN_ACT_1 = 1,
    BTN_ACT_2 = 2,
    BTN_ACT_PAUSE = 0xFD,
    BTN_ACT_EXIT_MENU = 0xFE,
    BTN_ACT_INVALID = 0xFF
} btn_action_t;

typedef struct {
    btn_action_t action;
    TickType_t timestamp_ticks;
} user_input_msg_t;

typedef enum {
    TIMER_EVT_INPUT_TIMEOUT = 1,
    TIMER_EVT_PHASE_DONE = 2,
    TIMER_EVT_ARCADE_TICK = 3,
    TIMER_EVT_SHOOTER_BULLET = 4,
    TIMER_EVT_SHOOTER_WAVE = 5,
    TIMER_EVT_IDLE_TIMEOUT = 6,
    TIMER_EVT_FX_TICK = 7
} timer_evt_type_t;

typedef struct {
    timer_evt_type_t type;
    game_mode_t target_mode;
    uint32_t token;
} timer_evt_t;

typedef enum {
    APP_EVT_USER_INPUT = 1,
    APP_EVT_TIMER = 2
} app_evt_type_t;

typedef struct {
    app_evt_type_t type;
    union {
        user_input_msg_t user;
        timer_evt_t timer;
    } payload;
} app_evt_t;

typedef enum {
    SFX_NONE = 0,
    SFX_CLICK,
    SFX_JUMP,
    SFX_SHOOT,
    SFX_COIN,
    SFX_HIT,
    SFX_LEVEL_UP,
    SFX_WIN,
    SFX_GAME_OVER,
    SFX_GAME_START,
    SFX_ACHIEVEMENT
} sfx_id_t;

typedef struct {
    bool has_dyn_glyph;
    uint8_t dyn_slot;
    uint8_t dyn_bitmap[8];
} lcd_dyn_glyph_t;

typedef struct {
    game_symbol_pack_t pack;
    uint8_t skin_id;
    bool backlight_on;
    bool display_on;
    bool prepare_deep_sleep;
    uint8_t row[LCD_ROWS][LCD_COLS];
    lcd_dyn_glyph_t dyn;
} lcd_frame_t;

typedef struct {
    uint32_t score;
    char name[4];
} top3_entry_t;

/* Legacy v1 layout (frozen) */
typedef struct {
    uint32_t version;
    uint32_t wallet_money;
    uint32_t high_scores[V2_GAME_COUNT];
    uint32_t games_played;
    uint32_t total_wins;
    uint8_t sound_enabled;
    uint8_t backlight_enabled;
    uint8_t difficulty;
    uint8_t skin_id;
    uint8_t extra_lives;
    uint8_t shields;
    uint8_t menu_bgm;
    uint8_t reserved;
} console_save_v1_t;

/* Legacy v2 layout (frozen) */
typedef struct {
    uint32_t version;
    uint32_t wallet_money;
    uint32_t high_scores[V2_GAME_COUNT];
    uint32_t games_played;
    uint32_t total_wins;
    uint8_t sound_enabled;
    uint8_t backlight_enabled;
    uint8_t difficulty;
    uint8_t skin_id;
    uint8_t extra_lives;
    uint8_t shields;
    uint8_t menu_bgm;
    uint8_t reserved;

    top3_entry_t top3[V2_TOP3_GAME_COUNT][TOP3_SLOTS];
    char last_name[4];
    uint16_t ach_unlocked;
    uint8_t memory_cleared;
    uint8_t slots_jackpot;
    uint32_t best_rhythm_combo;
    uint32_t best_shooter_cols;
    uint32_t best_flappy_pipes;
    uint32_t best_dino_steps;
    uint8_t skins_owned;
    uint8_t skin_dino;
    uint8_t skin_car;
    uint8_t skin_bird;
    uint8_t bgm_pack_owned;
    uint8_t bgm_track;
    uint8_t sfx_pack_owned;
    uint8_t sfx_style;
    uint8_t coin_double_ready;
    uint8_t quest_id;
    uint8_t quest_prev_id;
    uint8_t quest_games_left;
    uint8_t quest_streak;
    uint16_t quest_progress;
} console_save_v2_t;

/* Current v3 layout: reserved game slots so future games never shift fields */
typedef struct {
    uint32_t version;
    uint32_t wallet_money;
    uint32_t games_played;
    uint32_t total_wins;
    uint8_t sound_enabled;
    uint8_t backlight_enabled;
    uint8_t difficulty;
    uint8_t skin_id;
    uint8_t extra_lives;
    uint8_t shields;
    uint8_t menu_bgm;
    uint8_t reserved;

    char last_name[4];
    uint16_t ach_unlocked;
    uint8_t memory_cleared;
    uint8_t slots_jackpot;
    uint32_t best_rhythm_combo;
    uint32_t best_shooter_cols;
    uint32_t best_flappy_pipes;
    uint32_t best_dino_steps;
    uint8_t skins_owned;
    uint8_t skin_dino;
    uint8_t skin_car;
    uint8_t skin_bird;
    uint8_t bgm_pack_owned;
    uint8_t bgm_track;
    uint8_t sfx_pack_owned;
    uint8_t sfx_style;
    uint8_t coin_double_ready;
    uint8_t quest_id;
    uint8_t quest_prev_id;
    uint8_t quest_games_left;
    uint8_t quest_streak;
    uint16_t quest_progress;

    uint32_t high_scores[SAVE_GAME_SLOTS];
    top3_entry_t top3[SAVE_GAME_SLOTS][TOP3_SLOTS];
} console_save_t;

typedef enum {
    ACH_FIRST_GAME = 0,
    ACH_PLAY_10 = 1,
    ACH_PLAY_100 = 2,
    ACH_DINO_500 = 3,
    ACH_SHOOTER_10 = 4,
    ACH_FLAPPY_10 = 5,
    ACH_MEMORY_CLEAR = 6,
    ACH_RHYTHM_30 = 7,
    ACH_MOLE_5 = 8,
    ACH_SLOTS_777 = 9,
    ACH_WALLET_500 = 10,
    ACH_ALL_SKINS = 11
} ach_id_t;

typedef enum {
    QUEST_DINO_STEPS = 0,
    QUEST_RPS_WINS = 1,
    QUEST_RUSH_COINS = 2,
    QUEST_SHOOTER_COLS = 3,
    QUEST_FLAPPY_PIPES = 4,
    QUEST_MOLE_HITS = 5,
    QUEST_RHYTHM_BEATS = 6,
    QUEST_MEMORY_LEVELS = 7
} quest_id_t;

#define SKIN_BIT_DINO (1U << 0)
#define SKIN_BIT_CAR  (1U << 1)
#define SKIN_BIT_BIRD (1U << 2)
#define SKIN_BIT_ALL  (SKIN_BIT_DINO | SKIN_BIT_CAR | SKIN_BIT_BIRD)

typedef struct {
    const char *menu_title;
    game_symbol_pack_t pack;
    void (*enter)(void);
    void (*stop)(void);
    void (*on_input)(const user_input_msg_t *msg);
    void (*on_timer)(timer_evt_type_t evt);
    void (*render)(lcd_frame_t *frame);
} game_ops_t;

bool app_post_user_input(const user_input_msg_t *msg, TickType_t wait_ticks);

void app_timer_start_oneshot(TimerHandle_t timer, uint32_t period_ms, game_mode_t mode);
void app_timer_start_periodic(TimerHandle_t timer, uint32_t period_ms, game_mode_t mode);
void app_timer_set_period_checked(TimerHandle_t timer, uint32_t period_ms);
void app_timer_stop_checked(TimerHandle_t timer);

void app_arcade_timer_start(uint32_t period_ms, game_mode_t mode);
void app_arcade_timer_set_period(uint32_t period_ms);
void app_arcade_timer_stop(void);

void app_mark_screen_enter(void);
void app_arm_end_lockout(void);
void app_enter_menu(void);

uint32_t app_wallet_add(uint32_t amount);
void app_wallet_add_raw(uint32_t amount);
bool app_wallet_try_spend(uint32_t amount);
uint32_t app_wallet_get(void);
void app_record_game_start(void);
void app_record_score(uint8_t game_idx, uint32_t score, bool is_win);
game_difficulty_t app_get_difficulty(void);
uint8_t app_get_skin_id(void);
uint8_t app_get_skin_for_game(game_mode_t mode);
bool app_try_consume_shield(void);
bool app_try_consume_extra_life(void);
void app_request_save(void);
void app_flush_save_if_dirty(void);
void app_reset_save_data(void);
void app_log_rtos_stats(void);

/* Phase 1 meta helpers (implemented in app_meta.c) */
void meta_init_defaults(console_save_t *save);
void meta_sanitize_save(console_save_t *save);
void meta_on_game_start(game_mode_t mode);
void meta_on_game_end(game_mode_t mode, uint32_t score, bool is_win);
void meta_on_stat_progress(ach_id_t ach_hint, uint32_t val);
void meta_quest_add(quest_id_t qid, uint32_t delta);
void meta_quest_format_short(char out[12]);
void meta_quest_format_detail(char row0[LCD_COLS], char row1[LCD_COLS]);
void meta_check_achievements(void);
bool meta_pop_banner(char row0[LCD_COLS], char row1[LCD_COLS]);
bool meta_has_pending_name_entry(void);
void meta_name_entry_input(const user_input_msg_t *msg);
void meta_name_entry_render(lcd_frame_t *frame);
const char *meta_ach_name(uint8_t idx);
uint32_t meta_ach_target(uint8_t idx);
uint32_t meta_ach_progress(uint8_t idx);
uint32_t meta_ach_reward(uint8_t idx);
bool meta_ach_is_done(uint8_t idx);
void meta_fx_trigger_win(void);
void meta_fx_trigger_lose(void);

void app_sound_init(void);
void app_sound_set_muted(bool muted);
void app_sound_set_menu_bgm(bool enabled, bool in_menu);
void app_sound_set_bgm_track(uint8_t track);
void app_sound_set_sfx_style(uint8_t style);
void app_play_sfx(sfx_id_t sfx);

#ifdef __cplusplus
}
#endif

#endif // APP_CORE_H
