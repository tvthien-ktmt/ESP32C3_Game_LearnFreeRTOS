#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "CLCD_I2C.h"
#include "app_internal.h"

static const char *TAG = "APP_LCD";

static StaticQueue_t s_frame_queue_ctrl;
static uint8_t s_frame_queue_storage[sizeof(lcd_frame_t)];
QueueHandle_t g_frame_queue = NULL;

static StaticSemaphore_t s_lcd_sleep_ack_ctrl;
SemaphoreHandle_t g_lcd_sleep_ack_sem = NULL;

static StaticTask_t s_lcd_task_tcb;
static StackType_t s_lcd_task_stack[4096];
static TaskHandle_t s_lcd_task_handle = NULL;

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
        if (xQueueReceive(g_frame_queue, &frame, wait_ticks) == pdPASS) {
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
                (void)xSemaphoreGive(g_lcd_sleep_ack_sem);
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
            (void)xSemaphoreGive(g_lcd_sleep_ack_sem);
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

void app_lcd_init_handles(void)
{
    g_frame_queue = xQueueCreateStatic(1U, sizeof(lcd_frame_t),
                                       s_frame_queue_storage, &s_frame_queue_ctrl);
    configASSERT(g_frame_queue != NULL);

    g_lcd_sleep_ack_sem = xSemaphoreCreateBinaryStatic(&s_lcd_sleep_ack_ctrl);
    configASSERT(g_lcd_sleep_ack_sem != NULL);
}

void app_lcd_start_task(void)
{
    s_lcd_task_handle = xTaskCreateStatic(
        LCD_task, "LCD_task",
        sizeof(s_lcd_task_stack) / sizeof(s_lcd_task_stack[0]),
        NULL, 3, s_lcd_task_stack, &s_lcd_task_tcb);
    configASSERT(s_lcd_task_handle != NULL);
}
