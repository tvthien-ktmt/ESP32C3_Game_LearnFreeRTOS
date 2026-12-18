#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"

#include "CLCD_I2C.h"
#include "game_manager.h"
#include "game_symbols.h"

static const char *TAG = "GAME_CONSOLE";

#define BTN_DEBOUNCE_MS      160U
#define MENU_EXIT_HOLD_MS    1000U
#define MENU_ITEM_COUNT      3U

static const char *const k_menu_labels[MENU_ITEM_COUNT] = {
    "1.ROCK PAPER SCIS",
    "2.MEMORY SYMBOL",
    "3.BRICK SHOOTER",
};

/* --------------------------------------------------------------------------
 * Global RTOS Handles & Shared State
 * -------------------------------------------------------------------------- */
SemaphoreHandle_t g_game_mutex           = NULL;
SemaphoreHandle_t g_lcd_sync_sem         = NULL;
SemaphoreHandle_t g_symbol_gen_sem       = NULL;

SemaphoreHandle_t g_shooter_bullet_sem   = NULL;
SemaphoreHandle_t g_shooter_wave_sem     = NULL;

QueueHandle_t g_user_choice_queue        = NULL;
QueueHandle_t g_rps_comp_queue           = NULL;
QueueHandle_t g_mem_seq_queue            = NULL;

static QueueHandle_t s_timer_evt_queue   = NULL;
static QueueSetHandle_t s_game_qset      = NULL;

TimerHandle_t g_input_timeout_timer      = NULL;
TimerHandle_t g_phase_timer              = NULL;
TimerHandle_t g_shooter_bullet_timer     = NULL;
TimerHandle_t g_shooter_wave_timer       = NULL;

static TaskHandle_t s_lcd_task_handle    = NULL;
static TaskHandle_t s_game_task_handle   = NULL;
static TaskHandle_t s_button_task_handle = NULL;
static TaskHandle_t s_bullet_task_handle = NULL;
static TaskHandle_t s_quiz_task_handle   = NULL;

app_state_t g_app = {
    .active_game = GAME_MODE_MENU,
    .menu_cursor = 0,
};

volatile game_mode_t g_isr_game_mode = GAME_MODE_MENU;

static CLCD_I2C_Name s_lcd;

/* --------------------------------------------------------------------------
 * Forward Declarations
 * -------------------------------------------------------------------------- */
static void LCD_task(void *pvParameters);
static void GAME_task(void *pvParameters);
static void button_task(void *pvParameters);
void Button_callback_function(uint32_t notify_code);

/* --------------------------------------------------------------------------
 * Timer Callbacks (Executed in Tmr Svc: non-blocking, no mutexes)
 * -------------------------------------------------------------------------- */
static void timer_input_timeout_callback(TimerHandle_t xTimer)
{
    (void)xTimer;
    timer_evt_t evt = {
        .type = TIMER_EVT_INPUT_TIMEOUT,
        .target_mode = g_isr_game_mode,
    };
    (void)xQueueSend(s_timer_evt_queue, &evt, 0);
}

static void timer_phase_callback(TimerHandle_t xTimer)
{
    (void)xTimer;
    timer_evt_t evt = {
        .type = TIMER_EVT_PHASE_DONE,
        .target_mode = g_isr_game_mode,
    };
    (void)xQueueSend(s_timer_evt_queue, &evt, 0);
}

static void timer_shooter_bullet_callback(TimerHandle_t xTimer)
{
    (void)xTimer;
    (void)xSemaphoreGive(g_shooter_bullet_sem);
}

static void timer_shooter_wave_callback(TimerHandle_t xTimer)
{
    (void)xTimer;
    (void)xSemaphoreGive(g_shooter_wave_sem);
}

/* --------------------------------------------------------------------------
 * GPIO Interrupt & Button Classification Callback
 * -------------------------------------------------------------------------- */
static void IRAM_ATTR button_isr_handler(void *arg)
{
    uint32_t btn_idx = (uint32_t)(uintptr_t)arg;
    if (btn_idx >= 3U) {
        return;
    }

    static TickType_t last_tick[3] = {0, 0, 0};
    TickType_t now = xTaskGetTickCountFromISR();
    if ((now - last_tick[btn_idx]) < pdMS_TO_TICKS(BTN_DEBOUNCE_MS)) {
        return;
    }
    last_tick[btn_idx] = now;

    game_mode_t mode = g_isr_game_mode;
    uint32_t notify_code = 0U;

    if (mode == GAME_MODE_MEMORY) {
        /* Memory Sequence notify codes: 0x0001, 0x0010, 0x0100 */
        if (btn_idx == 0U)      notify_code = BTN_NOTIFY_0;
        else if (btn_idx == 1U) notify_code = BTN_NOTIFY_MEM_1;
        else                    notify_code = BTN_NOTIFY_MEM_2;
    } else {
        /* Rock-Paper-Scissors & default notify codes: 0x0001, 0x0008, 0x0040 */
        if (btn_idx == 0U)      notify_code = BTN_NOTIFY_0;
        else if (btn_idx == 1U) notify_code = BTN_NOTIFY_RPS_1;
        else                    notify_code = BTN_NOTIFY_RPS_2;
    }

    if (s_button_task_handle != NULL && notify_code != 0U) {
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
        xTaskNotifyFromISR(s_button_task_handle, notify_code, eSetBits, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

void Button_callback_function(uint32_t notify_code)
{
    btn_action_t action = BTN_ACT_INVALID;

    if (notify_code & BTN_NOTIFY_MENU_EXIT) {
        action = BTN_ACT_EXIT_MENU;
    } else if (notify_code & BTN_NOTIFY_0) {
        action = BTN_ACT_0;
    } else if (notify_code & (BTN_NOTIFY_RPS_1 | BTN_NOTIFY_MEM_1)) {
        action = BTN_ACT_1;
    } else if (notify_code & (BTN_NOTIFY_RPS_2 | BTN_NOTIFY_MEM_2)) {
        action = BTN_ACT_2;
    }

    if (action == BTN_ACT_INVALID) {
        ESP_LOGW(TAG, "Unknown button notify code: 0x%04lX", (unsigned long)notify_code);
        return;
    }

    user_input_msg_t msg = {
        .notify_id = notify_code,
        .action = action,
    };
    if (xQueueSend(g_user_choice_queue, &msg, pdMS_TO_TICKS(20)) != pdTRUE) {
        ESP_LOGW(TAG, "User choice queue full, dropped notify 0x%04lX", (unsigned long)notify_code);
    }
}

static void button_task(void *pvParameters)
{
    (void)pvParameters;
    uint32_t notify_val = 0U;

    for (;;) {
        if (xTaskNotifyWait(0x00000000U, ULONG_MAX, &notify_val, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        const uint32_t known_bits[] = {
            BTN_NOTIFY_0,
            BTN_NOTIFY_RPS_1,
            BTN_NOTIFY_RPS_2,
            BTN_NOTIFY_MEM_1,
            BTN_NOTIFY_MEM_2,
        };
        for (size_t i = 0; i < sizeof(known_bits) / sizeof(known_bits[0]); i++) {
            if (notify_val & known_bits[i]) {
                Button_callback_function(known_bits[i]);
            }
        }

        /* Hold BTN0 + BTN1 together for 1s to exit back to the Game Menu */
        if (gpio_get_level(CONFIG_GAME_BTN_0_GPIO) == 0 &&
            gpio_get_level(CONFIG_GAME_BTN_1_GPIO) == 0) {
            uint32_t held_ms = 0U;
            while (gpio_get_level(CONFIG_GAME_BTN_0_GPIO) == 0 &&
                   gpio_get_level(CONFIG_GAME_BTN_1_GPIO) == 0) {
                vTaskDelay(pdMS_TO_TICKS(50));
                held_ms += 50U;
                if (held_ms >= MENU_EXIT_HOLD_MS) {
                    Button_callback_function(BTN_NOTIFY_MENU_EXIT);
                    while (gpio_get_level(CONFIG_GAME_BTN_0_GPIO) == 0 ||
                           gpio_get_level(CONFIG_GAME_BTN_1_GPIO) == 0) {
                        vTaskDelay(pdMS_TO_TICKS(50));
                    }
                    (void)xTaskNotifyWait(0x00000000U, ULONG_MAX, &notify_val, 0);
                    break;
                }
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * Menu & Mode Switching
 * -------------------------------------------------------------------------- */
bool app_drain_event_queues(void)
{
    bool exit_requested = false;
    union {
        user_input_msg_t u;
        timer_evt_t t;
    } msg;

    QueueSetMemberHandle_t active_q;
    while ((active_q = xQueueSelectFromSet(s_game_qset, 0)) != NULL) {
        if (xQueueReceive(active_q, &msg, 0) == pdTRUE) {
            if (active_q == g_user_choice_queue && msg.u.action == BTN_ACT_EXIT_MENU) {
                exit_requested = true;
            }
        }
    }
    return exit_requested;
}

static void enter_menu_mode(void)
{
    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    g_app.active_game = GAME_MODE_MENU;
    g_isr_game_mode = GAME_MODE_MENU;
    xTimerStop(g_input_timeout_timer, 0);
    xTimerStop(g_phase_timer, 0);
    game_shooter_stop();
    xSemaphoreGive(g_game_mutex);

    (void)app_drain_event_queues();
    app_request_lcd_update();
    ESP_LOGI(TAG, "Returned to Game Selection Menu.");
}

static void launch_selected_game(uint8_t cursor)
{
    xTimerStop(g_input_timeout_timer, 0);
    xTimerStop(g_phase_timer, 0);
    game_shooter_stop();
    (void)app_drain_event_queues();

    game_mode_t target = GAME_MODE_RPS;
    if (cursor == 1U)      target = GAME_MODE_MEMORY;
    else if (cursor == 2U) target = GAME_MODE_SHOOTER;

    if (target == GAME_MODE_RPS) {
        game_rps_enter();
    } else if (target == GAME_MODE_MEMORY) {
        game_memory_enter();
    } else {
        game_shooter_enter();
    }

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    g_app.active_game = target;
    g_isr_game_mode = target;
    xSemaphoreGive(g_game_mutex);

    app_request_lcd_update();
    ESP_LOGI(TAG, "Launched %s (Hold BTN0+BTN1 for 1s to return to Menu)",
             k_menu_labels[cursor % MENU_ITEM_COUNT]);
}

static void menu_handle_input(const user_input_msg_t *msg)
{
    uint8_t cursor = 0;
    bool start_game = false;
    bool moved = false;

    xSemaphoreTake(g_game_mutex, portMAX_DELAY);
    if (msg->action == BTN_ACT_0) {
        g_app.menu_cursor = (uint8_t)((g_app.menu_cursor + MENU_ITEM_COUNT - 1U) % MENU_ITEM_COUNT);
        moved = true;
    } else if (msg->action == BTN_ACT_1) {
        g_app.menu_cursor = (uint8_t)((g_app.menu_cursor + 1U) % MENU_ITEM_COUNT);
        moved = true;
    } else if (msg->action == BTN_ACT_2) {
        cursor = g_app.menu_cursor;
        start_game = true;
    }
    xSemaphoreGive(g_game_mutex);

    if (start_game) {
        launch_selected_game(cursor);
    } else if (moved) {
        app_request_lcd_update();
    }
}

static void menu_render(uint8_t cursor, uint8_t row0[LCD_COLS], uint8_t row1[LCD_COLS])
{
    uint8_t top_idx = (cursor >= 2U) ? 1U : 0U;
    uint8_t bot_idx = top_idx + 1U;

    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    row0[0] = (cursor == top_idx) ? MENU_SYM_CURSOR : SYM_EMPTY;
    row1[0] = (cursor == bot_idx) ? MENU_SYM_CURSOR : SYM_EMPTY;

    size_t len0 = strlen(k_menu_labels[top_idx]);
    if (len0 > LCD_COLS - 1U) len0 = LCD_COLS - 1U;
    memcpy(&row0[1], k_menu_labels[top_idx], len0);

    size_t len1 = strlen(k_menu_labels[bot_idx]);
    if (len1 > LCD_COLS - 1U) len1 = LCD_COLS - 1U;
    memcpy(&row1[1], k_menu_labels[bot_idx], len1);
}

/* --------------------------------------------------------------------------
 * GAME_task: Event-driven dispatcher via QueueSet
 * -------------------------------------------------------------------------- */
static void GAME_task(void *pvParameters)
{
    (void)pvParameters;
    user_input_msg_t user_msg;
    timer_evt_t timer_evt;

    for (;;) {
        QueueSetMemberHandle_t active_q = xQueueSelectFromSet(s_game_qset, portMAX_DELAY);

        if (active_q == g_user_choice_queue) {
            if (xQueueReceive(g_user_choice_queue, &user_msg, 0) != pdTRUE) {
                continue;
            }
            if (user_msg.action == BTN_ACT_EXIT_MENU) {
                enter_menu_mode();
                continue;
            }

            xSemaphoreTake(g_game_mutex, portMAX_DELAY);
            game_mode_t mode = g_app.active_game;
            xSemaphoreGive(g_game_mutex);

            switch (mode) {
            case GAME_MODE_MENU:
                menu_handle_input(&user_msg);
                break;
            case GAME_MODE_RPS:
                game_rps_handle_input(&user_msg);
                break;
            case GAME_MODE_MEMORY:
                game_memory_handle_input(&user_msg);
                break;
            case GAME_MODE_SHOOTER:
                game_shooter_handle_input(&user_msg);
                break;
            }
        } else if (active_q == s_timer_evt_queue) {
            if (xQueueReceive(s_timer_evt_queue, &timer_evt, 0) != pdTRUE) {
                continue;
            }

            xSemaphoreTake(g_game_mutex, portMAX_DELAY);
            game_mode_t mode = g_app.active_game;
            xSemaphoreGive(g_game_mutex);

            if (timer_evt.target_mode != mode) {
                continue;
            }

            if (mode == GAME_MODE_RPS) {
                game_rps_handle_timer(timer_evt.type);
            } else if (mode == GAME_MODE_MEMORY) {
                game_memory_handle_timer(timer_evt.type);
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * LCD_task: Owns I2C LCD exclusively; never holds mutex during I2C transfers
 * -------------------------------------------------------------------------- */
static void lcd_write_line(uint8_t row, const uint8_t buf[LCD_COLS])
{
    CLCD_I2C_SetCursor(&s_lcd, 0, row);
    for (uint8_t col = 0; col < LCD_COLS; col++) {
        CLCD_I2C_WriteChar(&s_lcd, (char)buf[col]);
    }
}

static game_symbol_pack_t mode_to_pack(game_mode_t mode)
{
    switch (mode) {
    case GAME_MODE_RPS:     return SYM_PACK_RPS;
    case GAME_MODE_MEMORY:  return SYM_PACK_MEMORY;
    case GAME_MODE_SHOOTER: return SYM_PACK_SHOOTER;
    default:                return SYM_PACK_MENU;
    }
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

    uint8_t lcd_addr = (uint8_t)CONFIG_GAME_LCD_I2C_ADDR;
    if (i2c_master_probe(i2c_bus, lcd_addr, 100) != ESP_OK) {
        uint8_t alt_addr = (lcd_addr == 0x27) ? 0x3F : 0x27;
        if (i2c_master_probe(i2c_bus, alt_addr, 100) == ESP_OK) {
            ESP_LOGI(TAG, "Auto-detected LCD at 0x%02X", alt_addr);
            lcd_addr = alt_addr;
        }
    }

    CLCD_I2C_Init(&s_lcd, i2c_bus, lcd_addr, LCD_COLS, LCD_ROWS);
    game_symbol_pack_t loaded_pack = SYM_PACK_MENU;
    game_symbols_load_pack(&s_lcd, loaded_pack);

    app_request_lcd_update();

    app_state_t snap;
    uint8_t row0[LCD_COLS];
    uint8_t row1[LCD_COLS];

    for (;;) {
        if (xSemaphoreTake(g_lcd_sync_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        xSemaphoreTake(g_game_mutex, portMAX_DELAY);
        snap = g_app;
        xSemaphoreGive(g_game_mutex);

        game_symbol_pack_t needed_pack = mode_to_pack(snap.active_game);
        if (needed_pack != loaded_pack) {
            game_symbols_load_pack(&s_lcd, needed_pack);
            loaded_pack = needed_pack;
        }

        switch (snap.active_game) {
        case GAME_MODE_MENU:
            menu_render(snap.menu_cursor, row0, row1);
            break;
        case GAME_MODE_RPS:
            game_rps_render(&snap.rps, row0, row1);
            break;
        case GAME_MODE_MEMORY:
            game_memory_render(&snap.mem, row0, row1);
            break;
        case GAME_MODE_SHOOTER:
            game_shooter_render(&snap.shooter, row0, row1);
            break;
        }

        lcd_write_line(0, row0);
        lcd_write_line(1, row1);
    }
}

/* --------------------------------------------------------------------------
 * Hardware Init & app_main
 * -------------------------------------------------------------------------- */
static void buttons_gpio_init(void)
{
    const uint64_t pin_mask =
        (1ULL << CONFIG_GAME_BTN_0_GPIO) |
        (1ULL << CONFIG_GAME_BTN_1_GPIO) |
        (1ULL << CONFIG_GAME_BTN_2_GPIO);

    gpio_config_t io_conf = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(CONFIG_GAME_BTN_0_GPIO, button_isr_handler, (void *)(uintptr_t)0U));
    ESP_ERROR_CHECK(gpio_isr_handler_add(CONFIG_GAME_BTN_1_GPIO, button_isr_handler, (void *)(uintptr_t)1U));
    ESP_ERROR_CHECK(gpio_isr_handler_add(CONFIG_GAME_BTN_2_GPIO, button_isr_handler, (void *)(uintptr_t)2U));

    ESP_LOGI(TAG, "Buttons ready: BTN0=GPIO%d, BTN1=GPIO%d, BTN2=GPIO%d (Hold BTN0+BTN1 1s => Menu)",
             CONFIG_GAME_BTN_0_GPIO, CONFIG_GAME_BTN_1_GPIO, CONFIG_GAME_BTN_2_GPIO);
}

void app_main(void)
{
    ESP_LOGI(TAG, "Booting ESP32-C3 Game Console...");

    g_game_mutex         = xSemaphoreCreateMutex();
    g_lcd_sync_sem       = xSemaphoreCreateBinary();
    g_symbol_gen_sem     = xSemaphoreCreateCounting(GAME_SEQ_LEN, 0);
    g_shooter_bullet_sem = xSemaphoreCreateCounting(10, 0);
    g_shooter_wave_sem   = xSemaphoreCreateCounting(10, 0);

    g_user_choice_queue  = xQueueCreate(12, sizeof(user_input_msg_t));
    s_timer_evt_queue    = xQueueCreate(12, sizeof(timer_evt_t));
    g_rps_comp_queue     = xQueueCreate(GAME_SEQ_LEN, sizeof(rps_choice_t));
    g_mem_seq_queue      = xQueueCreate(GAME_SEQ_LEN, sizeof(mem_symbol_t));

    s_game_qset = xQueueCreateSet(12 + 12);

    configASSERT(g_game_mutex && g_lcd_sync_sem && g_symbol_gen_sem &&
                 g_shooter_bullet_sem && g_shooter_wave_sem &&
                 g_user_choice_queue && s_timer_evt_queue &&
                 g_rps_comp_queue && g_mem_seq_queue && s_game_qset);

    configASSERT(xQueueAddToSet(g_user_choice_queue, s_game_qset) == pdPASS);
    configASSERT(xQueueAddToSet(s_timer_evt_queue, s_game_qset) == pdPASS);

    g_input_timeout_timer  = xTimerCreate("t_timeout", pdMS_TO_TICKS(15000), pdFALSE, NULL, timer_input_timeout_callback);
    g_phase_timer          = xTimerCreate("t_phase", pdMS_TO_TICKS(1500), pdFALSE, NULL, timer_phase_callback);
    g_shooter_bullet_timer = xTimerCreate("t_bullet", pdMS_TO_TICKS(150), pdTRUE, NULL, timer_shooter_bullet_callback);
    g_shooter_wave_timer   = xTimerCreate("t_wave", pdMS_TO_TICKS(1000), pdTRUE, NULL, timer_shooter_wave_callback);

    configASSERT(g_input_timeout_timer && g_phase_timer &&
                 g_shooter_bullet_timer && g_shooter_wave_timer);

    xTaskCreate(LCD_task,    "LCD_task",    3072, NULL, 3, &s_lcd_task_handle);
    xTaskCreate(GAME_task,   "GAME_task",   3072, NULL, 4, &s_game_task_handle);
    xTaskCreate(task_bullet, "task_bullet", 2560, NULL, 4, &s_bullet_task_handle);
    xTaskCreate(task_quiz,   "task_quiz",   2560, NULL, 4, &s_quiz_task_handle);
    xTaskCreate(button_task, "button_task", 2560, NULL, 5, &s_button_task_handle);

    buttons_gpio_init();
    ESP_LOGI(TAG, "Console ready. Select a game with BTN0/BTN1 and press BTN2 to play.");
}
