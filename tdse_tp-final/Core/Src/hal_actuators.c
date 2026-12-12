#include "hal_actuators.h"
#include "main.h"
#include <stdio.h>
#include <string.h>

/* Handles externos generados por STM32CubeMX */
extern I2C_HandleTypeDef  hi2c1;
extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart2;

/* ==========================================================================
 * CONSTANTES DE MEMORIA EEPROM MEM256KI2C (AT24C256)
 * ========================================================================== */
#define EEPROM_ADDR             (0x50U << 1)
#define EEPROM_CONFIG_MEM_ADDR  0x0000U

/* Buffers estáticos para transmisión DMA sin corrupción de pila */
static char tx_telem_buf[96];
static char tx_msg_buf[96];

/* Temporizadores internos para patrones de LEDs y Buzzer (base 10 ms) */
static uint16_t anim_ticks = 0;
static uint8_t  key_beep_ticks = 0;

/* ==========================================================================
 * CÁLCULO DE CHECKSUM DE INTEGRIDAD
 * ========================================================================== */
static uint16_t CalcConfigChecksum(const sys_config_t *cfg) {
    const uint8_t *bytes = (const uint8_t *)cfg;
    uint16_t sum = 0;
    /* Suma todos los bytes excepto los últimos 2 correspondientes al checksum */
    size_t len = sizeof(sys_config_t) - sizeof(uint16_t);
    for (size_t i = 0; i < len; i++) {
        sum = (uint16_t)(sum + bytes[i]);
    }
    return (uint16_t)(sum ^ 0x5AA5U);
}

void Actuators_SetDefaultConfig(sys_config_t *cfg) {
    cfg->magic_header   = EEPROM_MAGIC_HEADER;
    cfg->co_emerg_ppm   = 50U;      /* 50 ppm límite crítico de CO */
    cfg->aq_warn_ppm    = 300U;     /* 300 ppm advertencia calidad de aire */
    cfg->telem_period_s = 2U;       /* Envío cada 2 segundos */
    cfg->r0_mq135       = 10.0f;    /* Resistencia base inicial MQ-135 (kOhm) */
    cfg->r0_mq7         = 10.0f;    /* Resistencia base inicial MQ-7 (kOhm) */
    cfg->checksum       = CalcConfigChecksum(cfg);
}

/* ==========================================================================
 * LECTURA Y ESCRITURA EN MEM256KI2C (0x50)
 * ========================================================================== */
bool Actuators_LoadConfigEEPROM(sys_config_t *cfg) {
    sys_config_t temp;
    if (HAL_I2C_Mem_Read(&hi2c1, EEPROM_ADDR, EEPROM_CONFIG_MEM_ADDR,
                         I2C_MEMADD_SIZE_16BIT, (uint8_t *)&temp,
                         sizeof(sys_config_t), 100) != HAL_OK) {
        return false;
    }

    if (temp.magic_header != EEPROM_MAGIC_HEADER) {
        return false;
    }

    if (temp.checksum != CalcConfigChecksum(&temp)) {
        return false;
    }

    *cfg = temp;
    return true;
}

bool Actuators_SaveConfigEEPROM(sys_config_t *cfg) {
    cfg->magic_header = EEPROM_MAGIC_HEADER;
    cfg->checksum     = CalcConfigChecksum(cfg);

    /* Nota: AT24C256 tiene páginas de 64 bytes; sizeof(sys_config_t) = 18 bytes (< 64),
     * por lo que entra en una sola escritura de página sin cruzar frontera. */
    if (HAL_I2C_Mem_Write(&hi2c1, EEPROM_ADDR, EEPROM_CONFIG_MEM_ADDR,
                          I2C_MEMADD_SIZE_16BIT, (uint8_t *)cfg,
                          sizeof(sys_config_t), 100) != HAL_OK) {
        return false;
    }

    /* Espera el fin del ciclo interno de grabación (tWR <= 5 ms) mediante ACK polling */
    uint32_t t0 = HAL_GetTick();
    while (HAL_I2C_IsDeviceReady(&hi2c1, EEPROM_ADDR, 1, 5) != HAL_OK) {
        if ((HAL_GetTick() - t0) > 20U) {
            return false;
        }
    }
    return true;
}

/* ==========================================================================
 * INICIALIZACIÓN DE ACTUADORES
 * ========================================================================== */
void Actuators_Init(sys_config_t *cfg) {
    HAL_GPIO_WritePin(LED_VERDE_GPIO_Port, LED_VERDE_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LED_AMAR_GPIO_Port,  LED_AMAR_Pin,  GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LED_ROJO_GPIO_Port,  LED_ROJO_Pin,  GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BUZZER_GPIO_Port,    BUZZER_Pin,    GPIO_PIN_RESET);

    if (!Actuators_LoadConfigEEPROM(cfg)) {
        Actuators_SetDefaultConfig(cfg);
        Actuators_SaveConfigEEPROM(cfg);
    }
}

void Actuators_BeepShort(void) {
    key_beep_ticks = 6U; /* 6 * 10 ms = 60 ms */
}

/* ==========================================================================
 * PATRONES NO BLOQUEANTES DE LEDS Y BUZZER (EJECUTADO CADA 10 MS)
 * ========================================================================== */
void Actuators_UpdateIndicators10ms(const sys_telemetry_t *telem, const sys_config_t *cfg) {
    anim_ticks = (uint16_t)((anim_ticks + 1U) % 500U); /* Ciclo maestro de 5 segundos */

    GPIO_PinState st_verde  = GPIO_PIN_RESET;
    GPIO_PinState st_amar   = GPIO_PIN_RESET;
    GPIO_PinState st_rojo   = GPIO_PIN_RESET;
    GPIO_PinState st_buzzer = GPIO_PIN_RESET;

    switch (telem->state) {
        case SYS_STATE_NORMAL:
            if (telem->aq_ppm >= (float)cfg->aq_warn_ppm) {
                /* Advertencia de calidad de aire: Amarillo parpadea a 1 Hz */
                st_amar = ((anim_ticks % 100U) < 50U) ? GPIO_PIN_SET : GPIO_PIN_RESET;
                /* Pitido corto cada 5 s si DIP1 está activo y no se presionó MUTE */
                if (telem->dip_audio_en && !telem->warn_muted && (anim_ticks < 15U)) {
                    st_buzzer = GPIO_PIN_SET;
                }
            } else {
                /* Aire limpio: LED Verde encendido fijo */
                st_verde = GPIO_PIN_SET;
            }
            break;

        case SYS_STATE_SETUP:
            /* Modo configuración: Verde + Amarillo encendidos */
            st_verde = GPIO_PIN_SET;
            st_amar  = GPIO_PIN_SET;
            break;

        case SYS_STATE_EMERGENCIA_CO:
            /* Emergencia crítica CO: Rojo parpadea rápido (4 Hz) y alarma continua */
            st_rojo   = ((anim_ticks % 25U) < 13U) ? GPIO_PIN_SET : GPIO_PIN_RESET;
            st_buzzer = ((anim_ticks % 25U) < 15U) ? GPIO_PIN_SET : GPIO_PIN_RESET;
            break;

        case SYS_STATE_FALLA:
        default:
            /* Falla de sensor/EEPROM: Rojo fijo + doble pitido cada 5 s */
            st_rojo = GPIO_PIN_SET;
            if ((anim_ticks < 10U) || (anim_ticks >= 20U && anim_ticks < 30U)) {
                st_buzzer = GPIO_PIN_SET;
            }
            break;
    }

    /* Superponer pitido breve de confirmación de tecla si está activo */
    if (key_beep_ticks > 0U) {
        key_beep_ticks--;
        st_buzzer = GPIO_PIN_SET;
    }

    HAL_GPIO_WritePin(LED_VERDE_GPIO_Port, LED_VERDE_Pin, st_verde);
    HAL_GPIO_WritePin(LED_AMAR_GPIO_Port,  LED_AMAR_Pin,  st_amar);
    HAL_GPIO_WritePin(LED_ROJO_GPIO_Port,  LED_ROJO_Pin,  st_rojo);
    HAL_GPIO_WritePin(BUZZER_GPIO_Port,    BUZZER_Pin,    st_buzzer);
}

/* ==========================================================================
 * COMUNICACIÓN DE TELEMETRÍA Y CONSOLA (USART1 BLE + USART2 USB)
 * ========================================================================== */
void Actuators_SendTelemetry(const sys_telemetry_t *telem, const sys_config_t *cfg) {
    (void)cfg;
    int len = snprintf(tx_telem_buf, sizeof(tx_telem_buf),
                       "$AIR,CO:%.1f,AQ:%.0f,T:%.1f,H:%.0f,P:%.0f,ST:%d\r\n",
                       telem->co_ppm,
                       telem->aq_ppm,
                       telem->temp_c,
                       telem->hum_pct,
                       telem->press_hpa,
                       (int)telem->state);

    if (len > 0) {
        if (huart1.gState == HAL_UART_STATE_READY) {
            HAL_UART_Transmit_IT(&huart1, (uint8_t *)tx_telem_buf, (uint16_t)len);
        }
        if (huart2.gState == HAL_UART_STATE_READY) {
            HAL_UART_Transmit_IT(&huart2, (uint8_t *)tx_telem_buf, (uint16_t)len);
        }
    }
}

void Actuators_SendMessage(const char *msg) {
    int len = snprintf(tx_msg_buf, sizeof(tx_msg_buf), "%s\r\n", msg);
    if (len > 0) {
        if (huart1.gState == HAL_UART_STATE_READY) {
            HAL_UART_Transmit_IT(&huart1, (uint8_t *)tx_msg_buf, (uint16_t)len);
        }
        if (huart2.gState == HAL_UART_STATE_READY) {
            HAL_UART_Transmit_IT(&huart2, (uint8_t *)tx_msg_buf, (uint16_t)len);
        }
    }
}
