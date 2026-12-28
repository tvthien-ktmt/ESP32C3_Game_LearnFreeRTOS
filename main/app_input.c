#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "app_internal.h"

static const char *TAG = "APP_INPUT";

const gpio_num_t k_btn_gpios[BTN_COUNT] = {
    CONFIG_GAME_BTN_0_GPIO,
    CONFIG_GAME_BTN_1_GPIO,
    CONFIG_GAME_BTN_2_GPIO,
};

static StaticTask_t s_button_task_tcb;
static StackType_t s_button_task_stack[2560];
static TaskHandle_t s_button_task_handle = NULL;

bool app_post_user_input(const user_input_msg_t *msg, TickType_t wait_ticks)
{
    if (msg == NULL || g_app_evt_queue == NULL) {
        return false;
    }
    app_evt_t evt = {
        .type = APP_EVT_USER_INPUT,
        .payload.user = *msg,
    };
    return (xQueueSend(g_app_evt_queue, &evt, wait_ticks) == pdPASS);
}

static void IRAM_ATTR button_isr_handler(void *arg)
{
    (void)arg;
    BaseType_t hp = pdFALSE;
    for (int i = 0; i < (int)BTN_COUNT; i++) {
        gpio_intr_disable(k_btn_gpios[i]);
    }
    if (s_button_task_handle != NULL) {
        vTaskNotifyGiveFromISR(s_button_task_handle, &hp);
    }
    portYIELD_FROM_ISR(hp);
}

static void post_button_action(btn_action_t action, TickType_t ts)
{
    user_input_msg_t m = {
        .action = action,
        .timestamp_ticks = ts,
    };
    if (!app_post_user_input(&m, pdMS_TO_TICKS(APP_QUEUE_SEND_MS))) {
        ESP_LOGW(TAG, "Event queue full, dropped action %u", (unsigned)action);
    }
}

static void button_task(void *pvParameters)
{
    (void)pvParameters;
    uint8_t cnt[BTN_COUNT] = {0};
    uint8_t stable = 0U;
    uint32_t combo_ms = 0U;
    bool pending[2] = {false, false};
    uint32_t pend_ms[2] = {0U, 0U};
    TickType_t pend_ts[2] = {0U, 0U};
    bool pause_sent = false;
    bool exit_sent = false;

    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        do {
            TickType_t now = xTaskGetTickCount();
            for (int i = 0; i < (int)BTN_COUNT; i++) {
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
                            pend_ts[i] = now;
                        } else {
                            post_button_action(BTN_ACT_2, now);
                        }
                    }
                }
            }

            if ((stable & 0x03U) == 0x03U) {
                pending[0] = false;
                pending[1] = false;
                if (!pause_sent) {
                    post_button_action(BTN_ACT_PAUSE, now);
                    pause_sent = true;
                }
                combo_ms += SCAN_MS;
                if (combo_ms >= MENU_EXIT_HOLD_MS && !exit_sent) {
                    post_button_action(BTN_ACT_EXIT_MENU, now);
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
                        post_button_action((btn_action_t)i, pend_ts[i]);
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

        for (int i = 0; i < (int)BTN_COUNT; i++) {
            gpio_intr_enable(k_btn_gpios[i]);
        }
    }
}

bool any_button_pressed(void)
{
    for (int i = 0; i < (int)BTN_COUNT; i++) {
        if (gpio_get_level(k_btn_gpios[i]) == 0) {
            return true;
        }
    }
    return false;
}

void app_input_start_task(void)
{
    s_button_task_handle = xTaskCreateStatic(
        button_task, "button_task",
        sizeof(s_button_task_stack) / sizeof(s_button_task_stack[0]),
        NULL, 5, s_button_task_stack, &s_button_task_tcb);
    configASSERT(s_button_task_handle != NULL);
}

void buttons_gpio_init(void)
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
    for (int i = 0; i < (int)BTN_COUNT; i++) {
        ESP_ERROR_CHECK(gpio_isr_handler_add(k_btn_gpios[i], button_isr_handler, NULL));
    }

#if CONFIG_GAME_ENABLE_POWER_SAVE
    for (int i = 0; i < (int)BTN_COUNT; i++) {
        ESP_ERROR_CHECK(gpio_wakeup_enable(k_btn_gpios[i], GPIO_INTR_LOW_LEVEL));
    }
    ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());
#endif

    ESP_LOGI(TAG, "Buttons ready: BTN0=GPIO%d, BTN1=GPIO%d, BTN2=GPIO%d",
             CONFIG_GAME_BTN_0_GPIO, CONFIG_GAME_BTN_1_GPIO, CONFIG_GAME_BTN_2_GPIO);
}
