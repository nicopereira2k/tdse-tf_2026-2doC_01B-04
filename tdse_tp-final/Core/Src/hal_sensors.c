#include "hal_sensors.h"
#include "event_queue.h"
#include "main.h"
#include <math.h>
#include <string.h>

/* Handles externos generados por STM32CubeMX en main.c */
extern ADC_HandleTypeDef  hadc1;
extern I2C_HandleTypeDef  hi2c1;
extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart2;

/* ==========================================================================
 * CONSTANTES FÍSICAS Y DIRECCIONES
 * ========================================================================== */
#define BME280_ADDR             (0x76U << 1)
#define BME280_REG_ID           0xD0U
#define BME280_REG_CALIB00      0x88U
#define BME280_REG_CALIB26      0xE1U
#define BME280_REG_CTRL_HUM     0xF2U
#define BME280_REG_CTRL_MEAS    0xF4U
#define BME280_REG_DATA         0xF7U

#define MA_WINDOW               8U          /* Ventana de media móvil */
#define DIVIDER_GAIN            1.5f        /* Divisor 10k / 20k -> Vin = Vadc * 1.5 */
#define ADC_VREF                3.3f
#define ADC_MAX_COUNTS          4095.0f
#define MQ_VCC                  5.0f
#define MQ_RL_KOHM              10.0f       /* Resistencia de carga típica en módulo MQ */

/* ==========================================================================
 * BUFFERS INTERNOS (DMA / IT / FILTROS)
 * ========================================================================== */
static volatile uint16_t adc_dma_buf[2];
static uint16_t ma_mq135[MA_WINDOW];
static uint16_t ma_mq7[MA_WINDOW];
static uint8_t  ma_idx   = 0;
static uint8_t  ma_count = 0;
static float    last_rs_mq135 = 10.0f;
static float    last_rs_mq7   = 10.0f;

/* Registros BME280 */
static uint8_t bme_raw[8];
static uint8_t bme_calib1[26];
static uint8_t bme_calib2[7];
static struct {
    uint16_t dig_T1; int16_t dig_T2, dig_T3;
    uint16_t dig_P1; int16_t dig_P2, dig_P3, dig_P4, dig_P5, dig_P6, dig_P7, dig_P8, dig_P9;
    uint8_t  dig_H1, dig_H3; int16_t dig_H2, dig_H4, dig_H5; int8_t dig_H6;
} bme_cal;

/* Buffers UART dual (USART1 = BLE HM-10, USART2 = Terminal USB) */
static uint8_t rx1_byte, rx2_byte;
static char    cmd1_buf[32], cmd2_buf[32];
static uint8_t idx1 = 0, idx2 = 0;
static char    active_cmd[32];

/* ==========================================================================
 * INICIALIZACIÓN DE SENSORES Y RECEPCIÓN UART
 * ========================================================================== */
bool Sensors_Init(void) {
    /* 1. Iniciar recepción no bloqueante en ambas UART */
    HAL_UART_Receive_IT(&huart1, &rx1_byte, 1);
    HAL_UART_Receive_IT(&huart2, &rx2_byte, 1);

    /* 2. Verificar presencia del BME280 (Chip ID = 0x60) */
    uint8_t chip_id = 0;
    if (HAL_I2C_Mem_Read(&hi2c1, BME280_ADDR, BME280_REG_ID, 1, &chip_id, 1, 50) != HAL_OK || chip_id != 0x60U) {
        return false;
    }

    /* 3. Leer coeficientes de calibración de fábrica */
    if (HAL_I2C_Mem_Read(&hi2c1, BME280_ADDR, BME280_REG_CALIB00, 1, bme_calib1, 26, 50) != HAL_OK) return false;
    if (HAL_I2C_Mem_Read(&hi2c1, BME280_ADDR, BME280_REG_CALIB26, 1, bme_calib2, 7, 50) != HAL_OK)  return false;

    bme_cal.dig_T1 = (uint16_t)(bme_calib1[1] << 8) | bme_calib1[0];
    bme_cal.dig_T2 = (int16_t)(bme_calib1[3] << 8)  | bme_calib1[2];
    bme_cal.dig_T3 = (int16_t)(bme_calib1[5] << 8)  | bme_calib1[4];

    bme_cal.dig_P1 = (uint16_t)(bme_calib1[7] << 8) | bme_calib1[6];
    bme_cal.dig_P2 = (int16_t)(bme_calib1[9] << 8)  | bme_calib1[8];
    bme_cal.dig_P3 = (int16_t)(bme_calib1[11] << 8) | bme_calib1[10];
    bme_cal.dig_P4 = (int16_t)(bme_calib1[13] << 8) | bme_calib1[12];
    bme_cal.dig_P5 = (int16_t)(bme_calib1[15] << 8) | bme_calib1[14];
    bme_cal.dig_P6 = (int16_t)(bme_calib1[17] << 8) | bme_calib1[16];
    bme_cal.dig_P7 = (int16_t)(bme_calib1[19] << 8) | bme_calib1[18];
    bme_cal.dig_P8 = (int16_t)(bme_calib1[21] << 8) | bme_calib1[20];
    bme_cal.dig_P9 = (int16_t)(bme_calib1[23] << 8) | bme_calib1[22];

    bme_cal.dig_H1 = bme_calib1[25];
    bme_cal.dig_H2 = (int16_t)(bme_calib2[1] << 8) | bme_calib2[0];
    bme_cal.dig_H3 = bme_calib2[2];
    bme_cal.dig_H4 = (int16_t)((bme_calib2[3] << 4) | (bme_calib2[4] & 0x0F));
    bme_cal.dig_H5 = (int16_t)((bme_calib2[5] << 4) | (bme_calib2[4] >> 4));
    bme_cal.dig_H6 = (int8_t)bme_calib2[6];

    /* 4. Configurar oversampling x1 en Humedad, Temperatura y Presión (Modo Normal) */
    uint8_t ctrl_hum  = 0x01U;
    uint8_t ctrl_meas = 0x27U;
    HAL_I2C_Mem_Write(&hi2c1, BME280_ADDR, BME280_REG_CTRL_HUM,  1, &ctrl_hum,  1, 50);
    HAL_I2C_Mem_Write(&hi2c1, BME280_ADDR, BME280_REG_CTRL_MEAS, 1, &ctrl_meas, 1, 50);

    return true;
}

/* ==========================================================================
 * ANTIRREBOTE DE PULSADORES Y LECTURA DE DIP SWITCHES (CADA 10 MS)
 * ========================================================================== */
void Sensors_ScanInputs10ms(sys_telemetry_t *telem) {
    /* Lectura directa de DIP Switches (activos en alto) */
    telem->dip_audio_en  = (HAL_GPIO_ReadPin(DIP1_GPIO_Port, DIP1_Pin) == GPIO_PIN_SET);
    telem->dip_low_power = (HAL_GPIO_ReadPin(DIP2_GPIO_Port, DIP2_Pin) == GPIO_PIN_SET);

    /* Antirrebote para BTN_MENU (soporta pulsación corta y larga > 2000 ms) */
    static uint16_t menu_ticks = 0;
    static bool     menu_long_sent = false;
    if (HAL_GPIO_ReadPin(BTN_MENU_GPIO_Port, BTN_MENU_Pin) == GPIO_PIN_RESET) {
        if (menu_ticks < 300) menu_ticks++;
        if (menu_ticks == 200 && !menu_long_sent) { /* 200 * 10 ms = 2 s */
            EventQueue_Push(EV_BTN_MENU_LONG);
            menu_long_sent = true;
        }
    } else {
        if (menu_ticks >= 3 && !menu_long_sent) {   /* >= 30 ms válido */
            EventQueue_Push(EV_BTN_MENU_SHORT);
        }
        menu_ticks = 0;
        menu_long_sent = false;
    }

    /* Antirrebote para BTN_UP */
    static uint8_t up_ticks = 0;
    static bool    up_locked = false;
    if (HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin) == GPIO_PIN_RESET) {
        if (up_ticks < 10) up_ticks++;
        if (up_ticks == 3 && !up_locked) {
            EventQueue_Push(EV_BTN_UP_SHORT);
            up_locked = true;
        }
    } else {
        up_ticks = 0;
        up_locked = false;
    }

    /* Antirrebote para BTN_MUTE */
    static uint8_t mute_ticks = 0;
    static bool    mute_locked = false;
    if (HAL_GPIO_ReadPin(BTN_MUTE_GPIO_Port, BTN_MUTE_Pin) == GPIO_PIN_RESET) {
        if (mute_ticks < 10) mute_ticks++;
        if (mute_ticks == 3 && !mute_locked) {
            EventQueue_Push(EV_BTN_MUTE_SHORT);
            mute_locked = true;
        }
    } else {
        mute_ticks = 0;
        mute_locked = false;
    }
}

/* ==========================================================================
 * DISPARO NO BLOQUEANTE DE ADQUISICIÓN (ADC DMA + BME280 I2C_IT)
 * ========================================================================== */
void Sensors_TriggerSampling(void) {
    if (HAL_ADC_Start_DMA(&hadc1, (uint32_t*)adc_dma_buf, 2) != HAL_OK) {
        EventQueue_Push(EV_HW_FAULT);
    }
    if (hi2c1.State == HAL_I2C_STATE_READY) {
        if (HAL_I2C_Mem_Read_IT(&hi2c1, BME280_ADDR, BME280_REG_DATA, 1, bme_raw, 8) != HAL_OK) {
            EventQueue_Push(EV_HW_FAULT);
        }
    }
}

/* ==========================================================================
 * PROCESAMIENTO DE GASES MQ-135 Y MQ-7
 * ========================================================================== */
void Sensors_ProcessADC(const sys_config_t *cfg, sys_telemetry_t *telem) {
    ma_mq135[ma_idx] = adc_dma_buf[0];
    ma_mq7[ma_idx]   = adc_dma_buf[1];
    ma_idx = (uint8_t)((ma_idx + 1U) % MA_WINDOW);
    if (ma_count < MA_WINDOW) ma_count++;

    uint32_t sum_135 = 0, sum_7 = 0;
    for (uint8_t i = 0; i < ma_count; i++) {
        sum_135 += ma_mq135[i];
        sum_7   += ma_mq7[i];
    }

    float avg_135 = (float)sum_135 / (float)ma_count;
    float avg_7   = (float)sum_7   / (float)ma_count;

    /* Tensión real en la salida del sensor MQ compensando divisor 10k/20k */
    float v_mq135 = (avg_135 / ADC_MAX_COUNTS) * ADC_VREF * DIVIDER_GAIN;
    float v_mq7   = (avg_7   / ADC_MAX_COUNTS) * ADC_VREF * DIVIDER_GAIN;

    if (v_mq135 < 0.05f) v_mq135 = 0.05f;
    if (v_mq7   < 0.05f) v_mq7   = 0.05f;

    /* Resistencia del sensor Rs = RL * (Vcc - Vout) / Vout */
    last_rs_mq135 = MQ_RL_KOHM * ((MQ_VCC - v_mq135) / v_mq135);
    last_rs_mq7   = MQ_RL_KOHM * ((MQ_VCC - v_mq7)   / v_mq7);

    /* Curvas logarítmicas típicas de hoja de datos: ppm = a * (Rs/R0)^b */
    float ratio_135 = last_rs_mq135 / cfg->r0_mq135;
    float ratio_7   = last_rs_mq7   / cfg->r0_mq7;

    telem->aq_ppm = 116.6020682f * powf(ratio_135, -2.769034857f);
    telem->co_ppm = 99.042f      * powf(ratio_7,   -1.518f);
}

void Sensors_CalibrateCleanAir(sys_config_t *cfg) {
    /* En aire limpio, Rs/R0 ≈ 3.6 para MQ-135 y Rs/R0 ≈ 27.0 para MQ-7 */
    cfg->r0_mq135 = last_rs_mq135 / 3.6f;
    cfg->r0_mq7   = last_rs_mq7   / 27.0f;
}

/* ==========================================================================
 * COMPENSACIÓN DE TEMPERATURA, HUMEDAD Y PRESIÓN DEL BME280 (BOSCH)
 * ========================================================================== */
void Sensors_ProcessBME280(sys_telemetry_t *telem) {
    int32_t adc_P = ((int32_t)bme_raw[0] << 12) | ((int32_t)bme_raw[1] << 4) | (bme_raw[2] >> 4);
    int32_t adc_T = ((int32_t)bme_raw[3] << 12) | ((int32_t)bme_raw[4] << 4) | (bme_raw[5] >> 4);
    int32_t adc_H = ((int32_t)bme_raw[6] << 8)  |  (int32_t)bme_raw[7];

    /* Temperatura */
    int32_t var1 = ((((adc_T >> 3) - ((int32_t)bme_cal.dig_T1 << 1))) * ((int32_t)bme_cal.dig_T2)) >> 11;
    int32_t var2 = (((((adc_T >> 4) - ((int32_t)bme_cal.dig_T1)) * ((adc_T >> 4) - ((int32_t)bme_cal.dig_T1))) >> 12) * ((int32_t)bme_cal.dig_T3)) >> 14;
    int32_t t_fine = var1 + var2;
    telem->temp_c = (float)((t_fine * 5 + 128) >> 8) / 100.0f;

    /* Presión */
    int64_t p_v1 = ((int64_t)t_fine) - 128000;
    int64_t p_v2 = p_v1 * p_v1 * (int64_t)bme_cal.dig_P6;
    p_v2 = p_v2 + ((p_v1 * (int64_t)bme_cal.dig_P5) << 17);
    p_v2 = p_v2 + (((int64_t)bme_cal.dig_P4) << 35);
    p_v1 = ((p_v1 * p_v1 * (int64_t)bme_cal.dig_P3) >> 8) + ((p_v1 * (int64_t)bme_cal.dig_P2) << 12);
    p_v1 = (((((int64_t)1) << 47) + p_v1)) * ((int64_t)bme_cal.dig_P1) >> 33;
    if (p_v1 != 0) {
        int64_t p = 1048576 - adc_P;
        p = (((p << 31) - p_v2) * 3125) / p_v1;
        p_v1 = (((int64_t)bme_cal.dig_P9) * (p >> 13) * (p >> 13)) >> 25;
        p_v2 = (((int64_t)bme_cal.dig_P8) * p) >> 19;
        p = ((p + p_v1 + p_v2) >> 8) + (((int64_t)bme_cal.dig_P7) << 4);
        telem->press_hpa = (float)p / 25600.0f;
    }

    /* Humedad */
    int32_t h_x1 = (t_fine - ((int32_t)76800));
    h_x1 = (((((adc_H << 14) - (((int32_t)bme_cal.dig_H4) << 20) - (((int32_t)bme_cal.dig_H5) * h_x1)) +
             ((int32_t)16384)) >> 15) * (((((((h_x1 * ((int32_t)bme_cal.dig_H6)) >> 10) *
             (((h_x1 * ((int32_t)bme_cal.dig_H3)) >> 11) + ((int32_t)32768))) >> 10) +
             ((int32_t)2097152)) * ((int32_t)bme_cal.dig_H2) + 8192) >> 14));
    h_x1 = (h_x1 - (((((h_x1 >> 15) * (h_x1 >> 15)) >> 7) * ((int32_t)bme_cal.dig_H1)) >> 4));
    h_x1 = (h_x1 < 0 ? 0 : h_x1);
    h_x1 = (h_x1 > 419430400 ? 419430400 : h_x1);
    telem->hum_pct = (float)(h_x1 >> 12) / 1024.0f;
}

const char* Sensors_GetLastCommand(void) {
    return active_cmd;
}

/* ==========================================================================
 * CALLBACKS DE INTERRUPCIÓN (SOLO ENCOLAN EVENTOS Y REARMAR PERIFÉRICOS)
 * ========================================================================== */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc) {
    if (hadc->Instance == ADC1) {
        EventQueue_Push(EV_ADC_READY);
    }
}

void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *hi2c) {
    if (hi2c->Instance == I2C1) {
        EventQueue_Push(EV_BME_READY);
    }
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c) {
    if (hi2c->Instance == I2C1) {
        EventQueue_Push(EV_HW_FAULT);
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
    if (huart->Instance == USART1) {
        if (rx1_byte == '\n' || rx1_byte == '\r') {
            if (idx1 > 0) {
                cmd1_buf[idx1] = '\0';
                strcpy(active_cmd, cmd1_buf);
                EventQueue_Push(EV_CMD_READY);
                idx1 = 0;
            }
        } else if (idx1 < sizeof(cmd1_buf) - 1) {
            cmd1_buf[idx1++] = (char)rx1_byte;
        }
        HAL_UART_Receive_IT(&huart1, &rx1_byte, 1);
    } else if (huart->Instance == USART2) {
        if (rx2_byte == '\n' || rx2_byte == '\r') {
            if (idx2 > 0) {
                cmd2_buf[idx2] = '\0';
                strcpy(active_cmd, cmd2_buf);
                EventQueue_Push(EV_CMD_READY);
                idx2 = 0;
            }
        } else if (idx2 < sizeof(cmd2_buf) - 1) {
            cmd2_buf[idx2++] = (char)rx2_byte;
        }
        HAL_UART_Receive_IT(&huart2, &rx2_byte, 1);
    }
}
