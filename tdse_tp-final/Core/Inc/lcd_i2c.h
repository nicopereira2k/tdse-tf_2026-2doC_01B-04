#ifndef INC_LCD_I2C_H_
#define INC_LCD_I2C_H_

#include <stdint.h>
#include <stdbool.h>

bool LCD_Init(void);
void LCD_Clear(void);
void LCD_SetCursor(uint8_t row, uint8_t col);
void LCD_Print(const char *str);
void LCD_PrintLine(uint8_t row, const char *str);

#endif /* INC_LCD_I2C_H_ */
