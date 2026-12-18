/******************************************************************************************************************
 * @File:    CLCD I2C Chip PCF8574 (Ported from STM32 HAL library in buoi_12 to ESP32-C3 ESP-IDF)
 * @Original Author: Khue Nguyen (khuenguyencreator.com)
 ******************************************************************************************************************/
#include "CLCD_I2C.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "CLCD_I2C";

static void CLCD_DelayMs(uint16_t ms)
{
    if (ms >= portTICK_PERIOD_MS) {
        vTaskDelay(pdMS_TO_TICKS(ms));
    } else {
        esp_rom_delay_us((uint32_t)ms * 1000U);
    }
}

static esp_err_t CLCD_WriteI2C(CLCD_I2C_Name *LCD, uint8_t Data, uint8_t Mode)
{
    if (!LCD || !LCD->initialized || !LCD->dev_handle) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t Data_H = Data & 0xF0;
    uint8_t Data_L = (uint8_t)((Data << 4) & 0xF0);

    if (LCD->BACKLIGHT) {
        Data_H |= LCD_BACKLIGHT;
        Data_L |= LCD_BACKLIGHT;
    }
    if (Mode == CLCD_DATA) {
        Data_H |= LCD_RS;
        Data_L |= LCD_RS;
    }

    uint8_t Data_I2C[4] = {
        (uint8_t)(Data_H | LCD_EN),
        Data_H,
        (uint8_t)(Data_L | LCD_EN),
        Data_L,
    };

    static bool tx_failed = false;
    esp_err_t err = i2c_master_transmit(LCD->dev_handle, Data_I2C, sizeof(Data_I2C), 100);
    if (err != ESP_OK) {
        if (!tx_failed) {
            ESP_LOGW(TAG, "I2C transmit failed (addr 0x%02X): %s", LCD->ADDRESS, esp_err_to_name(err));
            tx_failed = true;
        }
    } else {
        tx_failed = false;
    }
    esp_rom_delay_us(60);
    return err;
}

esp_err_t CLCD_I2C_Init(CLCD_I2C_Name *LCD, i2c_master_bus_handle_t bus_handle,
                        uint8_t Address, uint8_t Colums, uint8_t Rows)
{
    if (!LCD || !bus_handle || Colums == 0 || Rows == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    // Support both 7-bit (e.g. 0x27) and STM32 HAL 8-bit shifted address (e.g. 0x4E)
    uint8_t addr7 = (Address > 0x7F) ? (uint8_t)(Address >> 1) : Address;

    LCD->bus_handle = bus_handle;
    LCD->dev_handle = NULL;
    LCD->ADDRESS = addr7;
    LCD->COLUMS = Colums;
    LCD->ROWS = Rows;
    LCD->FUNCTIONSET = LCD_FUNCTIONSET | LCD_4BITMODE | LCD_2LINE | LCD_5x8DOTS;
    LCD->ENTRYMODE = LCD_ENTRYMODESET | LCD_ENTRYLEFT | LCD_ENTRYSHIFTDECREMENT;
    LCD->DISPLAYCTRL = LCD_DISPLAYCONTROL | LCD_DISPLAYON | LCD_CURSOROFF | LCD_BLINKOFF;
    LCD->CURSORSHIFT = LCD_CURSORSHIFT | LCD_CURSORMOVE | LCD_MOVERIGHT;
    LCD->BACKLIGHT = LCD_BACKLIGHT;
    LCD->initialized = false;

    esp_err_t probe_err = i2c_master_probe(bus_handle, addr7, 100);
    if (probe_err != ESP_OK) {
        ESP_LOGW(TAG, "LCD not detected at 7-bit addr 0x%02X (%s). Check wiring/address.",
                 addr7, esp_err_to_name(probe_err));
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr7,
        .scl_speed_hz = 100000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus_handle, &dev_cfg, &LCD->dev_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add LCD I2C device: %s", esp_err_to_name(err));
        return err;
    }
    LCD->initialized = true;

    if (probe_err != ESP_OK) {
        return probe_err;
    }

    // HD44780 4-bit initialization sequence
    CLCD_DelayMs(50);
    CLCD_WriteI2C(LCD, 0x33, CLCD_COMMAND);
    CLCD_DelayMs(5);
    CLCD_WriteI2C(LCD, 0x33, CLCD_COMMAND);
    CLCD_DelayMs(5);
    CLCD_WriteI2C(LCD, 0x32, CLCD_COMMAND);
    CLCD_DelayMs(5);
    CLCD_WriteI2C(LCD, 0x20, CLCD_COMMAND);
    CLCD_DelayMs(5);

    CLCD_WriteI2C(LCD, LCD->FUNCTIONSET, CLCD_COMMAND);
    CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
    CLCD_WriteI2C(LCD, LCD->CURSORSHIFT, CLCD_COMMAND);
    CLCD_WriteI2C(LCD, LCD->ENTRYMODE, CLCD_COMMAND);

    CLCD_I2C_Clear(LCD);
    CLCD_I2C_ReturnHome(LCD);
    return ESP_OK;
}

void CLCD_I2C_SetCursor(CLCD_I2C_Name *LCD, uint8_t Xpos, uint8_t Ypos)
{
    if (!LCD) {
        return;
    }
    uint8_t DRAM_ADDRESS = 0x00;
    if (Xpos >= LCD->COLUMS) {
        Xpos = LCD->COLUMS - 1;
    }
    if (Ypos >= LCD->ROWS) {
        Ypos = LCD->ROWS - 1;
    }
    if (Ypos == 0) {
        DRAM_ADDRESS = 0x00 + Xpos;
    } else if (Ypos == 1) {
        DRAM_ADDRESS = 0x40 + Xpos;
    } else if (Ypos == 2) {
        DRAM_ADDRESS = 0x14 + Xpos;
    } else if (Ypos == 3) {
        DRAM_ADDRESS = 0x54 + Xpos;
    }
    CLCD_WriteI2C(LCD, (uint8_t)(LCD_SETDDRAMADDR | DRAM_ADDRESS), CLCD_COMMAND);
}

void CLCD_I2C_WriteChar(CLCD_I2C_Name *LCD, char character)
{
    CLCD_WriteI2C(LCD, (uint8_t)character, CLCD_DATA);
}

void CLCD_I2C_WriteString(CLCD_I2C_Name *LCD, const char *String)
{
    if (!String) {
        return;
    }
    while (*String) {
        CLCD_I2C_WriteChar(LCD, *String++);
    }
}

void CLCD_I2C_Clear(CLCD_I2C_Name *LCD)
{
    CLCD_WriteI2C(LCD, LCD_CLEARDISPLAY, CLCD_COMMAND);
    CLCD_DelayMs(5);
}

void CLCD_I2C_ReturnHome(CLCD_I2C_Name *LCD)
{
    CLCD_WriteI2C(LCD, LCD_RETURNHOME, CLCD_COMMAND);
    CLCD_DelayMs(5);
}

void CLCD_I2C_CursorOn(CLCD_I2C_Name *LCD)
{
    if (!LCD) {
        return;
    }
    LCD->DISPLAYCTRL |= LCD_CURSORON;
    CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
}

void CLCD_I2C_CursorOff(CLCD_I2C_Name *LCD)
{
    if (!LCD) {
        return;
    }
    LCD->DISPLAYCTRL &= ~LCD_CURSORON;
    CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
}

void CLCD_I2C_BlinkOn(CLCD_I2C_Name *LCD)
{
    if (!LCD) {
        return;
    }
    LCD->DISPLAYCTRL |= LCD_BLINKON;
    CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
}

void CLCD_I2C_BlinkOff(CLCD_I2C_Name *LCD)
{
    if (!LCD) {
        return;
    }
    LCD->DISPLAYCTRL &= ~LCD_BLINKON;
    CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
}

void CLCD_I2C_Backlight(CLCD_I2C_Name *LCD, bool on)
{
    if (!LCD) {
        return;
    }
    LCD->BACKLIGHT = on ? LCD_BACKLIGHT : LCD_NOBACKLIGHT;
    CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
}

void CLCD_I2C_CreateChar(CLCD_I2C_Name *LCD, uint8_t location, const uint8_t charmap[])
{
    if (!LCD || !charmap) {
        return;
    }
    location &= 0x07;
    CLCD_WriteI2C(LCD, (uint8_t)(LCD_SETCGRAMADDR | (location << 3)), CLCD_COMMAND);
    for (int i = 0; i < 8; i++) {
        CLCD_WriteI2C(LCD, charmap[i], CLCD_DATA);
        esp_rom_delay_us(200);
    }
    CLCD_WriteI2C(LCD, LCD_SETDDRAMADDR, CLCD_COMMAND);
    esp_rom_delay_us(200);
}
