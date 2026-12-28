#include <limits.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "CLCD_I2C.h"
#include "app_state.h"
#include "game_symbols.h"

static const char *TAG = "GAME_CONSOLE";

#define SCAN_MS              5U
#define STABLE_COUNT         4U
#define COMBO_WINDOW_MS      50U
#define MENU_EXIT_HOLD_MS    1000U
#define IDLE_BACKLIGHT_MS    30000U
#define IDLE_DEEP_SLEEP_MS   270000U
#define IDLE_PAUSED_SLEEP_MS 870000U
#define DEEPSLEEP_WAKE_LOCKOUT_MS 500U
#define END_LOCKOUT_MS       800U
#define GAME_WDT_POLL_MS     3000U
#define NVS_NAMESPACE        "console"
#define NVS_KEY_SAVE_BLOB    "save_v1"
#define NVS_KEY_LEGACY_WALLET "wallet"

static const gpio_num_t k_btn_gpios[3] = {
    CONFIG_GAME_BTN_0_GPIO,
    CONFIG_GAME_BTN_1_GPIO,
    CONFIG_GAME_BTN_2_GPIO,
};

static const game_ops_t *const k_screens[MENU_ITEM_COUNT] = {
    &g_rps_ops,     &g_memory_ops,   &g_shooter_ops,
    &g_dino_ops,    &g_mole_ops,     &g_rush_ops,
    &g_rhythm_ops,  &g_flappy_ops,   &g_slots_ops,
    &g_shop_ops,    &g_settings_ops, &g_stats_ops,
    &g_ach_ops,     &g_inv_ops,
};

_Static_assert(sizeof(k_screens) / sizeof(k_screens[0]) == MENU_ITEM_COUNT,
               "Menu table must match MENU_ITEM_COUNT");

#define BOOT_LOGO_MS   2000U
#define FX_FRAME_MS    125U
#define FX_TOTAL_STEPS 4U
#define RTC_RESUME_MAGIC   0xC3A55AA3UL
#define RTC_RESUME_VERSION 2U

/* --------------------------------------------------------------------------
 * Static RTOS Storage & Handles (Single-Owner GAME_task Architecture)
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
static TimerHandle_t s_idle_timer = NULL;

static StaticTimer_t s_timer_bufs[7];

static StaticQueue_t s_evt_queue_ctrl;
static uint8_t s_evt_queue_storage[24U * sizeof(app_evt_t)];
static QueueHandle_t s_app_evt_queue = NULL;

static StaticQueue_t s_frame_queue_ctrl;
static uint8_t s_frame_queue_storage[sizeof(lcd_frame_t)];
static QueueHandle_t s_frame_queue = NULL;

static StaticQueue_t s_storage_queue_ctrl;
static uint8_t s_storage_queue_storage[sizeof(console_save_t)];
static QueueHandle_t s_storage_queue = NULL;

static StaticSemaphore_t s_storage_flush_req_ctrl;
static SemaphoreHandle_t s_storage_flush_req_sem = NULL;
static StaticSemaphore_t s_storage_flush_done_ctrl;
static SemaphoreHandle_t s_storage_flush_done_sem = NULL;
static StaticSemaphore_t s_lcd_sleep_ack_ctrl;
static SemaphoreHandle_t s_lcd_sleep_ack_sem = NULL;

static StaticTask_t s_lcd_task_tcb;
static StackType_t s_lcd_task_stack[4096];
static TaskHandle_t s_lcd_task_handle = NULL;

static StaticTask_t s_game_task_tcb;
static StackType_t s_game_task_stack[4096];
static TaskHandle_t s_game_task_handle = NULL;

static StaticTask_t s_button_task_tcb;
static StackType_t s_button_task_stack[2560];
static TaskHandle_t s_button_task_handle = NULL;

static StaticTask_t s_storage_task_tcb;
static StackType_t s_storage_task_stack[3072];
static TaskHandle_t s_storage_task_handle = NULL;

/* Owned exclusively by GAME_task */
static uint32_t s_timer_tokens[8] = {0};
static TickType_t s_input_accept_after = 0U;
static TickType_t s_end_lockout_until = 0U;
static bool s_end_lockout_active = false;
static bool s_backlight_idle_off = false;
static bool s_bgm_idle_off = false;
static bool s_deep_sleep_armed = false;
static bool s_save_dirty = false;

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
static bool s_resume_prompt_active = false;
static bool s_run_started = false;
static bool s_shooter_wave_resuming = false;

typedef struct {
    bool input_active;
    TickType_t input_rem_ticks;
    bool phase_active;
    TickType_t phase_rem_ticks;
    bool arcade_active;
    TickType_t arcade_period_ticks;
    bool bullet_active;
    TickType_t bullet_period_ticks;
    bool wave_active;
    TickType_t wave_period_ticks;
    TickType_t wave_rem_ticks;
} paused_timers_t;

static paused_timers_t s_paused_timers;
static atomic_uint s_timer_evt_drop_count = 0U;

/* RTC Resume snapshot persisted across deep sleep */
typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t checksum;
    game_mode_t active_game;
    bool run_started;
    paused_timers_t timers;
    uint8_t game_bytes[sizeof(g_app.game)];
} rtc_resume_t;

static RTC_DATA_ATTR rtc_resume_t s_rtc_resume;

static uint32_t fnv1a_32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = 2166136261UL;
    for (size_t i = 0U; i < len; i++) {
        h ^= p[i];
        h *= 16777619UL;
    }
    return h;
}

static bool rtc_resume_is_valid(void)
{
    if (s_rtc_resume.magic != RTC_RESUME_MAGIC ||
        s_rtc_resume.version != RTC_RESUME_VERSION) {
        return false;
    }
    if (s_rtc_resume.active_game < GAME_MODE_RPS ||
        s_rtc_resume.active_game > GAME_MODE_SLOTS) {
        return false;
    }
    uint32_t saved_crc = s_rtc_resume.checksum;
    s_rtc_resume.checksum = 0U;
    uint32_t calc = fnv1a_32(&s_rtc_resume, sizeof(s_rtc_resume));
    s_rtc_resume.checksum = saved_crc;
    return (calc == saved_crc);
}

static void rtc_resume_save(void)
{
    memset(&s_rtc_resume, 0, sizeof(s_rtc_resume));
    s_rtc_resume.magic = RTC_RESUME_MAGIC;
    s_rtc_resume.version = RTC_RESUME_VERSION;
    s_rtc_resume.active_game = g_app.active_game;
    s_rtc_resume.run_started = s_run_started;
    s_rtc_resume.timers = s_paused_timers;
    memcpy(s_rtc_resume.game_bytes, &g_app.game, sizeof(g_app.game));
    s_rtc_resume.checksum = 0U;
    s_rtc_resume.checksum = fnv1a_32(&s_rtc_resume, sizeof(s_rtc_resume));
}

static void rtc_resume_clear(void)
{
    s_rtc_resume.magic = 0U;
    s_rtc_resume.checksum = 0U;
}

/* --------------------------------------------------------------------------
 * Save Blob Defaults & NVS Persistence (Owned by storage_task)
 * -------------------------------------------------------------------------- */
static void init_default_save(console_save_t *save)
{
    memset(save, 0, sizeof(*save));
    save->version = SAVE_BLOB_VERSION;
    save->wallet_money = APP_STARTER_WALLET;
    save->sound_enabled = 1U;
    save->backlight_enabled = 1U;
    save->difficulty = (uint8_t)GAME_DIFF_NORMAL;
    save->skin_id = 0U;
    save->extra_lives = 0U;
    save->shields = 0U;
    save->menu_bgm = 0U;
    meta_init_defaults(save);
}

static void clamp_common_save(console_save_t *save)
{
    if (save->wallet_money > LOGIC_MAX_WALLET) {
        save->wallet_money = LOGIC_MAX_WALLET;
    }
    if (save->difficulty > (uint8_t)GAME_DIFF_HARD) {
        save->difficulty = (uint8_t)GAME_DIFF_NORMAL;
    }
    if (save->shields > 3U) {
        save->shields = 3U;
    }
    if (save->extra_lives > 3U) {
        save->extra_lives = 3U;
    }
    if (save->skin_id > 1U) {
        save->skin_id = 1U;
    }
    meta_sanitize_save(save);
}

static void save_nvs_load(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    init_default_save(&g_app.save);

    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) == ESP_OK) {
        console_save_t loaded = g_app.save;
        size_t len = sizeof(loaded);
        if (nvs_get_blob(handle, NVS_KEY_SAVE_BLOB, &loaded, &len) == ESP_OK &&
            len >= sizeof(console_save_v1_t) && len <= sizeof(loaded)) {
            if (loaded.version == SAVE_BLOB_VERSION) {
                clamp_common_save(&loaded);
                g_app.save = loaded;
                ESP_LOGI(TAG, "Loaded save v2 (wallet=$%lu)",
                         (unsigned long)g_app.save.wallet_money);
            } else if (loaded.version == 1U) {
                console_save_t migrated;
                init_default_save(&migrated);
                memcpy(&migrated, &loaded, sizeof(console_save_v1_t));
                migrated.version = SAVE_BLOB_VERSION;
                if (migrated.skin_id > 0U) {
                    migrated.skins_owned = SKIN_BIT_ALL;
                    migrated.skin_dino = 1U;
                    migrated.skin_car = 1U;
                    migrated.skin_bird = 1U;
                }
                for (uint8_t g = 0U; g < TOP3_GAME_COUNT; g++) {
                    if (migrated.high_scores[g] > 0U) {
                        migrated.top3[g][0].score = migrated.high_scores[g];
                        memcpy(migrated.top3[g][0].name, "---", 4U);
                    }
                }
                clamp_common_save(&migrated);
                g_app.save = migrated;
                s_save_dirty = true;
                ESP_LOGI(TAG, "Migrated save v1 -> v2 (wallet=$%lu)",
                         (unsigned long)g_app.save.wallet_money);
            }
        } else {
            uint32_t legacy_wallet = APP_STARTER_WALLET;
            if (nvs_get_u32(handle, NVS_KEY_LEGACY_WALLET, &legacy_wallet) == ESP_OK) {
                if (legacy_wallet > LOGIC_MAX_WALLET) {
                    legacy_wallet = LOGIC_MAX_WALLET;
                }
                g_app.save.wallet_money = legacy_wallet;
                s_save_dirty = true;
                ESP_LOGI(TAG, "Migrated legacy NVS wallet: $%lu",
                         (unsigned long)legacy_wallet);
            }
        }
        nvs_close(handle);
    }
}

static void write_save_to_nvs(const console_save_t *cur, console_save_t *last_saved)
{
    if (memcmp(cur, last_saved, sizeof(*cur)) == 0) {
        return;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, NVS_KEY_SAVE_BLOB, cur, sizeof(*cur));
        if (err == ESP_OK) {
            esp_err_t erase_err = nvs_erase_key(handle, NVS_KEY_LEGACY_WALLET);
            if (erase_err != ESP_OK && erase_err != ESP_ERR_NVS_NOT_FOUND) {
                ESP_LOGW(TAG, "Legacy wallet erase failed: %s", esp_err_to_name(erase_err));
            }
            err = nvs_commit(handle);
        }
        nvs_close(handle);
        if (err == ESP_OK) {
            *last_saved = *cur;
        } else {
            ESP_LOGW(TAG, "NVS save failed: %s", esp_err_to_name(err));
        }
    } else {
        ESP_LOGW(TAG, "NVS open failed: %s", esp_err_to_name(err));
    }
}

static void storage_task(void *pvParameters)
{
    (void)pvParameters;
    console_save_t last_saved = g_app.save;
    console_save_t pending = g_app.save;

    for (;;) {
        if (xQueueReceive(s_storage_queue, &pending, portMAX_DELAY) == pdPASS) {
            /* Debounce rapid coin pickups unless immediate flush is requested */
            if (xSemaphoreTake(s_storage_flush_req_sem, pdMS_TO_TICKS(500)) == pdTRUE) {
                (void)xQueueReceive(s_storage_queue, &pending, 0);
                write_save_to_nvs(&pending, &last_saved);
                (void)xSemaphoreGive(s_storage_flush_done_sem);
            } else {
                (void)xQueueReceive(s_storage_queue, &pending, 0);
                write_save_to_nvs(&pending, &last_saved);
            }
        }
    }
}

static void storage_flush_sync(void)
{
    if (s_storage_queue != NULL && s_storage_flush_req_sem != NULL &&
        s_storage_flush_done_sem != NULL) {
        (void)xQueueOverwrite(s_storage_queue, &g_app.save);
        (void)xSemaphoreTake(s_storage_flush_done_sem, 0);
        (void)xSemaphoreGive(s_storage_flush_req_sem);
        (void)xSemaphoreTake(s_storage_flush_done_sem, pdMS_TO_TICKS(1000));
    }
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
    if (timer == s_idle_timer)           return TIMER_EVT_IDLE_TIMEOUT;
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

void app_request_save(void)
{
    s_save_dirty = true;
}

void app_flush_save_if_dirty(void)
{
    if (s_save_dirty && s_storage_queue != NULL) {
        s_save_dirty = false;
        (void)xQueueOverwrite(s_storage_queue, &g_app.save);
    }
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

void app_wallet_add(uint32_t amount)
{
    if (g_app.save.coin_double_ready) {
        amount *= 2U;
    }
    app_wallet_add_raw(amount);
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
    s_run_started = true;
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
        s_run_started = false;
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
    static char stats_buf[1024];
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
    if (xQueueSend(s_app_evt_queue, &evt, 0) != pdPASS) {
        atomic_fetch_add(&s_timer_evt_drop_count, 1U);
    }
}

static void timer_input_timeout_cb(TimerHandle_t xTimer)
{
    send_timer_evt(xTimer, TIMER_EVT_INPUT_TIMEOUT);
}

static void timer_phase_cb(TimerHandle_t xTimer)
{
    send_timer_evt(xTimer, TIMER_EVT_PHASE_DONE);
}

static void timer_arcade_tick_cb(TimerHandle_t xTimer)
{
    send_timer_evt(xTimer, TIMER_EVT_ARCADE_TICK);
}

static void timer_shooter_bullet_cb(TimerHandle_t xTimer)
{
    send_timer_evt(xTimer, TIMER_EVT_SHOOTER_BULLET);
}

static void timer_shooter_wave_cb(TimerHandle_t xTimer)
{
    send_timer_evt(xTimer, TIMER_EVT_SHOOTER_WAVE);
}

static void timer_idle_cb(TimerHandle_t xTimer)
{
    send_timer_evt(xTimer, TIMER_EVT_IDLE_TIMEOUT);
}

static void timer_fx_cb(TimerHandle_t xTimer)
{
    send_timer_evt(xTimer, TIMER_EVT_FX_TICK);
}

/* --------------------------------------------------------------------------
 * Button Debounce (Level Interrupt + 5ms Scanner Task)
 * -------------------------------------------------------------------------- */
bool app_post_user_input(const user_input_msg_t *msg, TickType_t wait_ticks)
{
    if (msg == NULL || s_app_evt_queue == NULL) {
        return false;
    }
    app_evt_t evt = {
        .type = APP_EVT_USER_INPUT,
        .payload.user = *msg,
    };
    return (xQueueSend(s_app_evt_queue, &evt, wait_ticks) == pdPASS);
}

static void IRAM_ATTR button_isr_handler(void *arg)
{
    (void)arg;
    BaseType_t hp = pdFALSE;
    for (int i = 0; i < 3; i++) {
        gpio_intr_disable(k_btn_gpios[i]);
    }
    if (s_button_task_handle != NULL) {
        vTaskNotifyGiveFromISR(s_button_task_handle, &hp);
    }
    portYIELD_FROM_ISR(hp);
}

static void post_button_action(btn_action_t action)
{
    user_input_msg_t m = {
        .action = action,
        .timestamp_ticks = xTaskGetTickCount(),
    };
    if (!app_post_user_input(&m, pdMS_TO_TICKS(APP_QUEUE_SEND_MS))) {
        ESP_LOGW(TAG, "Event queue full, dropped action %u", (unsigned)action);
    }
}

static void button_task(void *pvParameters)
{
    (void)pvParameters;
    uint8_t cnt[3] = {0};
    uint8_t stable = 0U;
    uint32_t combo_ms = 0U;
    bool pending[2] = {false, false};
    uint32_t pend_ms[2] = {0U, 0U};
    bool pause_sent = false;
    bool exit_sent = false;

    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        do {
            for (int i = 0; i < 3; i++) {
                bool raw = (gpio_get_level(k_btn_gpios[i]) == 0);
                bool cur = ((stable >> i) & 1U) != 0U;
                if (raw == cur) {
                    cnt[i] = 0U;
                } else if (++cnt[i] >= STABLE_COUNT) {
                    stable ^= (uint8_t)(1U << i);
                    cnt[i] = 0U;
                    if (raw) {
                        if (i < 2) {
                            pending[i] = true;
                            pend_ms[i] = 0U;
                        } else {
                            post_button_action(BTN_ACT_2);
                        }
                    }
                }
            }

            if ((stable & 0x03U) == 0x03U) {
                pending[0] = false;
                pending[1] = false;
                if (!pause_sent) {
                    post_button_action(BTN_ACT_PAUSE);
                    pause_sent = true;
                }
                combo_ms += SCAN_MS;
                if (combo_ms >= MENU_EXIT_HOLD_MS && !exit_sent) {
                    post_button_action(BTN_ACT_EXIT_MENU);
                    exit_sent = true;
                }
            } else {
                for (int i = 0; i < 2; i++) {
                    if (!pending[i]) {
                        continue;
                    }
                    pend_ms[i] += SCAN_MS;
                    bool held = ((stable >> i) & 1U) != 0U;
                    if (!held || pend_ms[i] >= COMBO_WINDOW_MS) {
                        post_button_action((btn_action_t)i);
                        pending[i] = false;
                    }
                }
                combo_ms = 0U;
                pause_sent = false;
                exit_sent = false;
            }

            vTaskDelay(pdMS_TO_TICKS(SCAN_MS));
        } while (stable != 0U || cnt[0] != 0U || cnt[1] != 0U || cnt[2] != 0U ||
                 pending[0] || pending[1]);

        for (int i = 0; i < 3; i++) {
            gpio_intr_enable(k_btn_gpios[i]);
        }
    }
}

/* --------------------------------------------------------------------------
 * Power Management Helpers (Backlight Idle, Light Sleep, Deep Sleep)
 * -------------------------------------------------------------------------- */
static bool is_idle_sleep_eligible(void)
{
    if (g_app.active_game == GAME_MODE_MENU || g_app.paused ||
        g_app.active_game >= GAME_MODE_SHOP) {
        return true;
    }

    switch (g_app.active_game) {
    case GAME_MODE_RPS:
        return g_app.game.rps.state != RPS_STATE_PLAYING;
    case GAME_MODE_MEMORY:
        return g_app.game.mem.state != MEM_STATE_SHOW &&
               g_app.game.mem.state != MEM_STATE_INPUT;
    case GAME_MODE_SHOOTER:
        return g_app.game.shooter.state != SHOOTER_STATE_PLAYING;
    case GAME_MODE_DINO:
        return g_app.game.dino.state != DINO_STATE_PLAYING;
    case GAME_MODE_MOLE:
        return g_app.game.mole.state != MOLE_STATE_PLAYING;
    case GAME_MODE_RUSH:
        return g_app.game.rush.state != RUSH_STATE_PLAYING;
    case GAME_MODE_RHYTHM:
        return g_app.game.rhythm.state != RHYTHM_STATE_PLAYING;
    case GAME_MODE_FLAPPY:
        return g_app.game.flappy.state != FLAPPY_STATE_PLAYING;
    case GAME_MODE_SLOTS:
        return g_app.game.slots.state != SLOTS_STATE_SPINNING;
    case GAME_MODE_MENU:
    case GAME_MODE_SHOP:
    case GAME_MODE_SETTINGS:
    case GAME_MODE_STATS:
    case GAME_MODE_ACHIEVEMENTS:
    case GAME_MODE_INVENTORY:
    default:
        return true;
    }
}

static void refresh_idle_timer(void)
{
    s_deep_sleep_armed = false;
    if (is_idle_sleep_eligible()) {
        app_timer_start_oneshot(s_idle_timer, IDLE_BACKLIGHT_MS, g_app.active_game);
    } else {
        app_timer_stop_checked(s_idle_timer);
    }
}

static bool any_button_pressed(void)
{
    return (gpio_get_level(k_btn_gpios[0]) == 0 ||
            gpio_get_level(k_btn_gpios[1]) == 0 ||
            gpio_get_level(k_btn_gpios[2]) == 0);
}

static void enter_deep_sleep_now(void)
{
    ESP_LOGI(TAG, "Entering deep sleep after idle...");
    app_flush_save_if_dirty();
    storage_flush_sync();

    if (s_resume_prompt_active) {
        /* Preserve existing RTC resume snapshot if user didn't answer yet */
    } else if (g_app.paused && g_app.active_game >= GAME_MODE_RPS &&
               g_app.active_game <= GAME_MODE_SLOTS) {
        rtc_resume_save();
    } else {
        rtc_resume_clear();
    }

    lcd_frame_t off_frame;
    memset(&off_frame, 0, sizeof(off_frame));
    off_frame.pack = SYM_PACK_MENU;
    off_frame.backlight_on = false;
    off_frame.display_on = false;
    off_frame.prepare_deep_sleep = true;
    memset(off_frame.row, SYM_EMPTY, sizeof(off_frame.row));
    (void)xSemaphoreTake(s_lcd_sleep_ack_sem, 0);
    (void)xQueueOverwrite(s_frame_queue, &off_frame);
    (void)xSemaphoreTake(s_lcd_sleep_ack_sem, pdMS_TO_TICKS(500));

    /* Wait up to 10s for buttons to be released before arming low-level wake */
    for (int n = 0; n < 200 && any_button_pressed(); n++) {
        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    (void)esp_task_wdt_delete(NULL);

    uint64_t wake_mask = 0U;
    for (int i = 0; i < 3; i++) {
        if (gpio_get_level(k_btn_gpios[i]) != 0) {
            wake_mask |= (1ULL << k_btn_gpios[i]);
        }
    }
    if (wake_mask != 0U) {
        ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(
            wake_mask, ESP_GPIO_WAKEUP_GPIO_LOW));
    } else {
        ESP_LOGW(TAG, "All buttons stuck low; falling back to timer wakeup");
        ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(60ULL * 1000000ULL));
    }
    esp_deep_sleep_start();
}

/* --------------------------------------------------------------------------
 * Pause / Menu / Rendering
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
    memset(&s_paused_timers, 0, sizeof(s_paused_timers));

    if (xTimerIsTimerActive(g_input_timeout_timer) != pdFALSE) {
        s_paused_timers.input_active = true;
        s_paused_timers.input_rem_ticks = calc_remaining_ticks(g_input_timeout_timer);
    }
    if (xTimerIsTimerActive(g_phase_timer) != pdFALSE) {
        s_paused_timers.phase_active = true;
        s_paused_timers.phase_rem_ticks = calc_remaining_ticks(g_phase_timer);
    }
    if (xTimerIsTimerActive(g_arcade_tick_timer) != pdFALSE) {
        s_paused_timers.arcade_active = true;
        s_paused_timers.arcade_period_ticks = xTimerGetPeriod(g_arcade_tick_timer);
    }
    if (xTimerIsTimerActive(g_shooter_bullet_timer) != pdFALSE) {
        s_paused_timers.bullet_active = true;
        s_paused_timers.bullet_period_ticks = xTimerGetPeriod(g_shooter_bullet_timer);
    }
    if (xTimerIsTimerActive(g_shooter_wave_timer) != pdFALSE) {
        s_paused_timers.wave_active = true;
        s_paused_timers.wave_period_ticks = xTimerGetPeriod(g_shooter_wave_timer);
        s_paused_timers.wave_rem_ticks = calc_remaining_ticks(g_shooter_wave_timer);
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

    if (s_paused_timers.input_active) {
        app_timer_start_oneshot(g_input_timeout_timer,
                                s_paused_timers.input_rem_ticks * portTICK_PERIOD_MS,
                                g_app.active_game);
    }
    if (s_paused_timers.phase_active) {
        app_timer_start_oneshot(g_phase_timer,
                                s_paused_timers.phase_rem_ticks * portTICK_PERIOD_MS,
                                g_app.active_game);
    }
    if (s_paused_timers.arcade_active) {
        app_arcade_timer_start(s_paused_timers.arcade_period_ticks * portTICK_PERIOD_MS,
                               g_app.active_game);
    }
    if (s_paused_timers.bullet_active) {
        app_timer_start_periodic(g_shooter_bullet_timer,
                                 s_paused_timers.bullet_period_ticks * portTICK_PERIOD_MS,
                                 g_app.active_game);
    }
    if (s_paused_timers.wave_active) {
        if (s_paused_timers.wave_rem_ticks > 0U &&
            s_paused_timers.wave_rem_ticks < s_paused_timers.wave_period_ticks) {
            s_shooter_wave_resuming = true;
            app_timer_start_oneshot(g_shooter_wave_timer,
                                    s_paused_timers.wave_rem_ticks * portTICK_PERIOD_MS,
                                    g_app.active_game);
        } else {
            s_shooter_wave_resuming = false;
            app_timer_start_periodic(g_shooter_wave_timer,
                                     s_paused_timers.wave_period_ticks * portTICK_PERIOD_MS,
                                     g_app.active_game);
        }
    }

    app_play_sfx(SFX_CLICK);
}

void app_enter_menu(void)
{
    if (s_run_started && g_app.save.coin_double_ready) {
        g_app.save.coin_double_ready = 0U;
        app_request_save();
    }
    s_run_started = false;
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
    uint32_t wallet = g_app.save.wallet_money;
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
    logic_format_money_4cols(wallet, &frame->row[1][12]);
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
        memcpy(frame->row[1], "  CONSOLE v2.0  ", LCD_COLS);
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
    uint8_t idx = (uint8_t)(s_rtc_resume.active_game - 1U);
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

    if (s_fx_mode != FX_NONE) {
        fx_render_overlay(&frame);
    } else if (s_resume_prompt_active) {
        resume_prompt_render(&frame);
    } else if (s_banner_active) {
        frame.pack = SYM_PACK_FX;
        memcpy(frame.row[0], s_banner_r0, LCD_COLS);
        memcpy(frame.row[1], s_banner_r1, LCD_COLS);
        frame.row[1][14] = FX_SYM_SPARK_2;
        frame.row[1][15] = FX_SYM_TROPHY;
    } else if (meta_has_pending_name_entry()) {
        frame.pack = SYM_PACK_MENU;
        meta_name_entry_render(&frame);
    } else if (g_app.active_game == GAME_MODE_MENU) {
        frame.pack = SYM_PACK_MENU;
        menu_render(&frame);
    } else if (g_app.paused) {
        frame.pack = SYM_PACK_MENU;
        pause_render(&frame);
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

    (void)xQueueOverwrite(s_frame_queue, &frame);
}

/* --------------------------------------------------------------------------
 * GAME_task: Single Owner of g_app + Event Dispatcher
 * -------------------------------------------------------------------------- */
static void GAME_task(void *pvParameters)
{
    (void)pvParameters;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    s_backlight_idle_off = false;
    s_bgm_idle_off = false;
    app_mark_screen_enter();
    bool woke_from_deep_sleep = (esp_reset_reason() == ESP_RST_DEEPSLEEP);
    if (woke_from_deep_sleep) {
        s_input_accept_after = xTaskGetTickCount() + pdMS_TO_TICKS(DEEPSLEEP_WAKE_LOCKOUT_MS);
        if (rtc_resume_is_valid()) {
            s_resume_prompt_active = true;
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

        if (xQueueReceive(s_app_evt_queue, &evt, pdMS_TO_TICKS(GAME_WDT_POLL_MS)) != pdPASS) {
            continue;
        }

        uint32_t drops = atomic_exchange(&s_timer_evt_drop_count, 0U);
        if (drops > 0U) {
            ESP_LOGW(TAG, "Dropped %lu timer events", (unsigned long)drops);
        }

        bool need_render = false;

        if (evt.type == APP_EVT_USER_INPUT) {
            const user_input_msg_t *msg = &evt.payload.user;

            if (s_bgm_idle_off) {
                s_bgm_idle_off = false;
                app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U,
                                       g_app.active_game == GAME_MODE_MENU);
            }

            if (s_backlight_idle_off) {
                /* First press only wakes backlight and consumes the input */
                s_backlight_idle_off = false;
                refresh_idle_timer();
                publish_current_frame();
                continue;
            }

            if ((int32_t)(msg->timestamp_ticks - s_input_accept_after) < 0) {
                continue;
            }

            if (s_end_lockout_active) {
                if ((int32_t)(msg->timestamp_ticks - s_end_lockout_until) < 0) {
                    continue;
                }
                s_end_lockout_active = false;
            }

            if (s_fx_mode != FX_NONE) {
                app_timer_stop_checked(g_fx_timer);
                s_fx_mode = FX_NONE;
                if (meta_pop_banner(s_banner_r0, s_banner_r1)) {
                    s_banner_active = true;
                }
                refresh_idle_timer();
                publish_current_frame();
                continue;
            }

            if (s_resume_prompt_active) {
                if (msg->action == BTN_ACT_0) {
                    g_app.active_game = s_rtc_resume.active_game;
                    memcpy(&g_app.game, s_rtc_resume.game_bytes, sizeof(g_app.game));
                    s_paused_timers = s_rtc_resume.timers;
                    s_run_started = s_rtc_resume.run_started;
                    g_app.paused = true;
                    s_resume_prompt_active = false;
                    rtc_resume_clear();
                    app_sound_set_menu_bgm(g_app.save.menu_bgm != 0U, false);
                    app_play_sfx(SFX_COIN);
                } else if (msg->action == BTN_ACT_2) {
                    s_resume_prompt_active = false;
                    rtc_resume_clear();
                    app_play_sfx(SFX_CLICK);
                }
                refresh_idle_timer();
                publish_current_frame();
                continue;
            }

            if (s_banner_active) {
                if (!meta_pop_banner(s_banner_r0, s_banner_r1)) {
                    s_banner_active = false;
                }
                app_play_sfx(SFX_CLICK);
                refresh_idle_timer();
                publish_current_frame();
                continue;
            }

            if (meta_has_pending_name_entry()) {
                meta_name_entry_input(msg);
                refresh_idle_timer();
                publish_current_frame();
                continue;
            }

            if (msg->action == BTN_ACT_EXIT_MENU) {
                app_enter_menu();
                refresh_idle_timer();
                publish_current_frame();
                continue;
            }

            if (msg->action == BTN_ACT_PAUSE) {
                if (g_app.active_game >= GAME_MODE_SHOP) {
                    app_enter_menu();
                } else if (g_app.active_game != GAME_MODE_MENU) {
                    if (g_app.paused) {
                        resume_active_game();
                    } else {
                        pause_active_game();
                    }
                }
                refresh_idle_timer();
                publish_current_frame();
                continue;
            }

            if (g_app.paused) {
                if (msg->action == BTN_ACT_0 || msg->action == BTN_ACT_1) {
                    resume_active_game();
                } else if (msg->action == BTN_ACT_2) {
                    app_play_sfx(SFX_CLICK);
                    app_enter_menu();
                }
                need_render = true;
            } else if (g_app.active_game == GAME_MODE_MENU) {
                menu_on_input(msg);
                need_render = true;
            } else {
                uint8_t idx = (uint8_t)(g_app.active_game - 1U);
                if (idx < MENU_ITEM_COUNT) {
                    k_screens[idx]->on_input(msg);
                    need_render = true;
                }
            }

            refresh_idle_timer();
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
                if (need_render) {
                    publish_current_frame();
                }
                continue;
            }

            if (te->type == TIMER_EVT_IDLE_TIMEOUT) {
                if (!is_idle_sleep_eligible()) {
                    continue;
                }
                if (!s_deep_sleep_armed) {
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
                    s_deep_sleep_armed = true;
                    app_timer_start_oneshot(s_idle_timer, sleep_ms, g_app.active_game);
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
                                             s_paused_timers.wave_period_ticks * portTICK_PERIOD_MS,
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

        if (!s_banner_active && s_fx_mode == FX_NONE && !s_resume_prompt_active &&
            !meta_has_pending_name_entry() && !g_app.paused && is_idle_sleep_eligible()) {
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

/* --------------------------------------------------------------------------
 * LCD_task: Owns I2C Bus & HD44780 Exclusively + Error Recovery
 * -------------------------------------------------------------------------- */
static esp_err_t lcd_probe_and_init(CLCD_I2C_Name *lcd, i2c_master_bus_handle_t i2c_bus)
{
    uint8_t lcd_addr = (uint8_t)CONFIG_GAME_LCD_I2C_ADDR;
    if (i2c_master_probe(i2c_bus, lcd_addr, 100) != ESP_OK) {
        uint8_t alt_addr = (lcd_addr == 0x27) ? 0x3F : 0x27;
        if (i2c_master_probe(i2c_bus, alt_addr, 100) == ESP_OK) {
            ESP_LOGI(TAG, "Auto-detected LCD at 0x%02X", alt_addr);
            lcd_addr = alt_addr;
        }
    }
    return CLCD_I2C_Init(lcd, i2c_bus, lcd_addr, LCD_COLS, LCD_ROWS);
}

static esp_err_t lcd_write_line_diff(CLCD_I2C_Name *lcd, uint8_t row,
                                     const uint8_t buf[LCD_COLS],
                                     uint8_t prev[LCD_COLS], bool force_all)
{
    uint8_t col = 0U;
    while (col < LCD_COLS) {
        if (!force_all && buf[col] == prev[col]) {
            col++;
            continue;
        }
        esp_err_t err = CLCD_I2C_SetCursor(lcd, col, row);
        if (err != ESP_OK) {
            return err;
        }
        while (col < LCD_COLS && (force_all || buf[col] != prev[col])) {
            err = CLCD_I2C_WriteChar(lcd, (char)buf[col]);
            if (err != ESP_OK) {
                return err;
            }
            prev[col] = buf[col];
            col++;
        }
    }
    return ESP_OK;
}

static void LCD_task(void *pvParameters)
{
    (void)pvParameters;

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = CONFIG_GAME_I2C_SDA_GPIO,
        .scl_io_num = CONFIG_GAME_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t i2c_bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus));

    CLCD_I2C_Name lcd;
    memset(&lcd, 0, sizeof(lcd));

    game_symbol_pack_t loaded_pack = (game_symbol_pack_t)0xFF;
    uint8_t loaded_skin = 0xFFU;
    bool cur_backlight = true;
    bool cur_display = true;
    bool dyn_valid = false;
    uint8_t prev_dyn_slot = 0xFFU;
    uint8_t prev_dyn_bitmap[8] = {0};

    uint8_t prev_row0[LCD_COLS];
    uint8_t prev_row1[LCD_COLS];
    memset(prev_row0, 0, sizeof(prev_row0));
    memset(prev_row1, 0, sizeof(prev_row1));

    bool force_full_redraw = true;
    uint8_t err_streak = 0U;
    TickType_t last_recovery_tick = 0U;

    if (lcd_probe_and_init(&lcd, i2c_bus) == ESP_OK) {
        if (game_symbols_load_pack(&lcd, SYM_PACK_MENU, 0U) == ESP_OK) {
            loaded_pack = SYM_PACK_MENU;
            loaded_skin = 0U;
        }
    } else {
        ESP_LOGW(TAG, "Initial LCD probe failed; will retry on frame updates");
    }

    lcd_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    bool have_frame = false;
    for (;;) {
        TickType_t wait_ticks = (err_streak > 0U || !lcd.initialized)
                                    ? pdMS_TO_TICKS(500)
                                    : portMAX_DELAY;
        if (xQueueReceive(s_frame_queue, &frame, wait_ticks) == pdPASS) {
            have_frame = true;
        } else if (!have_frame) {
            continue;
        }

        if (!lcd.initialized || err_streak >= 3U) {
            TickType_t now = xTaskGetTickCount();
            if (last_recovery_tick == 0U ||
                (now - last_recovery_tick) >= pdMS_TO_TICKS(2000)) {
                last_recovery_tick = now;
                if (err_streak >= 3U) {
                    ESP_LOGW(TAG, "Resetting I2C bus for LCD recovery");
                    (void)i2c_master_bus_reset(i2c_bus);
                }
                if (lcd_probe_and_init(&lcd, i2c_bus) == ESP_OK) {
                    err_streak = 0U;
                    loaded_pack = (game_symbol_pack_t)0xFF;
                    loaded_skin = 0xFFU;
                    dyn_valid = false;
                    cur_backlight = true;
                    cur_display = true;
                    force_full_redraw = true;
                }
            }
        }

        if (!lcd.initialized) {
            if (frame.prepare_deep_sleep) {
                (void)xSemaphoreGive(s_lcd_sleep_ack_sem);
            }
            continue;
        }

        esp_err_t err = ESP_OK;

        if (frame.backlight_on != cur_backlight) {
            err = CLCD_I2C_Backlight(&lcd, frame.backlight_on);
            if (err == ESP_OK) {
                cur_backlight = frame.backlight_on;
            }
        }

        if (err == ESP_OK && frame.display_on != cur_display) {
            err = CLCD_I2C_Display(&lcd, frame.display_on);
            if (err == ESP_OK) {
                cur_display = frame.display_on;
            }
        }

        if (frame.prepare_deep_sleep) {
            (void)xSemaphoreGive(s_lcd_sleep_ack_sem);
            continue;
        }

        if (err == ESP_OK && (frame.pack != loaded_pack || frame.skin_id != loaded_skin)) {
            err = game_symbols_load_pack(&lcd, frame.pack, frame.skin_id);
            if (err == ESP_OK) {
                loaded_pack = frame.pack;
                loaded_skin = frame.skin_id;
                dyn_valid = false;
                force_full_redraw = true;
            }
        }

        if (err == ESP_OK && frame.dyn.has_dyn_glyph) {
            if (!dyn_valid || prev_dyn_slot != frame.dyn.dyn_slot ||
                memcmp(prev_dyn_bitmap, frame.dyn.dyn_bitmap, 8U) != 0) {
                err = CLCD_I2C_CreateChar(&lcd, frame.dyn.dyn_slot, frame.dyn.dyn_bitmap);
                if (err == ESP_OK) {
                    dyn_valid = true;
                    prev_dyn_slot = frame.dyn.dyn_slot;
                    memcpy(prev_dyn_bitmap, frame.dyn.dyn_bitmap, 8U);
                }
            }
        } else {
            dyn_valid = false;
        }

        if (err == ESP_OK) {
            err = lcd_write_line_diff(&lcd, 0U, frame.row[0], prev_row0, force_full_redraw);
        }
        if (err == ESP_OK) {
            err = lcd_write_line_diff(&lcd, 1U, frame.row[1], prev_row1, force_full_redraw);
        }

        if (err == ESP_OK) {
            force_full_redraw = false;
            err_streak = 0U;
        } else {
            force_full_redraw = true;
            if (err_streak < 255U) {
                err_streak++;
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * Hardware Init & app_main
 * -------------------------------------------------------------------------- */
static void buttons_gpio_init(void)
{
    const uint64_t pin_mask = (1ULL << CONFIG_GAME_BTN_0_GPIO) |
                              (1ULL << CONFIG_GAME_BTN_1_GPIO) |
                              (1ULL << CONFIG_GAME_BTN_2_GPIO);

    gpio_config_t io_conf = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_LOW_LEVEL,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    for (int i = 0; i < 3; i++) {
        ESP_ERROR_CHECK(gpio_isr_handler_add(k_btn_gpios[i], button_isr_handler, NULL));
    }

#if CONFIG_GAME_ENABLE_POWER_SAVE
    for (int i = 0; i < 3; i++) {
        ESP_ERROR_CHECK(gpio_wakeup_enable(k_btn_gpios[i], GPIO_INTR_LOW_LEVEL));
    }
    ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());
#endif

    ESP_LOGI(TAG, "Buttons ready: BTN0=GPIO%d, BTN1=GPIO%d, BTN2=GPIO%d",
             CONFIG_GAME_BTN_0_GPIO, CONFIG_GAME_BTN_1_GPIO, CONFIG_GAME_BTN_2_GPIO);
}

static void power_management_init(void)
{
#if CONFIG_GAME_ENABLE_POWER_SAVE && CONFIG_PM_ENABLE
    esp_pm_config_t pm = {
        .max_freq_mhz = 80,
        .min_freq_mhz = 10,
        .light_sleep_enable = true,
    };
    ESP_ERROR_CHECK(esp_pm_configure(&pm));
    ESP_LOGI(TAG, "Power management enabled (80/10 MHz DFS + light sleep)");
#else
    ESP_LOGI(TAG, "Power management disabled via Kconfig");
#endif
}

void app_main(void)
{
#if CONFIG_GAME_ENABLE_POWER_SAVE
    if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
        for (int i = 0; i < 3; i++) {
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

    ESP_LOGI(TAG, "Booting ESP32-C3 Game Console (Single-Owner RTOS + Power Save)...");

    save_nvs_load();
    power_management_init();

    s_app_evt_queue = xQueueCreateStatic(24U, sizeof(app_evt_t),
                                         s_evt_queue_storage, &s_evt_queue_ctrl);
    configASSERT(s_app_evt_queue != NULL);

    s_frame_queue = xQueueCreateStatic(1U, sizeof(lcd_frame_t),
                                       s_frame_queue_storage, &s_frame_queue_ctrl);
    configASSERT(s_frame_queue != NULL);

    s_storage_queue = xQueueCreateStatic(1U, sizeof(console_save_t),
                                         s_storage_queue_storage, &s_storage_queue_ctrl);
    configASSERT(s_storage_queue != NULL);

    s_storage_flush_req_sem = xSemaphoreCreateBinaryStatic(&s_storage_flush_req_ctrl);
    s_storage_flush_done_sem = xSemaphoreCreateBinaryStatic(&s_storage_flush_done_ctrl);
    s_lcd_sleep_ack_sem = xSemaphoreCreateBinaryStatic(&s_lcd_sleep_ack_ctrl);
    configASSERT(s_storage_flush_req_sem != NULL);
    configASSERT(s_storage_flush_done_sem != NULL);
    configASSERT(s_lcd_sleep_ack_sem != NULL);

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
    s_idle_timer = xTimerCreateStatic(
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
    configASSERT(s_idle_timer != NULL);
    configASSERT(g_fx_timer != NULL);

    s_lcd_task_handle = xTaskCreateStatic(
        LCD_task, "LCD_task",
        sizeof(s_lcd_task_stack) / sizeof(s_lcd_task_stack[0]),
        NULL, 3, s_lcd_task_stack, &s_lcd_task_tcb);
    configASSERT(s_lcd_task_handle != NULL);

    s_button_task_handle = xTaskCreateStatic(
        button_task, "button_task",
        sizeof(s_button_task_stack) / sizeof(s_button_task_stack[0]),
        NULL, 5, s_button_task_stack, &s_button_task_tcb);
    configASSERT(s_button_task_handle != NULL);

    s_storage_task_handle = xTaskCreateStatic(
        storage_task, "storage_task",
        sizeof(s_storage_task_stack) / sizeof(s_storage_task_stack[0]),
        NULL, 2, s_storage_task_stack, &s_storage_task_tcb);
    configASSERT(s_storage_task_handle != NULL);

    app_sound_init();
    buttons_gpio_init();

    s_game_task_handle = xTaskCreateStatic(
        GAME_task, "GAME_task",
        sizeof(s_game_task_stack) / sizeof(s_game_task_stack[0]),
        NULL, 4, s_game_task_stack, &s_game_task_tcb);
    configASSERT(s_game_task_handle != NULL);

    ESP_LOGI(TAG, "Console ready.");
}
