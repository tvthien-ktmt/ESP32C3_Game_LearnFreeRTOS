#include <string.h>

#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_task_wdt.h"
#include "app_internal.h"

static const char *TAG = "APP_POWER";

RTC_DATA_ATTR rtc_resume_t g_rtc_resume;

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

bool rtc_resume_is_valid(void)
{
    if (g_rtc_resume.magic != RTC_RESUME_MAGIC ||
        g_rtc_resume.version != RTC_RESUME_VERSION) {
        return false;
    }
    if (g_rtc_resume.active_game < GAME_MODE_RPS ||
        g_rtc_resume.active_game > GAME_MODE_SLOTS) {
        return false;
    }
    uint32_t saved_crc = g_rtc_resume.checksum;
    g_rtc_resume.checksum = 0U;
    uint32_t calc = fnv1a_32(&g_rtc_resume, sizeof(g_rtc_resume));
    g_rtc_resume.checksum = saved_crc;
    return (calc == saved_crc);
}

void rtc_resume_save(void)
{
    memset(&g_rtc_resume, 0, sizeof(g_rtc_resume));
    g_rtc_resume.magic = RTC_RESUME_MAGIC;
    g_rtc_resume.version = RTC_RESUME_VERSION;
    g_rtc_resume.active_game = g_app.active_game;
    g_rtc_resume.run_started = g_run_started;
    g_rtc_resume.timers = g_paused_timers;
    memcpy(g_rtc_resume.game_bytes, &g_app.game, sizeof(g_app.game));
    g_rtc_resume.checksum = 0U;
    g_rtc_resume.checksum = fnv1a_32(&g_rtc_resume, sizeof(g_rtc_resume));
}

void rtc_resume_clear(void)
{
    g_rtc_resume.magic = 0U;
    g_rtc_resume.checksum = 0U;
}

bool is_idle_sleep_eligible(void)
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

void refresh_idle_timer(void)
{
    g_deep_sleep_armed = false;
    if (is_idle_sleep_eligible()) {
        app_timer_start_oneshot(g_idle_timer, IDLE_BACKLIGHT_MS, g_app.active_game);
    } else {
        app_timer_stop_checked(g_idle_timer);
    }
}

void enter_deep_sleep_now(void)
{
    ESP_LOGI(TAG, "Entering deep sleep after idle...");
    app_flush_save_if_dirty();
    storage_flush_sync();

    if (g_resume_prompt_active) {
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
    (void)xSemaphoreTake(g_lcd_sleep_ack_sem, 0);
    (void)xQueueOverwrite(g_frame_queue, &off_frame);
    (void)xSemaphoreTake(g_lcd_sleep_ack_sem, pdMS_TO_TICKS(500));

    for (int n = 0; n < 200 && any_button_pressed(); n++) {
        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    (void)esp_task_wdt_delete(NULL);

    uint64_t wake_mask = 0U;
    for (int i = 0; i < (int)BTN_COUNT; i++) {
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

void power_management_init(void)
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
