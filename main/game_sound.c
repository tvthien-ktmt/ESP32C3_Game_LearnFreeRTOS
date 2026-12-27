#include <stdatomic.h>
#include <stdbool.h>

#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "app_core.h"

static const char *TAG = "GAME_SOUND";

#define BUZZER_LEDC_MODE    LEDC_LOW_SPEED_MODE
#define BUZZER_LEDC_TIMER   LEDC_TIMER_0
#define BUZZER_LEDC_CHANNEL LEDC_CHANNEL_0
#define BUZZER_LEDC_RES     LEDC_TIMER_10_BIT
#define BUZZER_DUTY_ON      512U
#define BUZZER_DUTY_BGM     128U

typedef struct {
    uint16_t freq_hz;
    uint16_t dur_ms;
} tone_note_t;

static StaticQueue_t s_sfx_queue_ctrl;
static uint8_t s_sfx_queue_storage[sizeof(sfx_id_t)];
static QueueHandle_t s_sfx_queue = NULL;

static StaticTask_t s_sound_task_tcb;
static StackType_t s_sound_task_stack[2560];
static TaskHandle_t s_sound_task_handle = NULL;

static bool s_buzzer_ready = false;
static atomic_bool s_sound_muted = false;
static atomic_bool s_bgm_enabled = false;
static atomic_bool s_in_menu = true;
static atomic_uint s_bgm_track = 0U;
static atomic_uint s_sfx_style = 0U;
static atomic_uint s_playing_prio = 0U;

#if CONFIG_PM_ENABLE
static esp_pm_lock_handle_t s_pm_lock = NULL;
static bool s_lock_held = false;
#endif

static uint8_t sfx_priority(sfx_id_t sfx)
{
    switch (sfx) {
    case SFX_GAME_OVER:
    case SFX_ACHIEVEMENT:
        return 3U;
    case SFX_WIN:
    case SFX_LEVEL_UP:
    case SFX_GAME_START:
        return 2U;
    case SFX_COIN:
    case SFX_HIT:
    case SFX_JUMP:
    case SFX_SHOOT:
        return 1U;
    case SFX_CLICK:
    case SFX_NONE:
    default:
        return 0U;
    }
}

static void buzzer_set_tone(uint16_t freq_hz, uint32_t duty)
{
    if (!s_buzzer_ready) {
        return;
    }
    if (freq_hz > 0U && duty > 0U) {
#if CONFIG_PM_ENABLE
        if (s_pm_lock != NULL && !s_lock_held) {
            if (esp_pm_lock_acquire(s_pm_lock) == ESP_OK) {
                s_lock_held = true;
            }
        }
#endif
        (void)ledc_set_freq(BUZZER_LEDC_MODE, BUZZER_LEDC_TIMER, freq_hz);
        (void)ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, duty);
        (void)ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
    } else {
        (void)ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, 0U);
        (void)ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
#if CONFIG_PM_ENABLE
        if (s_pm_lock != NULL && s_lock_held) {
            (void)esp_pm_lock_release(s_pm_lock);
            s_lock_held = false;
        }
#endif
    }
}

/* Returns true if interrupted by a new SFX in the queue (returned in *next_sfx) */
static bool play_tone_interruptible(uint16_t freq_hz, uint16_t dur_ms, uint32_t duty,
                                    sfx_id_t *next_sfx)
{
    if (!s_buzzer_ready || dur_ms == 0U) {
        return false;
    }
    buzzer_set_tone(freq_hz, duty);
    bool interrupted = (xQueueReceive(s_sfx_queue, next_sfx, pdMS_TO_TICKS(dur_ms)) == pdPASS);
    buzzer_set_tone(0U, 0U);
    return interrupted;
}

static bool play_sequence(const tone_note_t *notes, size_t count, uint32_t duty, sfx_id_t *next_sfx)
{
    uint32_t style = atomic_load(&s_sfx_style);
    for (size_t i = 0; i < count; i++) {
        if (atomic_load(&s_sound_muted)) {
            buzzer_set_tone(0U, 0U);
            return false;
        }
        uint16_t freq = notes[i].freq_hz;
        uint16_t dur = notes[i].dur_ms;
        if (style == 1U && freq > 0U) {
            freq = (uint16_t)((freq * 5U) / 4U); /* Brighter arcade pack */
            dur = (dur > 25U) ? (uint16_t)((dur * 4U) / 5U) : dur;
        }
        if (play_tone_interruptible(freq, dur, duty, next_sfx)) {
            return true;
        }
    }
    return false;
}

static void sound_task(void *pvParameters)
{
    (void)pvParameters;
    sfx_id_t sfx = SFX_NONE;
    size_t bgm_idx = 0U;

    static const tone_note_t k_click[]       = {{1200, 18}};
    static const tone_note_t k_jump[]        = {{520, 35}, {880, 45}};
    static const tone_note_t k_shoot[]       = {{1500, 20}, {900, 25}};
    static const tone_note_t k_coin[]        = {{988, 45}, {1319, 85}};
    static const tone_note_t k_hit[]         = {{784, 30}, {1047, 45}};
    static const tone_note_t k_level_up[]    = {{523, 55}, {659, 55}, {784, 55}, {1047, 110}};
    static const tone_note_t k_win[]         = {{659, 60}, {784, 60}, {988, 60}, {1319, 140}};
    static const tone_note_t k_game_over[]   = {{494, 90}, {440, 90}, {392, 90}, {294, 220}};
    static const tone_note_t k_game_start[]  = {{523, 45}, {659, 45}, {784, 70}};
    static const tone_note_t k_achievement[] = {{659, 60}, {988, 60}, {1175, 60}, {1568, 160}};

    static const tone_note_t k_menu_bgm_0[] = {
        {523, 140}, {0, 40}, {659, 140}, {0, 40}, {784, 140}, {0, 40}, {659, 140}, {0, 180},
        {587, 140}, {0, 40}, {698, 140}, {0, 40}, {880, 140}, {0, 40}, {784, 180}, {0, 280},
    };
    static const tone_note_t k_menu_bgm_1[] = {
        {659, 110}, {0, 30}, {784, 110}, {0, 30}, {988, 110}, {0, 30}, {1047, 140}, {0, 90},
        {988, 110}, {0, 30}, {784, 110}, {0, 30}, {659, 140}, {0, 180},
    };
    static const tone_note_t k_menu_bgm_2[] = {
        {392, 220}, {0, 60}, {440, 220}, {0, 60}, {523, 220}, {0, 60}, {494, 260}, {0, 300},
    };

    for (;;) {
        bool has_sfx = false;
        if (atomic_load(&s_bgm_enabled) && atomic_load(&s_in_menu) && !atomic_load(&s_sound_muted)) {
            uint32_t track = atomic_load(&s_bgm_track) % 3U;
            const tone_note_t *bgm = k_menu_bgm_0;
            size_t bgm_len = sizeof(k_menu_bgm_0) / sizeof(k_menu_bgm_0[0]);
            if (track == 1U) {
                bgm = k_menu_bgm_1;
                bgm_len = sizeof(k_menu_bgm_1) / sizeof(k_menu_bgm_1[0]);
            } else if (track == 2U) {
                bgm = k_menu_bgm_2;
                bgm_len = sizeof(k_menu_bgm_2) / sizeof(k_menu_bgm_2[0]);
            }
            if (bgm_idx >= bgm_len) {
                bgm_idx = 0U;
            }
            const tone_note_t *n = &bgm[bgm_idx];
            bgm_idx = (bgm_idx + 1U) % bgm_len;
            has_sfx = play_tone_interruptible(n->freq_hz, n->dur_ms, BUZZER_DUTY_BGM, &sfx);
        } else {
            bgm_idx = 0U;
            has_sfx = (xQueueReceive(s_sfx_queue, &sfx, portMAX_DELAY) == pdPASS);
        }

        while (has_sfx) {
            has_sfx = false;
            if (sfx == SFX_NONE || atomic_load(&s_sound_muted)) {
                sfx = SFX_NONE;
                break;
            }
            sfx_id_t next_sfx = SFX_NONE;
            atomic_store(&s_playing_prio, sfx_priority(sfx));
            switch (sfx) {
            case SFX_CLICK:
                has_sfx = play_sequence(k_click, sizeof(k_click) / sizeof(k_click[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_JUMP:
                has_sfx = play_sequence(k_jump, sizeof(k_jump) / sizeof(k_jump[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_SHOOT:
                has_sfx = play_sequence(k_shoot, sizeof(k_shoot) / sizeof(k_shoot[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_COIN:
                has_sfx = play_sequence(k_coin, sizeof(k_coin) / sizeof(k_coin[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_HIT:
                has_sfx = play_sequence(k_hit, sizeof(k_hit) / sizeof(k_hit[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_LEVEL_UP:
                has_sfx = play_sequence(k_level_up, sizeof(k_level_up) / sizeof(k_level_up[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_WIN:
                has_sfx = play_sequence(k_win, sizeof(k_win) / sizeof(k_win[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_GAME_OVER:
                has_sfx = play_sequence(k_game_over, sizeof(k_game_over) / sizeof(k_game_over[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_GAME_START:
                has_sfx = play_sequence(k_game_start, sizeof(k_game_start) / sizeof(k_game_start[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_ACHIEVEMENT:
                has_sfx = play_sequence(k_achievement, sizeof(k_achievement) / sizeof(k_achievement[0]),
                                        BUZZER_DUTY_ON, &next_sfx);
                break;
            case SFX_NONE:
            default:
                break;
            }
            sfx = next_sfx;
        }
        atomic_store(&s_playing_prio, 0U);
    }
}

void app_sound_init(void)
{
#if CONFIG_GAME_BUZZER_GPIO >= 0
    ledc_timer_config_t timer_cfg = {
        .speed_mode = BUZZER_LEDC_MODE,
        .duty_resolution = BUZZER_LEDC_RES,
        .timer_num = BUZZER_LEDC_TIMER,
        .freq_hz = 1000,
        .clk_cfg = LEDC_USE_XTAL_CLK,
    };
    if (ledc_timer_config(&timer_cfg) != ESP_OK) {
        ESP_LOGW(TAG, "LEDC timer init failed, buzzer disabled");
        return;
    }

    ledc_channel_config_t ch_cfg = {
        .gpio_num = CONFIG_GAME_BUZZER_GPIO,
        .speed_mode = BUZZER_LEDC_MODE,
        .channel = BUZZER_LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = BUZZER_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    if (ledc_channel_config(&ch_cfg) != ESP_OK) {
        ESP_LOGW(TAG, "LEDC channel init failed, buzzer disabled");
        return;
    }

#if CONFIG_PM_ENABLE
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "buzzer", &s_pm_lock));
#endif

    s_sfx_queue = xQueueCreateStatic(1U, sizeof(sfx_id_t),
                                     s_sfx_queue_storage, &s_sfx_queue_ctrl);
    configASSERT(s_sfx_queue != NULL);

    s_sound_task_handle = xTaskCreateStatic(
        sound_task, "sound_task",
        sizeof(s_sound_task_stack) / sizeof(s_sound_task_stack[0]),
        NULL, 2, s_sound_task_stack, &s_sound_task_tcb);
    configASSERT(s_sound_task_handle != NULL);

    s_buzzer_ready = true;
    ESP_LOGI(TAG, "Passive buzzer ready on GPIO%d", CONFIG_GAME_BUZZER_GPIO);
#else
    ESP_LOGI(TAG, "Passive buzzer disabled (CONFIG_GAME_BUZZER_GPIO=-1)");
#endif
}

void app_sound_set_muted(bool muted)
{
    atomic_store(&s_sound_muted, muted);
    if (s_sfx_queue != NULL) {
        if (muted) {
            xQueueReset(s_sfx_queue);
        }
        sfx_id_t wake = SFX_NONE;
        (void)xQueueSend(s_sfx_queue, &wake, 0);
    }
}

void app_sound_set_menu_bgm(bool enabled, bool in_menu)
{
    atomic_store(&s_bgm_enabled, enabled);
    atomic_store(&s_in_menu, in_menu);
    if (s_sfx_queue != NULL) {
        sfx_id_t wake = SFX_NONE;
        (void)xQueueSend(s_sfx_queue, &wake, 0);
    }
}

void app_sound_set_bgm_track(uint8_t track)
{
    atomic_store(&s_bgm_track, track % 3U);
}

void app_sound_set_sfx_style(uint8_t style)
{
    atomic_store(&s_sfx_style, style % 2U);
}

void app_play_sfx(sfx_id_t sfx)
{
    if (!s_buzzer_ready || s_sfx_queue == NULL || sfx == SFX_NONE ||
        atomic_load(&s_sound_muted)) {
        return;
    }

    uint8_t prio = sfx_priority(sfx);
    if (prio < atomic_load(&s_playing_prio)) {
        return;
    }

    sfx_id_t queued = SFX_NONE;
    if (xQueuePeek(s_sfx_queue, &queued, 0) == pdPASS && queued != SFX_NONE) {
        if (sfx_priority(queued) > prio) {
            return;
        }
    }
    (void)xQueueOverwrite(s_sfx_queue, &sfx);
}
