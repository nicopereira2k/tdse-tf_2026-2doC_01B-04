#ifndef INC_HAL_ACTUATORS_H_
#define INC_HAL_ACTUATORS_H_

#include "app_types.h"

/* Inicialización de salidas y carga de configuración desde MEM256KI2C */
void Actuators_Init(sys_config_t *cfg);

/* Persistencia en EEPROM externa MEM256KI2C (dirección 0x50) */
bool Actuators_LoadConfigEEPROM(sys_config_t *cfg);
bool Actuators_SaveConfigEEPROM(sys_config_t *cfg);
void Actuators_SetDefaultConfig(sys_config_t *cfg);

/* Actualización no bloqueante de patrones de LEDs y Buzzer (llamada cada 10 ms) */
void Actuators_UpdateIndicators10ms(const sys_telemetry_t *telem, const sys_config_t *cfg);

/* Pitido corto de confirmación de tecla */
void Actuators_BeepShort(void);

/* Envío de telemetría y respuestas por Bluetooth (USART1 DMA) y Terminal USB (USART2) */
void Actuators_SendTelemetry(const sys_telemetry_t *telem, const sys_config_t *cfg);
void Actuators_SendMessage(const char *msg);

#endif /* INC_HAL_ACTUATORS_H_ */
