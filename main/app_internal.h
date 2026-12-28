#ifndef APP_INTERNAL_H
#define APP_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"

#include "app_state.h"

#define SCAN_MS                   5U
#define STABLE_COUNT              4U
#define COMBO_WINDOW_MS           50U
#define MENU_EXIT_HOLD_MS         1000U
#define IDLE_BACKLIGHT_MS         30000U
#define IDLE_DEEP_SLEEP_MS        270000U
#define IDLE_PAUSED_SLEEP_MS      870000U
#define DEEPSLEEP_WAKE_LOCKOUT_MS 500U
#define END_LOCKOUT_MS            800U
#define GAME_WDT_POLL_MS          3000U
#define BOOT_LOGO_MS              2000U
#define FX_FRAME_MS               125U
#define FX_TOTAL_STEPS            4U
#define RTC_RESUME_MAGIC          0xC3A55AA3UL
#define RTC_RESUME_VERSION        3U
#define BTN_COUNT                 3U

typedef enum {
    UI_GAME = 0,
    UI_FX,
    UI_RESUME,
    UI_BANNER,
    UI_NAME,
    UI_PAUSE
} ui_state_t;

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

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t checksum;
    game_mode_t active_game;
    bool run_started;
    paused_timers_t timers;
    uint8_t game_bytes[sizeof(((app_state_t *)0)->game)];
} rtc_resume_t;

extern const gpio_num_t k_btn_gpios[BTN_COUNT];

extern QueueHandle_t g_app_evt_queue;
extern QueueHandle_t g_frame_queue;
extern SemaphoreHandle_t g_lcd_sleep_ack_sem;
extern TimerHandle_t g_idle_timer;

extern paused_timers_t g_paused_timers;
extern bool g_run_started;
extern bool g_deep_sleep_armed;
extern bool g_resume_prompt_active;
extern rtc_resume_t g_rtc_resume;

/* app_storage.c */
void app_storage_init_handles(void);
void app_storage_start_task(void);
void init_default_save(console_save_t *save);
void save_nvs_load(void);
void storage_flush_sync(void);

/* app_input.c */
void app_input_start_task(void);
void buttons_gpio_init(void);
bool any_button_pressed(void);

/* app_power.c */
void power_management_init(void);
bool is_idle_sleep_eligible(void);
void refresh_idle_timer(void);
void enter_deep_sleep_now(void);
bool rtc_resume_is_valid(void);
void rtc_resume_save(void);
void rtc_resume_clear(void);

/* app_lcd.c */
void app_lcd_init_handles(void);
void app_lcd_start_task(void);

#endif // APP_INTERNAL_H
