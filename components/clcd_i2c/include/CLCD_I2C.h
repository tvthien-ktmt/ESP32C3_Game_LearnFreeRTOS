#ifndef CLCD_I2C_H
#define CLCD_I2C_H

#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CLCD_COMMAND 0x00
#define CLCD_DATA    0x01

#define LCD_EN 0x04  // Enable bit
#define LCD_RW 0x02  // Read/Write bit
#define LCD_RS 0x01  // Register select bit

// HD44780 commands
#define LCD_CLEARDISPLAY   0x01
#define LCD_RETURNHOME     0x02
#define LCD_ENTRYMODESET   0x04
#define LCD_DISPLAYCONTROL 0x08
#define LCD_CURSORSHIFT    0x10
#define LCD_FUNCTIONSET    0x20
#define LCD_SETCGRAMADDR   0x40
#define LCD_SETDDRAMADDR   0x80

// Flags for display entry mode
#define LCD_ENTRYRIGHT          0x00
#define LCD_ENTRYLEFT           0x02
#define LCD_ENTRYSHIFTINCREMENT 0x01
#define LCD_ENTRYSHIFTDECREMENT 0x00

// Flags for display on/off control
#define LCD_DISPLAYON  0x04
#define LCD_DISPLAYOFF 0x00
#define LCD_CURSORON   0x02
#define LCD_CURSOROFF  0x00
#define LCD_BLINKON    0x01
#define LCD_BLINKOFF   0x00

// Flags for display/cursor shift
#define LCD_DISPLAYMOVE 0x08
#define LCD_CURSORMOVE  0x00
#define LCD_MOVERIGHT   0x04
#define LCD_MOVELEFT    0x00

// Flags for function set
#define LCD_8BITMODE 0x10
#define LCD_4BITMODE 0x00
#define LCD_2LINE    0x08
#define LCD_1LINE    0x00
#define LCD_5x10DOTS 0x04
#define LCD_5x8DOTS  0x00

#define LCD_BACKLIGHT   0x08
#define LCD_NOBACKLIGHT 0x00

typedef struct {
    i2c_master_bus_handle_t bus_handle;
    i2c_master_dev_handle_t dev_handle;
    uint8_t ADDRESS;      // 7-bit I2C address (e.g., 0x27 or 0x3F)
    uint8_t COLUMS;
    uint8_t ROWS;
    uint8_t ENTRYMODE;
    uint8_t DISPLAYCTRL;
    uint8_t CURSORSHIFT;
    uint8_t FUNCTIONSET;
    uint8_t BACKLIGHT;
    bool initialized;
    bool tx_failed;
} CLCD_I2C_Name;

/**
 * @brief Initialize PCF8574-based HD44780 I2C LCD on ESP-IDF i2c_master bus.
 *        Accepts either 7-bit address (0x27) or STM32-style 8-bit address (0x4E).
 */
esp_err_t CLCD_I2C_Init(CLCD_I2C_Name *LCD, i2c_master_bus_handle_t bus_handle,
                        uint8_t Address, uint8_t Colums, uint8_t Rows);

void CLCD_I2C_SetCursor(CLCD_I2C_Name *LCD, uint8_t Xpos, uint8_t Ypos);
void CLCD_I2C_WriteChar(CLCD_I2C_Name *LCD, char character);
void CLCD_I2C_WriteString(CLCD_I2C_Name *LCD, const char *String);
void CLCD_I2C_Clear(CLCD_I2C_Name *LCD);
void CLCD_I2C_ReturnHome(CLCD_I2C_Name *LCD);
void CLCD_I2C_CursorOn(CLCD_I2C_Name *LCD);
void CLCD_I2C_CursorOff(CLCD_I2C_Name *LCD);
void CLCD_I2C_BlinkOn(CLCD_I2C_Name *LCD);
void CLCD_I2C_BlinkOff(CLCD_I2C_Name *LCD);
void CLCD_I2C_Backlight(CLCD_I2C_Name *LCD, bool on);
void CLCD_I2C_CreateChar(CLCD_I2C_Name *LCD, uint8_t location, const uint8_t charmap[]);

#ifdef __cplusplus
}
#endif

#endif // CLCD_I2C_H
