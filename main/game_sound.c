#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "game_manager.h"

static const char *TAG = "GAME_SOUND";

#define BUZZER_LEDC_MODE      LEDC_LOW_SPEED_MODE
#define BUZZER_LEDC_TIMER     LEDC_TIMER_0
#define BUZZER_LEDC_CHANNEL   LEDC_CHANNEL_0
#define BUZZER_LEDC_RES       LEDC_TIMER_10_BIT
#define BUZZER_DUTY_ON        512U

typedef struct {
    uint16_t freq_hz;
    uint16_t dur_ms;
} tone_note_t;

static QueueHandle_t s_sfx_queue = NULL;
static TaskHandle_t s_sound_task_handle = NULL;
static bool s_buzzer_ready = false;

static void play_tone(uint16_t freq_hz, uint16_t dur_ms)
{
    if (!s_buzzer_ready || dur_ms == 0U) {
        return;
    }
    if (freq_hz > 0U) {
        (void)ledc_set_freq(BUZZER_LEDC_MODE, BUZZER_LEDC_TIMER, freq_hz);
        (void)ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, BUZZER_DUTY_ON);
        (void)ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
    } else {
        (void)ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, 0U);
        (void)ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
    }
    vTaskDelay(pdMS_TO_TICKS(dur_ms));
    (void)ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, 0U);
    (void)ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
}

static void play_sequence(const tone_note_t *notes, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        play_tone(notes[i].freq_hz, notes[i].dur_ms);
    }
}

static void sound_task(void *pvParameters)
{
    (void)pvParameters;
    sfx_id_t sfx = SFX_NONE;

    static const tone_note_t k_click[]     = {{1200, 18}};
    static const tone_note_t k_jump[]      = {{520, 35}, {880, 45}};
    static const tone_note_t k_shoot[]     = {{1500, 20}, {900, 25}};
    static const tone_note_t k_coin[]      = {{988, 45}, {1319, 85}};
    static const tone_note_t k_hit[]       = {{784, 30}, {1047, 45}};
    static const tone_note_t k_level_up[]  = {{523, 55}, {659, 55}, {784, 55}, {1047, 110}};
    static const tone_note_t k_win[]       = {{659, 60}, {784, 60}, {988, 60}, {1319, 140}};
    static const tone_note_t k_game_over[] = {{494, 90}, {440, 90}, {392, 90}, {294, 220}};

    for (;;) {
        if (xQueueReceive(s_sfx_queue, &sfx, portMAX_DELAY) != pdPASS) {
            continue;
        }
        switch (sfx) {
        case SFX_CLICK:
            play_sequence(k_click, sizeof(k_click) / sizeof(k_click[0]));
            break;
        case SFX_JUMP:
            play_sequence(k_jump, sizeof(k_jump) / sizeof(k_jump[0]));
            break;
        case SFX_SHOOT:
            play_sequence(k_shoot, sizeof(k_shoot) / sizeof(k_shoot[0]));
            break;
        case SFX_COIN:
            play_sequence(k_coin, sizeof(k_coin) / sizeof(k_coin[0]));
            break;
        case SFX_HIT:
            play_sequence(k_hit, sizeof(k_hit) / sizeof(k_hit[0]));
            break;
        case SFX_LEVEL_UP:
            play_sequence(k_level_up, sizeof(k_level_up) / sizeof(k_level_up[0]));
            break;
        case SFX_WIN:
            play_sequence(k_win, sizeof(k_win) / sizeof(k_win[0]));
            break;
        case SFX_GAME_OVER:
            play_sequence(k_game_over, sizeof(k_game_over) / sizeof(k_game_over[0]));
            break;
        default:
            break;
        }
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
        .clk_cfg = LEDC_AUTO_CLK,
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

    s_sfx_queue = xQueueCreate(8, sizeof(sfx_id_t));
    configASSERT(s_sfx_queue != NULL);

    BaseType_t ok = xTaskCreate(sound_task, "sound_task", 2560, NULL, 2,
                                &s_sound_task_handle);
    configASSERT(ok == pdPASS);

    s_buzzer_ready = true;
    ESP_LOGI(TAG, "Passive buzzer ready on GPIO%d", CONFIG_GAME_BUZZER_GPIO);
#else
    ESP_LOGI(TAG, "Passive buzzer disabled (CONFIG_GAME_BUZZER_GPIO=-1)");
#endif
}

void app_play_sfx(sfx_id_t sfx)
{
    if (!s_buzzer_ready || s_sfx_queue == NULL || sfx == SFX_NONE) {
        return;
    }
    if (xQueueSend(s_sfx_queue, &sfx, 0) != pdPASS) {
        /* Drop non-critical SFX when audio queue is full */
    }
}
