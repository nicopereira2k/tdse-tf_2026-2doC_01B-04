#ifndef INC_HAL_SENSORS_H_
#define INC_HAL_SENSORS_H_

#include "app_types.h"

/* Inicialización de periféricos de entrada y calibración de fábrica BME280 */
bool Sensors_Init(void);

/* Tareas periódicas disparadas desde eventos del Super-Loop */
void Sensors_ScanInputs10ms(sys_telemetry_t *telem);
void Sensors_TriggerSampling(void);
void Sensors_ProcessADC(const sys_config_t *cfg, sys_telemetry_t *telem);
void Sensors_ProcessBME280(sys_telemetry_t *telem);

/* Calibración en aire limpio (actualiza r0_mq135 y r0_mq7) */
void Sensors_CalibrateCleanAir(sys_config_t *cfg);

/* Acceso al último comando recibido por Bluetooth (USART1) o Consola USB (USART2) */
const char* Sensors_GetLastCommand(void);

#endif /* INC_HAL_SENSORS_H_ */
