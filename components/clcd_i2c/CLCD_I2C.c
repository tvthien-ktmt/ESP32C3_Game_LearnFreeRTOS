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
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks > 0U) {
        vTaskDelay(ticks);
    } else if (ms > 0U) {
        vTaskDelay(pdMS_TO_TICKS(portTICK_PERIOD_MS));
    }
}

static esp_err_t CLCD_WriteNibble(CLCD_I2C_Name *LCD, uint8_t nibble)
{
    if (!LCD || !LCD->initialized || !LCD->dev_handle) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t val = (uint8_t)((nibble & 0xF0) | LCD->BACKLIGHT);
    uint8_t data_i2c[2] = {
        (uint8_t)(val | LCD_EN),
        val,
    };

    esp_err_t err = i2c_master_transmit(LCD->dev_handle, data_i2c, sizeof(data_i2c), 100);
    if (err != ESP_OK) {
        if (!LCD->tx_failed) {
            ESP_LOGW(TAG, "I2C transmit failed (addr 0x%02X): %s", LCD->ADDRESS,
                     esp_err_to_name(err));
            LCD->tx_failed = true;
        }
    } else {
        LCD->tx_failed = false;
    }
    esp_rom_delay_us(40);
    return err;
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

    /* Set RS/data before raising EN (HD44780 setup time tAS/tDSW) */
    uint8_t Data_I2C[6] = {
        Data_H,
        (uint8_t)(Data_H | LCD_EN),
        Data_H,
        Data_L,
        (uint8_t)(Data_L | LCD_EN),
        Data_L,
    };

    esp_err_t err = i2c_master_transmit(LCD->dev_handle, Data_I2C, sizeof(Data_I2C), 100);
    if (err != ESP_OK) {
        if (!LCD->tx_failed) {
            ESP_LOGW(TAG, "I2C transmit failed (addr 0x%02X): %s", LCD->ADDRESS,
                     esp_err_to_name(err));
            LCD->tx_failed = true;
        }
    } else {
        LCD->tx_failed = false;
    }
    esp_rom_delay_us(40);
    return err;
}

esp_err_t CLCD_I2C_Init(CLCD_I2C_Name *LCD, i2c_master_bus_handle_t bus_handle,
                        uint8_t Address, uint8_t Colums, uint8_t Rows)
{
    if (!LCD || !bus_handle || Colums == 0 || Rows == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    if (LCD->dev_handle != NULL) {
        (void)i2c_master_bus_rm_device(LCD->dev_handle);
        LCD->dev_handle = NULL;
    }

    // Support both 7-bit (e.g. 0x27) and STM32 HAL 8-bit shifted address (e.g. 0x4E)
    uint8_t addr7 = (Address > 0x7F) ? (uint8_t)(Address >> 1) : Address;

    LCD->bus_handle = bus_handle;
    LCD->ADDRESS = addr7;
    LCD->COLUMS = Colums;
    LCD->ROWS = Rows;
    LCD->FUNCTIONSET = LCD_FUNCTIONSET | LCD_4BITMODE | LCD_2LINE | LCD_5x8DOTS;
    LCD->ENTRYMODE = LCD_ENTRYMODESET | LCD_ENTRYLEFT | LCD_ENTRYSHIFTDECREMENT;
    LCD->DISPLAYCTRL = LCD_DISPLAYCONTROL | LCD_DISPLAYON | LCD_CURSOROFF | LCD_BLINKOFF;
    LCD->CURSORSHIFT = LCD_CURSORSHIFT | LCD_CURSORMOVE | LCD_MOVERIGHT;
    LCD->BACKLIGHT = LCD_BACKLIGHT;
    LCD->initialized = false;
    LCD->tx_failed = false;

    esp_err_t probe_err = i2c_master_probe(bus_handle, addr7, 100);
    if (probe_err != ESP_OK) {
        ESP_LOGW(TAG, "LCD not detected at 7-bit addr 0x%02X (%s). Check wiring/address.",
                 addr7, esp_err_to_name(probe_err));
        return probe_err;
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

    // HD44780 4-bit initialization sequence (datasheet: >40ms, >4.1ms, >100us, >100us)
    CLCD_DelayMs(50);
    err = CLCD_WriteNibble(LCD, 0x30);
    CLCD_DelayMs(6);
    if (err == ESP_OK) {
        err = CLCD_WriteNibble(LCD, 0x30);
        CLCD_DelayMs(2);
    }
    if (err == ESP_OK) {
        err = CLCD_WriteNibble(LCD, 0x30);
        CLCD_DelayMs(2);
    }
    if (err == ESP_OK) {
        err = CLCD_WriteNibble(LCD, 0x20);
        CLCD_DelayMs(2);
    }

    if (err == ESP_OK) {
        err = CLCD_WriteI2C(LCD, LCD->FUNCTIONSET, CLCD_COMMAND);
    }
    if (err == ESP_OK) {
        err = CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
    }
    if (err == ESP_OK) {
        err = CLCD_WriteI2C(LCD, LCD->CURSORSHIFT, CLCD_COMMAND);
    }
    if (err == ESP_OK) {
        err = CLCD_WriteI2C(LCD, LCD->ENTRYMODE, CLCD_COMMAND);
    }
    if (err == ESP_OK) {
        err = CLCD_I2C_Clear(LCD);
    }
    if (err == ESP_OK) {
        err = CLCD_I2C_ReturnHome(LCD);
    }

    if (err != ESP_OK) {
        LCD->initialized = false;
    }
    return err;
}

esp_err_t CLCD_I2C_SetCursor(CLCD_I2C_Name *LCD, uint8_t Xpos, uint8_t Ypos)
{
    if (!LCD) {
        return ESP_ERR_INVALID_ARG;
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
    return CLCD_WriteI2C(LCD, (uint8_t)(LCD_SETDDRAMADDR | DRAM_ADDRESS), CLCD_COMMAND);
}

esp_err_t CLCD_I2C_WriteChar(CLCD_I2C_Name *LCD, char character)
{
    return CLCD_WriteI2C(LCD, (uint8_t)character, CLCD_DATA);
}

esp_err_t CLCD_I2C_WriteString(CLCD_I2C_Name *LCD, const char *String)
{
    if (!String) {
        return ESP_ERR_INVALID_ARG;
    }
    while (*String) {
        esp_err_t err = CLCD_I2C_WriteChar(LCD, *String++);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

esp_err_t CLCD_I2C_Clear(CLCD_I2C_Name *LCD)
{
    esp_err_t err = CLCD_WriteI2C(LCD, LCD_CLEARDISPLAY, CLCD_COMMAND);
    CLCD_DelayMs(5);
    return err;
}

esp_err_t CLCD_I2C_ReturnHome(CLCD_I2C_Name *LCD)
{
    esp_err_t err = CLCD_WriteI2C(LCD, LCD_RETURNHOME, CLCD_COMMAND);
    CLCD_DelayMs(5);
    return err;
}

esp_err_t CLCD_I2C_Backlight(CLCD_I2C_Name *LCD, bool on)
{
    if (!LCD) {
        return ESP_ERR_INVALID_ARG;
    }
    LCD->BACKLIGHT = on ? LCD_BACKLIGHT : LCD_NOBACKLIGHT;
    return CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
}

esp_err_t CLCD_I2C_Display(CLCD_I2C_Name *LCD, bool on)
{
    if (!LCD) {
        return ESP_ERR_INVALID_ARG;
    }
    if (on) {
        LCD->DISPLAYCTRL |= LCD_DISPLAYON;
    } else {
        LCD->DISPLAYCTRL &= (uint8_t)(~LCD_DISPLAYON);
    }
    return CLCD_WriteI2C(LCD, LCD->DISPLAYCTRL, CLCD_COMMAND);
}

esp_err_t CLCD_I2C_CreateChar(CLCD_I2C_Name *LCD, uint8_t location, const uint8_t charmap[])
{
    if (!LCD || !charmap) {
        return ESP_ERR_INVALID_ARG;
    }
    location &= 0x07;
    esp_err_t err = CLCD_WriteI2C(LCD, (uint8_t)(LCD_SETCGRAMADDR | (location << 3)), CLCD_COMMAND);
    if (err != ESP_OK) {
        return err;
    }
    for (int i = 0; i < 8; i++) {
        err = CLCD_WriteI2C(LCD, charmap[i], CLCD_DATA);
        if (err != ESP_OK) {
            return err;
        }
    }
    err = CLCD_WriteI2C(LCD, LCD_SETDDRAMADDR, CLCD_COMMAND);
    CLCD_DelayMs(1);
    return err;
}
