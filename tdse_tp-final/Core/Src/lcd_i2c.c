#include "lcd_i2c.h"
#include "stm32f1xx_hal.h"
#include <string.h>

extern I2C_HandleTypeDef hi2c1;

/* Máscaras estándar de pines en mochila PCF8574 -> HD44780 */
#define LCD_RS          0x01U
#define LCD_EN          0x04U
#define LCD_BACKLIGHT   0x08U

static uint8_t lcd_addr = (0x27U << 1);
static bool    lcd_ready = false;

static void LCD_WriteNibble(uint8_t nibble_hi, uint8_t mode) {
    if (!lcd_ready) return;

    /* Empaqueta los 3 estados (EN=1 -> EN=0) en una sola transferencia I2C de 3 bytes */
    uint8_t data_u = (nibble_hi & 0xF0U) | mode | LCD_BACKLIGHT;
    uint8_t seq[3] = {
        (uint8_t)(data_u | LCD_EN),
        data_u,
        data_u
    };
    HAL_I2C_Master_Transmit(&hi2c1, lcd_addr, seq, 3, 10);
}

static void LCD_SendByte(uint8_t val, uint8_t mode) {
    LCD_WriteNibble(val & 0xF0U, mode);
    LCD_WriteNibble((uint8_t)((val << 4) & 0xF0U), mode);
}

static void LCD_SendCmd(uint8_t cmd) {
    LCD_SendByte(cmd, 0x00U);
}

bool LCD_Init(void) {
    /* Detección automática entre dirección estándar 0x27 (PCF8574) y 0x3F (PCF8574A) */
    if (HAL_I2C_IsDeviceReady(&hi2c1, (0x27U << 1), 2, 10) == HAL_OK) {
        lcd_addr  = (0x27U << 1);
        lcd_ready = true;
    } else if (HAL_I2C_IsDeviceReady(&hi2c1, (0x3FU << 1), 2, 10) == HAL_OK) {
        lcd_addr  = (0x3FU << 1);
        lcd_ready = true;
    } else {
        lcd_ready = false;
        return false;
    }

    HAL_Delay(40);                  /* Espera única de encendido al iniciar el sistema */
    LCD_WriteNibble(0x30U, 0x00U);
    HAL_Delay(5);
    LCD_WriteNibble(0x30U, 0x00U);
    HAL_Delay(1);
    LCD_WriteNibble(0x30U, 0x00U);
    LCD_WriteNibble(0x20U, 0x00U);  /* Modo 4 bits */

    LCD_SendCmd(0x28U);             /* 4 bits, 2 líneas, fuente 5x8 */
    LCD_SendCmd(0x0CU);             /* Display ON, cursor OFF */
    LCD_SendCmd(0x06U);             /* Incremento automático a la derecha */
    LCD_Clear();
    return true;
}

void LCD_Clear(void) {
    LCD_SendCmd(0x01U);
    HAL_Delay(2);
}

void LCD_SetCursor(uint8_t row, uint8_t col) {
    uint8_t addr = (row == 0U) ? (0x80U + col) : (0xC0U + col);
    LCD_SendCmd(addr);
}

void LCD_Print(const char *str) {
    while (*str) {
        LCD_SendByte((uint8_t)(*str++), LCD_RS);
    }
}

void LCD_PrintLine(uint8_t row, const char *str) {
    char line[17];
    size_t len = strlen(str);
    for (uint8_t i = 0; i < 16U; i++) {
        line[i] = (i < len) ? str[i] : ' ';
    }
    line[16] = '\0';
    LCD_SetCursor(row, 0);
    LCD_Print(line);
}
