#include <limits.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "app_internal.h"

static const char *TAG = "GAME_CONSOLE";

static const game_ops_t *const k_screens[MENU_ITEM_COUNT] = {
    &g_rps_ops,     &g_memory_ops,   &g_shooter_ops,
    &g_dino_ops,    &g_mole_ops,     &g_rush_ops,
    &g_rhythm_ops,  &g_flappy_ops,   &g_slots_ops,
    &g_shop_ops,    &g_settings_ops, &g_stats_ops,
    &g_ach_ops,     &g_inv_ops,
};

_Static_assert(sizeof(k_screens) / sizeof(k_screens[0]) == MENU_ITEM_COUNT,
               "Menu table must match MENU_ITEM_COUNT");

/* --------------------------------------------------------------------------
 * Static RTOS Storage & Shared Handles (Single-Owner GAME_task Architecture)
 * -------------------------------------------------------------------------- */
app_state_t g_app = {
    .active_game = GAME_MODE_MENU,
    .menu_cursor = 0U,
    .paused = false,
};

TimerHandle_t g_input_timeout_timer = NULL;
TimerHandle_t g_phase_timer = NULL;
TimerHandle_t g_shooter_bullet_timer = NULL;
TimerHandle_t g_shooter_wave_timer = NULL;
TimerHandle_t g_arcade_tick_timer = NULL;
TimerHandle_t g_fx_timer = NULL;
TimerHandle_t g_idle_timer = NULL;

static StaticTimer_t s_timer_bufs[7];

static StaticQueue_t s_evt_queue_ctrl;
static uint8_t s_evt_queue_storage[24U * sizeof(app_evt_t)];
QueueHandle_t g_app_evt_queue = NULL;

static StaticTask_t s_game_task_tcb;
static StackType_t s_game_task_stack[4096];
static TaskHandle_t s_game_task_handle = NULL;

/* Owned exclusively by GAME_task */
static uint32_t s_timer_tokens[8] = {0};
static TickType_t s_input_accept_after = 0U;
static TickType_t s_end_lockout_until = 0U;
static bool s_end_lockout_active = false;
static bool s_backlight_idle_off = false;
static bool s_bgm_idle_off = false;
bool g_deep_sleep_armed = false;

typedef enum {
    FX_NONE = 0,
    FX_BOOT = 1,
    FX_WIN = 2,
    FX_LOSE = 3
} fx_mode_t;

static fx_mode_t s_fx_mode = FX_NONE;
static uint8_t s_fx_step = 0U;
static bool s_banner_active = false;
static char s_banner_r0[LCD_COLS];
static char s_banner_r1[LCD_COLS];
bool g_resume_prompt_active = false;
bool g_run_started = false;
static bool s_shooter_wave_resuming = false;
paused_timers_t g_paused_timers;
static atomic_uint s_timer_evt_drop_count = 0U;

static ui_state_t current_ui_state(void)
{
    if (s_fx_mode != FX_NONE) {
        return UI_FX;
    }
    if (g_resume_prompt_active) {
        return UI_RESUME;
    }
    if (s_banner_active) {
        return UI_BANNER;
    }
    if (meta_has_pending_name_entry()) {
        return UI_NAME;
    }
    if (g_app.paused) {
        return UI_PAUSE;
    }
    return UI_GAME;
}

/* --------------------------------------------------------------------------
 * Timer Helpers (Tokens owned exclusively by GAME_task)
 * -------------------------------------------------------------------------- */
static uint32_t timer_slot_for(TimerHandle_t timer)
{
    if (timer == g_input_timeout_timer)  return TIMER_EVT_INPUT_TIMEOUT;
    if (timer == g_phase_timer)          return TIMER_EVT_PHASE_DONE;
    if (timer == g_arcade_tick_timer)    return TIMER_EVT_ARCADE_TICK;
    if (timer == g_shooter_bullet_timer) return TIMER_EVT_SHOOTER_BULLET;
    if (timer == g_shooter_wave_timer)   return TIMER_EVT_SHOOTER_WAVE;
    if (timer == g_idle_timer)           return TIMER_EVT_IDLE_TIMEOUT;
    if (timer == g_fx_timer)             return TIMER_EVT_FX_TICK;
    return 0U;
}

static uint32_t bump_timer_token(TimerHandle_t timer, game_mode_t mode)
{
    uint32_t slot = timer_slot_for(timer);
    uint32_t tok = (s_timer_tokens[slot] + 1U) & 0x00FFFFFFU;
    if (tok == 0U) {
        tok = 1U;
    }
    s_timer_tokens[slot] = tok;
    return (((uint32_t)mode & 0xFFU) << 24) | tok;
}

void app_timer_stop_checked(TimerHandle_t timer)
{
    if (timer == NULL) {
        return;
    }
    (void)bump_timer_token(timer, g_app.active_game);
    if (xTimerStop(timer, 0) != pdPASS) {
        ESP_LOGW(TAG, "xTimerStop failed for %s", pcTimerGetName(timer));
    }
}

void app_timer_set_period_checked(TimerHandle_t timer, uint32_t period_ms)
{
    if (timer == NULL) {
        return;
    }
    TickType_t ticks = pdMS_TO_TICKS(period_ms);
    if (ticks == 0U) {
        ticks = 1U;
    }
    if (xTimerChangePeriod(timer, ticks, 0) != pdPASS) {
        ESP_LOGW(TAG, "xTimerChangePeriod failed for %s", pcTimerGetName(timer));
    }
}

static void start_timer_with_mode(TimerHandle_t timer, uint32_t period_ms,
                                  game_mode_t mode, UBaseType_t reload)
{
    if (timer == NULL) {
        return;
    }
    if (xTimerStop(timer, 0) != pdPASS) {
        ESP_LOGW(TAG, "xTimerStop before start failed for %s", pcTimerGetName(timer));
    }
    uint32_t packed = bump_timer_token(timer, mode);
    vTimerSetTimerID(timer, (void *)(uintptr_t)packed);
    vTimerSetReloadMode(timer, reload);
    app_timer_set_period_checked(timer, period_ms);
}

void app_timer_start_oneshot(TimerHandle_t timer, uint32_t period_ms, game_mode_t mode)
{
    start_timer_with_mode(timer, period_ms, mode, pdFALSE);
}

void app_timer_start_periodic(TimerHandle_t timer, uint32_t period_ms, game_mode_t mode)
{
    start_timer_with_mode(timer, period_ms, mode, pdTRUE);
}

void app_arcade_timer_start(uint32_t period_ms, game_mode_t mode)
{
    app_timer_start_periodic(g_arcade_tick_timer, period_ms, mode);
}

void app_arcade_timer_set_period(uint32_t period_ms)
{
    app_timer_set_period_checked(g_arcade_tick_timer, period_ms);
}

void app_arcade_timer_stop(void)
{
    app_timer_stop_checked(g_arcade_tick_timer);
}

/* --------------------------------------------------------------------------
 * App State & Save Helpers (Called from GAME_task)
 * -------------------------------------------------------------------------- */
void app_mark_screen_enter(void)
{
    s_input_accept_after = xTaskGetTickCount();
    s_end_lockout_active = false;
}

void app_arm_end_lockout(void)
{
    s_end_lockout_until = xTaskGetTickCount() + pdMS_TO_TICKS(END_LOCKOUT_MS);
    s_end_lockout_active = true;
}

void app_wallet_add_raw(uint32_t amount)
{
    if (amount == 0U) {
        return;
    }
    uint32_t next = g_app.save.wallet_money + amount;
    if (next > LOGIC_MAX_WALLET) {
        next = LOGIC_MAX_WALLET;
    }
    g_app.save.wallet_money = next;
    app_request_save();
}

uint32_t app_wallet_add(uint32_t amount)
{
    uint32_t actual = g_app.save.coin_double_ready ? (amount * 2U) : amount;
    app_wallet_add_raw(actual);
    return actual;
}

bool app_wallet_try_spend(uint32_t amount)
{
    if (g_app.save.wallet_money < amount) {
        return false;
    }
    g_app.save.wallet_money -= amount;
    app_request_save();
    return true;
}

uint32_t app_wallet_get(void)
{
    return g_app.save.wallet_money;
}

void app_record_game_start(void)
{
    g_run_started = true;
    g_app.save.games_played++;
    meta_on_game_start(g_app.active_game);
    app_request_save();
}

void meta_fx_trigger_win(void)
{
    s_fx_mode = FX_WIN;
    s_fx_step = 0U;
    app_timer_start_periodic(g_fx_timer, FX_FRAME_MS, g_app.active_game);
}

void meta_fx_trigger_lose(void)
{
    s_fx_mode = FX_LOSE;
    s_fx_step = 0U;
    app_timer_start_periodic(g_fx_timer, FX_FRAME_MS, g_app.active_game);
}

void app_record_score(uint8_t game_idx, uint32_t score, bool is_win)
{
    if (game_idx < GAME_COUNT && score > g_app.save.high_scores[game_idx]) {
        g_app.save.high_scores[game_idx] = score;
    }
    if (is_win) {
        g_app.save.total_wins++;
    }
    bool run_over = !is_win ||
        (g_app.active_game == GAME_MODE_MEMORY &&
         g_app.game.mem.state == MEM_STATE_ALL_CLEAR);
    if (run_over) {
        g_run_started = false;
    }
    meta_on_game_end(g_app.active_game, score, is_win);
    if (g_app.active_game >= GAME_MODE_RPS && g_app.active_game <= GAME_MODE_FLAPPY) {
        if (is_win) {
            meta_fx_trigger_win();
        } else {
            meta_fx_trigger_lose();
        }
    }
}

game_difficulty_t app_get_difficulty(void)
{
    return (game_difficulty_t)(g_app.save.difficulty % 3U);
}

uint8_t app_get_skin_id(void)
{
    return g_app.save.skin_id;
}

uint8_t app_get_skin_for_game(game_mode_t mode)
{
    switch (mode) {
    case GAME_MODE_DINO:
        return g_app.save.skin_dino;
    case GAME_MODE_SHOOTER:
    case GAME_MODE_RUSH:
        return g_app.save.skin_car;
    case GAME_MODE_FLAPPY:
        return g_app.save.skin_bird;
    case GAME_MODE_MENU:
    case GAME_MODE_RPS:
    case GAME_MODE_MEMORY:
    case GAME_MODE_MOLE:
    case GAME_MODE_RHYTHM:
    case GAME_MODE_SLOTS:
    case GAME_MODE_SHOP:
    case GAME_MODE_SETTINGS:
    case GAME_MODE_STATS:
    case GAME_MODE_ACHIEVEMENTS:
    case GAME_MODE_INVENTORY:
    default:
        return g_app.save.skin_id;
    }
}

bool app_try_consume_shield(void)
{
    if (g_app.save.shields > 0U) {
        g_app.save.shields--;
        app_request_save();
        return true;
    }
    return false;
}

bool app_try_consume_extra_life(void)
{
    if (g_app.save.extra_lives > 0U) {
        g_app.save.extra_lives--;
        app_request_save();
        return true;
    }
    return false;
}

void app_reset_save_data(void)
{
    init_default_save(&g_app.save);
    app_sound_set_muted(false);
    app_sound_set_menu_bgm(false, false);
    app_sound_set_bgm_track(0U);
    app_sound_set_sfx_style(0U);
    app_request_save();
    app_flush_save_if_dirty();
}

void app_log_rtos_stats(void)
{
#if (configUSE_TRACE_FACILITY || configGENERATE_RUN_TIME_STATS) && configUSE_STATS_FORMATTING_FUNCTIONS
    static char stats_buf[1024];
#endif
    ESP_LOGI(TAG, "Heap: free=%u B, min_ever=%u B",
             (unsigned)xPortGetFreeHeapSize(),
             (unsigned)xPortGetMinimumEverFreeHeapSize());
#if configUSE_TRACE_FACILITY && configUSE_STATS_FORMATTING_FUNCTIONS
    vTaskList(stats_buf);
    ESP_LOGI(TAG, "Task List (Name, State, Prio, StackHWM, Num):\n%s", stats_buf);
#endif
#if configGENERATE_RUN_TIME_STATS && configUSE_STATS_FORMATTING_FUNCTIONS
    vTaskGetRunTimeStats(stats_buf);
    ESP_LOGI(TAG, "Run Time Stats:\n%s", stats_buf);
#endif
}

/* --------------------------------------------------------------------------
 * Timer Callbacks (Tmr Svc: non-blocking, zero mutexes)
 * -------------------------------------------------------------------------- */
static void send_timer_evt(TimerHandle_t xTimer, timer_evt_type_t evt_type)
{
    uint32_t packed = (uint32_t)(uintptr_t)pvTimerGetTimerID(xTimer);
    app_evt_t evt = {
        .type = APP_EVT_TIMER,
        .payload.timer = {
            .type = evt_type,
            .target_mode = (game_mode_t)(packed >> 24),
            .token = (packed & 0x00FFFFFFU),
        },
    };
    if (xQueueSend(g_app_evt_queue, &evt, 0) != pdPASS) {
        atomic_fetch_add(&s_timer_evt_drop_count, 1U);
    }
}

static void timer_input_timeout_cb(TimerHandle_t t)  { send_timer_evt(t, TIMER_EVT_INPUT_TIMEOUT); }
static void timer_phase_cb(TimerHandle_t t)          { send_timer_evt(t, TIMER_EVT_PHASE_DONE); }
static void timer_arcade_tick_cb(TimerHandle_t t)    { send_timer_evt(t, TIMER_EVT_ARCADE_TICK); }
static void timer_shooter_bullet_cb(TimerHandle_t t) { send_timer_evt(t, TIMER_EVT_SHOOTER_BULLET); }
static void timer_shooter_wave_cb(TimerHandle_t t)   { send_timer_evt(t, TIMER_EVT_SHOOTER_WAVE); }
static void timer_idle_cb(TimerHandle_t t)           { send_timer_evt(t, TIMER_EVT_IDLE_TIMEOUT); }
static void timer_fx_cb(TimerHandle_t t)             { send_timer_evt(t, TIMER_EVT_FX_TICK); }

/* --------------------------------------------------------------------------
 * Pause / Resume / Menu / Rendering
 * -------------------------------------------------------------------------- */
static void stop_all_game_timers(void)
{
    app_timer_stop_checked(g_input_timeout_timer);
    app_timer_stop_checked(g_phase_timer);
    app_timer_stop_checked(g_shooter_bullet_timer);
    app_timer_stop_checked(g_shooter_wave_timer);
    app_arcade_timer_stop();
}

static TickType_t calc_remaining_ticks(TimerHandle_t t)
{
    TickType_t now = xTaskGetTickCount();
    TickType_t exp = xTimerGetExpiryTime(t);
    int32_t diff = (int32_t)(exp - now);
    return (diff > 0) ? (TickType_t)diff : 1U;
}

static void pause_active_game(void)
{
    memset(&g_paused_timers, 0, sizeof(g_paused_timers));

    if (xTimerIsTimerActive(g_input_timeout_timer) != pdFALSE) {
        g_paused_timers.input_active = true;
        g_paused_timers.input_rem_ticks = calc_remaining_ticks(g_input_timeout_timer);
    }
    if (xTimerIsTimerActive(g_phase_timer) != pdFALSE) {
        g_paused_timers.phase_active = true;
        g_paused_timers.phase_rem_ticks = calc_remaining_ticks(g_phase_timer);
    }
    if (xTimerIsTimerActive(g_arcade_tick_timer) != pdFALSE) {
        g_paused_timers.arcade_active = true;
        g_paused_timers.arcade_period_ticks = xTimerGetPeriod(g_arcade_tick_timer);
    }
    if (xTimerIsTimerActive(g_shooter_bullet_timer) != pdFALSE) {
        g_paused_timers.bullet_active = true;
        g_paused_timers.bullet_period_ticks = xTimerGetPeriod(g_shooter_bullet_timer);
    }
    if (xTimerIsTimerActive(g_shooter_wave_timer) != pdFALSE) {
        g_paused_timers.wave_active = true;
        g_paused_timers.wave_period_ticks = xTimerGetPeriod(g_shooter_wave_timer);
        g_paused_timers.wave_rem_ticks = calc_remaining_ticks(g_shooter_wave_timer);
    }

    stop_all_game_timers();
    s_shooter_wave_resuming = false;
    g_app.paused = true;
    app_mark_screen_enter();
    app_play_sfx(SFX_CLICK);
}

static void resume_active_game(void)
{
    g_app.paused = false;
    app_mark_screen_enter();

    if (g_paused_timers.input_active) {
        app_timer_start_oneshot(g_input_timeout_timer,
                                g_paused_timers.input_rem_ticks * portTICK_PERIOD_MS,
                                g_app.active_game);
    }
    if (g_paused_timers.phase_active) {
        app_timer_start_oneshot(g_phase_timer,
                                g_paused_timers.phase_rem_ticks * portTICK_PERIOD_MS,
                                g_app.active_game);
    }
    if (g_paused_timers.arcade_active) {
        app_arcade_timer_start(g_paused_timers.arcade_period_ticks * portTICK_PERIOD_MS,
                               g_app.active_game);
    }
    if (g_paused_timers.bullet_active) {
        app_timer_start_periodic(g_shooter_bullet_timer,
                                 g_paused_timers.bullet_period_ticks * portTICK_PERIOD_MS,
                                 g_app.active_game);
    }
    if (g_paused_timers.wave_active) {
        if (g_paused_timers.wave_rem_ticks > 0U &&
            g_paused_timers.wave_rem_ticks < g_paused_timers.wave_period_ticks) {
            s_shooter_wave_resuming = true;
            app_timer_start_oneshot(g_shooter_wave_timer,
                                    g_paused_timers.wave_rem_ticks * portTICK_PERIOD_MS,
                                    g_app.active_game);
        } else {
            s_shooter_wave_resuming = false;
            app_timer_start_periodic(g_shooter_wave_timer,
                                     g_paused_timers.wave_period_ticks * portTICK_PERIOD_MS,
                                     g_app.active_game);
        }
    }

    app_play_sfx(SFX_CLICK);
}

void app_enter_menu(void)
{
    if (g_run_started && g_app.save.coin_double_ready) {
        g_app.save.coin_double_ready = 0U;
        app_request_save();
    }
    g_run_started = false;
    s_shooter_wave_resuming = false;

    if (g_app.active_game != GAME_MODE_MENU) {
        uint8_t idx = (uint8_t)(g_app.active_game - 1U);
        if (idx < MENU_ITEM_COUNT && k_screens[idx]->stop != NULL) {
            k_screens[idx]->stop();
        }
    }
    stop_all_game_timers();
    app_timer_stop_checked(g_fx_timer);
    s_fx_mode = FX_NONE;
    s_banner_active = false;
    g_app.active_game = GAME_MODE_MENU;
    g_app.paused = false;
    app_mark_screen_enter();
    app_flush_save_if_dirty();
    app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U, true);
    ESP_LOGI(TAG, "Returned to Menu");
}

static void launch_selected_screen(uint8_t cursor)
{
    stop_all_game_timers();
    app_timer_stop_checked(g_fx_timer);
    s_fx_mode = FX_NONE;
    s_banner_active = false;
    uint8_t idx = (uint8_t)(cursor % MENU_ITEM_COUNT);
    g_app.active_game = (game_mode_t)(GAME_MODE_RPS + idx);
    g_app.paused = false;
    app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U, false);
    if (g_app.active_game <= GAME_MODE_SLOTS) {
        app_play_sfx(SFX_GAME_START);
    }
    k_screens[idx]->enter();
    ESP_LOGI(TAG, "Launched %s", k_screens[idx]->menu_title);
}

static void menu_on_input(const user_input_msg_t *msg)
{
    if (msg->action == BTN_ACT_0) {
        g_app.menu_cursor = (uint8_t)((g_app.menu_cursor + MENU_ITEM_COUNT - 1U) %
                                      MENU_ITEM_COUNT);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        g_app.menu_cursor = (uint8_t)((g_app.menu_cursor + 1U) % MENU_ITEM_COUNT);
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        app_play_sfx(SFX_CLICK);
        launch_selected_screen(g_app.menu_cursor);
    }
}

static void menu_render(lcd_frame_t *frame)
{
    uint8_t idx = (uint8_t)(g_app.menu_cursor % MENU_ITEM_COUNT);
    char tmp[24];
    char qbuf[12];

    memset(frame->row, SYM_EMPTY, sizeof(frame->row));
    frame->row[0][0] = MENU_SYM_CURSOR;
    size_t len0 = strlen(k_screens[idx]->menu_title);
    if (len0 > LCD_COLS - 1U) {
        len0 = LCD_COLS - 1U;
    }
    memcpy(&frame->row[0][1], k_screens[idx]->menu_title, len0);

    meta_quest_format_short(qbuf);
    snprintf(tmp, sizeof(tmp), "%-11.11s ", qbuf);
    memcpy(frame->row[1], tmp, 12U);
    logic_format_money_4cols(g_app.save.wallet_money, &frame->row[1][12]);
}

static void pause_render(lcd_frame_t *frame)
{
    uint8_t idx = (uint8_t)(g_app.active_game - 1U);
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));
    const char *title = (idx < MENU_ITEM_COUNT) ? k_screens[idx]->menu_title : "GAME";
    snprintf(tmp, sizeof(tmp), "PAUSED %-9.9s", title);
    memcpy(frame->row[0], tmp, LCD_COLS);
    memcpy(frame->row[1], "0:CONT    2:MENU", LCD_COLS);
}

static void fx_render_overlay(lcd_frame_t *frame)
{
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));
    frame->pack = SYM_PACK_FX;

    if (s_fx_mode == FX_BOOT) {
        memcpy(frame->row[0], "   ESP32 GAME   ", LCD_COLS);
        frame->row[0][0] = FX_SYM_JOY_L;
        frame->row[0][1] = FX_SYM_JOY_R;
        frame->row[0][14] = FX_SYM_JOY_L;
        frame->row[0][15] = FX_SYM_JOY_R;
        memcpy(frame->row[1], "  CONSOLE v3.0  ", LCD_COLS);
        frame->row[1][0] = FX_SYM_SPARK_2;
        frame->row[1][15] = FX_SYM_SPARK_2;
    } else if (s_fx_mode == FX_WIN) {
        uint8_t f = s_fx_step & 3U;
        uint8_t s0 = (f == 0U) ? FX_SYM_SPARK_1 : ((f == 1U) ? FX_SYM_SPARK_2 : ((f == 2U) ? FX_SYM_SPARK_3 : SYM_EMPTY));
        uint8_t s1 = (f == 2U) ? FX_SYM_SPARK_1 : ((f == 3U) ? FX_SYM_SPARK_2 : ((f == 0U) ? FX_SYM_SPARK_3 : SYM_EMPTY));
        memcpy(frame->row[0], "     WIN!       ", LCD_COLS);
        frame->row[0][0] = s0;
        frame->row[0][2] = s1;
        frame->row[0][4] = FX_SYM_TROPHY;
        frame->row[0][10] = FX_SYM_TROPHY;
        frame->row[0][12] = s1;
        frame->row[0][15] = s0;

        frame->row[1][1] = s1;
        frame->row[1][4] = s0;
        frame->row[1][7] = FX_SYM_HEART;
        frame->row[1][8] = FX_SYM_HEART;
        frame->row[1][11] = s0;
        frame->row[1][14] = s1;
    } else if (s_fx_mode == FX_LOSE) {
        const char *msg = "GAME OVER";
        uint8_t shift = (s_fx_step < 4U) ? (uint8_t)(4U - s_fx_step) : 0U;
        uint8_t col = (uint8_t)(3U + shift);
        size_t len = strlen(msg);
        if (col + len > LCD_COLS) {
            len = LCD_COLS - col;
        }
        memcpy(&frame->row[0][col], msg, len);
        if (col >= 2U) {
            frame->row[0][col - 2U] = FX_SYM_SKULL;
        }
        if (col + len + 1U < LCD_COLS) {
            frame->row[0][col + len + 1U] = FX_SYM_SKULL;
        }
        memcpy(frame->row[1], "  TRY AGAIN...  ", LCD_COLS);
        frame->row[1][0] = FX_SYM_SKULL;
        frame->row[1][15] = FX_SYM_SKULL;
    }
}

static void resume_prompt_render(lcd_frame_t *frame)
{
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));
    frame->pack = SYM_PACK_MENU;
    uint8_t idx = (uint8_t)(g_rtc_resume.active_game - 1U);
    const char *title = (idx < MENU_ITEM_COUNT) ? k_screens[idx]->menu_title : "GAME";
    snprintf(tmp, sizeof(tmp), "CONT %-10.10s?", title);
    size_t l = strlen(tmp);
    if (l > LCD_COLS) l = LCD_COLS;
    memcpy(frame->row[0], tmp, l);
    memcpy(frame->row[1], "0:YES       2:NO", LCD_COLS);
}

static void publish_current_frame(void)
{
    lcd_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.skin_id = app_get_skin_for_game(g_app.active_game);
    frame.backlight_on = (g_app.save.backlight_enabled != 0U) && !s_backlight_idle_off;
    frame.display_on = true;
    frame.prepare_deep_sleep = false;

    switch (current_ui_state()) {
    case UI_FX:
        fx_render_overlay(&frame);
        break;
    case UI_RESUME:
        resume_prompt_render(&frame);
        break;
    case UI_BANNER:
        frame.pack = SYM_PACK_FX;
        memcpy(frame.row[0], s_banner_r0, LCD_COLS);
        memcpy(frame.row[1], s_banner_r1, LCD_COLS);
        frame.row[1][14] = FX_SYM_SPARK_2;
        frame.row[1][15] = FX_SYM_TROPHY;
        break;
    case UI_NAME:
        frame.pack = SYM_PACK_MENU;
        meta_name_entry_render(&frame);
        break;
    case UI_PAUSE:
        frame.pack = SYM_PACK_MENU;
        pause_render(&frame);
        break;
    case UI_GAME:
    default:
        if (g_app.active_game == GAME_MODE_MENU) {
            frame.pack = SYM_PACK_MENU;
            menu_render(&frame);
        } else {
            uint8_t idx = (uint8_t)(g_app.active_game - 1U);
            if (idx < MENU_ITEM_COUNT) {
                frame.pack = k_screens[idx]->pack;
                k_screens[idx]->render(&frame);
            } else {
                frame.pack = SYM_PACK_MENU;
                menu_render(&frame);
            }
        }
        break;
    }

    (void)xQueueOverwrite(g_frame_queue, &frame);
}

/* --------------------------------------------------------------------------
 * GAME_task: Single Owner of g_app + Event Dispatcher
 * -------------------------------------------------------------------------- */
static void handle_user_input(const user_input_msg_t *msg)
{
    if (s_bgm_idle_off) {
        s_bgm_idle_off = false;
        app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U,
                               g_app.active_game == GAME_MODE_MENU);
    }

    if (s_backlight_idle_off) {
        s_backlight_idle_off = false;
        refresh_idle_timer();
        return;
    }

    if ((int32_t)(msg->timestamp_ticks - s_input_accept_after) < 0) {
        return;
    }

    if (s_end_lockout_active) {
        if ((int32_t)(msg->timestamp_ticks - s_end_lockout_until) < 0) {
            return;
        }
        s_end_lockout_active = false;
    }

    switch (current_ui_state()) {
    case UI_FX:
        app_timer_stop_checked(g_fx_timer);
        s_fx_mode = FX_NONE;
        if (meta_pop_banner(s_banner_r0, s_banner_r1)) {
            s_banner_active = true;
        }
        break;

    case UI_RESUME:
        if (msg->action == BTN_ACT_0) {
            g_app.active_game = g_rtc_resume.active_game;
            memcpy(&g_app.game, g_rtc_resume.game_bytes, sizeof(g_app.game));
            g_paused_timers = g_rtc_resume.timers;
            g_run_started = g_rtc_resume.run_started;
            g_app.paused = true;
            g_resume_prompt_active = false;
            rtc_resume_clear();
            app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U, false);
            app_play_sfx(SFX_COIN);
        } else if (msg->action == BTN_ACT_2) {
            g_resume_prompt_active = false;
            rtc_resume_clear();
            app_play_sfx(SFX_CLICK);
        }
        break;

    case UI_BANNER:
        if (!meta_pop_banner(s_banner_r0, s_banner_r1)) {
            s_banner_active = false;
        }
        app_play_sfx(SFX_CLICK);
        break;

    case UI_NAME:
        meta_name_entry_input(msg);
        break;

    case UI_PAUSE:
        if (msg->action == BTN_ACT_EXIT_MENU || msg->action == BTN_ACT_2) {
            app_play_sfx(SFX_CLICK);
            app_enter_menu();
        } else if (msg->action == BTN_ACT_PAUSE ||
                   msg->action == BTN_ACT_0 || msg->action == BTN_ACT_1) {
            resume_active_game();
        }
        break;

    case UI_GAME:
    default:
        if (msg->action == BTN_ACT_EXIT_MENU) {
            app_enter_menu();
        } else if (msg->action == BTN_ACT_PAUSE) {
            if (g_app.active_game >= GAME_MODE_SHOP) {
                app_enter_menu();
            } else if (g_app.active_game != GAME_MODE_MENU) {
                pause_active_game();
            }
        } else if (g_app.active_game == GAME_MODE_MENU) {
            menu_on_input(msg);
        } else {
            uint8_t idx = (uint8_t)(g_app.active_game - 1U);
            if (idx < MENU_ITEM_COUNT) {
                k_screens[idx]->on_input(msg);
            }
        }
        break;
    }

    refresh_idle_timer();
}

static void GAME_task(void *pvParameters)
{
    (void)pvParameters;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    s_backlight_idle_off = false;
    s_bgm_idle_off = false;
    app_mark_screen_enter();

    if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
        s_input_accept_after = xTaskGetTickCount() + pdMS_TO_TICKS(DEEPSLEEP_WAKE_LOCKOUT_MS);
        if (rtc_resume_is_valid()) {
            g_resume_prompt_active = true;
        }
    } else {
        rtc_resume_clear();
        s_fx_mode = FX_BOOT;
        s_fx_step = 0U;
        app_timer_start_oneshot(g_fx_timer, BOOT_LOGO_MS, GAME_MODE_MENU);
    }

    app_sound_set_muted(g_app.save.sound_enabled == 0U);
    app_sound_set_bgm_track(g_app.save.bgm_track);
    app_sound_set_sfx_style(g_app.save.sfx_style);
    app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U, true);
    refresh_idle_timer();
    publish_current_frame();

    app_evt_t evt;
    for (;;) {
        (void)esp_task_wdt_reset();

        if (xQueueReceive(g_app_evt_queue, &evt, pdMS_TO_TICKS(GAME_WDT_POLL_MS)) != pdPASS) {
            continue;
        }

        uint32_t drops = atomic_exchange(&s_timer_evt_drop_count, 0U);
        if (drops > 0U) {
            ESP_LOGW(TAG, "Dropped %lu timer events", (unsigned long)drops);
        }

        bool need_render = false;

        if (evt.type == APP_EVT_USER_INPUT) {
            handle_user_input(&evt.payload.user);
            need_render = true;
        } else if (evt.type == APP_EVT_TIMER) {
            const timer_evt_t *te = &evt.payload.timer;
            uint32_t slot = (uint32_t)te->type;
            if (slot >= 8U || te->token == 0U || te->token != s_timer_tokens[slot]) {
                continue;
            }

            if (te->type == TIMER_EVT_FX_TICK) {
                if (s_fx_mode == FX_BOOT) {
                    s_fx_mode = FX_NONE;
                    need_render = true;
                } else if (s_fx_mode == FX_WIN || s_fx_mode == FX_LOSE) {
                    s_fx_step++;
                    if (s_fx_step >= FX_TOTAL_STEPS) {
                        app_timer_stop_checked(g_fx_timer);
                        s_fx_mode = FX_NONE;
                        if (meta_pop_banner(s_banner_r0, s_banner_r1)) {
                            s_banner_active = true;
                        }
                    }
                    need_render = true;
                }
            } else if (te->type == TIMER_EVT_IDLE_TIMEOUT) {
                if (!is_idle_sleep_eligible()) {
                    continue;
                }
                if (!g_deep_sleep_armed) {
                    if (g_app.save.backlight_enabled != 0U) {
                        s_backlight_idle_off = true;
                        need_render = true;
                    }
                    if (!s_bgm_idle_off) {
                        s_bgm_idle_off = true;
                        app_sound_set_menu_bgm(false, false);
                    }
#if CONFIG_GAME_ENABLE_POWER_SAVE
                    uint32_t sleep_ms = g_app.paused ? IDLE_PAUSED_SLEEP_MS : IDLE_DEEP_SLEEP_MS;
                    g_deep_sleep_armed = true;
                    app_timer_start_oneshot(g_idle_timer, sleep_ms, g_app.active_game);
#endif
                } else {
#if CONFIG_GAME_ENABLE_POWER_SAVE
                    enter_deep_sleep_now();
#endif
                }
            } else if (!g_app.paused && te->target_mode == g_app.active_game &&
                       g_app.active_game != GAME_MODE_MENU) {
                if (te->type == TIMER_EVT_SHOOTER_WAVE && s_shooter_wave_resuming) {
                    s_shooter_wave_resuming = false;
                    app_timer_start_periodic(g_shooter_wave_timer,
                                             g_paused_timers.wave_period_ticks * portTICK_PERIOD_MS,
                                             g_app.active_game);
                }
                bool was_eligible = is_idle_sleep_eligible();
                uint8_t idx = (uint8_t)(g_app.active_game - 1U);
                if (idx < MENU_ITEM_COUNT) {
                    k_screens[idx]->on_timer(te->type);
                    need_render = true;
                }
                if (is_idle_sleep_eligible() != was_eligible) {
                    refresh_idle_timer();
                }
            }
        }

        if (current_ui_state() == UI_GAME && is_idle_sleep_eligible()) {
            if (meta_pop_banner(s_banner_r0, s_banner_r1)) {
                s_banner_active = true;
                need_render = true;
            }
        }

        if (need_render) {
            publish_current_frame();
        }
    }
}

void app_main(void)
{
#if CONFIG_GAME_ENABLE_POWER_SAVE
    if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
        for (int i = 0; i < (int)BTN_COUNT; i++) {
            gpio_set_direction(k_btn_gpios[i], GPIO_MODE_INPUT);
            gpio_set_pull_mode(k_btn_gpios[i], GPIO_PULLUP_ONLY);
        }
        esp_rom_delay_us(100);
        if (gpio_get_level(k_btn_gpios[0]) == 0 &&
            gpio_get_level(k_btn_gpios[1]) == 0 &&
            gpio_get_level(k_btn_gpios[2]) == 0) {
            ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(60ULL * 1000000ULL));
            esp_deep_sleep_start();
        }
    }
#endif

    ESP_LOGI(TAG, "Booting ESP32-C3 Game Console (Modular RTOS + Save v3)...");

    save_nvs_load();
    power_management_init();

    g_app_evt_queue = xQueueCreateStatic(24U, sizeof(app_evt_t),
                                         s_evt_queue_storage, &s_evt_queue_ctrl);
    configASSERT(g_app_evt_queue != NULL);

    app_lcd_init_handles();
    app_storage_init_handles();

    g_input_timeout_timer = xTimerCreateStatic(
        "t_timeout", pdMS_TO_TICKS(15000), pdFALSE, NULL,
        timer_input_timeout_cb, &s_timer_bufs[0]);
    g_phase_timer = xTimerCreateStatic(
        "t_phase", pdMS_TO_TICKS(1500), pdFALSE, NULL,
        timer_phase_cb, &s_timer_bufs[1]);
    g_shooter_bullet_timer = xTimerCreateStatic(
        "t_bullet", pdMS_TO_TICKS(150), pdTRUE, NULL,
        timer_shooter_bullet_cb, &s_timer_bufs[2]);
    g_shooter_wave_timer = xTimerCreateStatic(
        "t_wave", pdMS_TO_TICKS(1000), pdTRUE, NULL,
        timer_shooter_wave_cb, &s_timer_bufs[3]);
    g_arcade_tick_timer = xTimerCreateStatic(
        "t_arcade", pdMS_TO_TICKS(150), pdTRUE, NULL,
        timer_arcade_tick_cb, &s_timer_bufs[4]);
    g_idle_timer = xTimerCreateStatic(
        "t_idle", pdMS_TO_TICKS(IDLE_BACKLIGHT_MS), pdFALSE, NULL,
        timer_idle_cb, &s_timer_bufs[5]);
    g_fx_timer = xTimerCreateStatic(
        "t_fx", pdMS_TO_TICKS(FX_FRAME_MS), pdFALSE, NULL,
        timer_fx_cb, &s_timer_bufs[6]);

    configASSERT(g_input_timeout_timer != NULL);
    configASSERT(g_phase_timer != NULL);
    configASSERT(g_shooter_bullet_timer != NULL);
    configASSERT(g_shooter_wave_timer != NULL);
    configASSERT(g_arcade_tick_timer != NULL);
    configASSERT(g_idle_timer != NULL);
    configASSERT(g_fx_timer != NULL);

    app_lcd_start_task();
    app_input_start_task();
    app_storage_start_task();
    app_sound_init();
    buttons_gpio_init();

    s_game_task_handle = xTaskCreateStatic(
        GAME_task, "GAME_task",
        sizeof(s_game_task_stack) / sizeof(s_game_task_stack[0]),
        NULL, 4, s_game_task_stack, &s_game_task_tcb);
    configASSERT(s_game_task_handle != NULL);

    ESP_LOGI(TAG, "Console ready.");
}
