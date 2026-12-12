#ifndef INC_APP_TYPES_H_
#define INC_APP_TYPES_H_

#include <stdint.h>
#include <stdbool.h>

/* ==========================================================================
 * ESTADOS DE LA MÁQUINA DE ESTADOS FINITOS (FSM)
 * ========================================================================== */
typedef enum {
    SYS_STATE_NORMAL = 0,       /* Monitoreo continuo y control de advertencias */
    SYS_STATE_SETUP,            /* Menú local de ajuste de umbrales y calibración */
    SYS_STATE_EMERGENCIA_CO,    /* Alarma crítica por CO (prioridad máxima, no silenciable) */
    SYS_STATE_FALLA             /* Error de comunicación I2C, ADC o EEPROM */
} sys_state_t;

/* ==========================================================================
 * EVENTOS DEL SISTEMA (ARQUITECTURA EVENT-TRIGGERED)
 * ========================================================================== */
typedef enum {
    EV_NONE = 0,
    EV_TICK_10MS,               /* Base de tiempo para antirrebote y lectura de DIPs */
    EV_SAMPLE_TIMER,            /* Disparo periódico de muestreo (ADC + BME280) */
    EV_TELEMETRY_TIMER,         /* Disparo periódico de envío BLE / actualización OLED */
    EV_ADC_READY,               /* Fin de conversión ADC1 + DMA (MQ-135 y MQ-7) */
    EV_BME_READY,               /* Fin de lectura I2C1_IT del BME280 */
    EV_BTN_MENU_SHORT,          /* Pulsación corta BTN_MENU: cambiar página / avanzar paso */
    EV_BTN_MENU_LONG,           /* Pulsación larga (>2 s) BTN_MENU: entrar a SETUP */
    EV_BTN_UP_SHORT,            /* Pulsación corta BTN_UP: incrementar valor / calibrar R0 */
    EV_BTN_MUTE_SHORT,          /* Pulsación corta BTN_MUTE: silenciar advertencia leve */
    EV_CMD_READY,               /* Comando recibido por USART1 (BLE) o USART2 (USB) */
    EV_HW_FAULT                 /* Fallo detectado en periférico (I2C/ADC/EEPROM) */
} sys_event_t;

/* ==========================================================================
 * CONFIGURACIÓN PERSISTENTE EN EEPROM MEM256KI2C (0x50)
 * ========================================================================== */
#define EEPROM_MAGIC_HEADER     0xA55A

typedef struct __attribute__((packed)) {
    uint16_t magic_header;      /* Firma de validez (0xA55A) */
    uint16_t co_emerg_ppm;      /* Umbral emergencia CO (por defecto: 50 ppm) */
    uint16_t aq_warn_ppm;       /* Umbral advertencia Calidad de Aire (por defecto: 300 ppm) */
    uint16_t telem_period_s;    /* Periodo envío telemetría BLE en segundos (1, 2, 5, 10) */
    float    r0_mq135;          /* Resistencia base en aire limpio MQ-135 (kOhm) */
    float    r0_mq7;            /* Resistencia base en aire limpio MQ-7 (kOhm) */
    uint16_t checksum;          /* Suma de verificación de integridad */
} sys_config_t;

/* ==========================================================================
 * TELEMETRÍA EN TIEMPO REAL DEL SISTEMA
 * ========================================================================== */
typedef struct {
    float       co_ppm;         /* Concentración de Monóxido de Carbono (MQ-7) */
    float       aq_ppm;         /* Concentración equivalente Calidad de Aire (MQ-135) */
    float       temp_c;         /* Temperatura ambiente en °C (BME280) */
    float       hum_pct;        /* Humedad relativa en % (BME280) */
    float       press_hpa;      /* Presión atmosférica en hPa (BME280) */
    sys_state_t state;          /* Estado actual de la FSM */
    bool        dip_audio_en;   /* Estado físico DIP1: true = audio advertencia habilitado */
    bool        dip_low_power;  /* Estado físico DIP2: true = modo SLEEP WFI activo */
    bool        warn_muted;     /* Flag de silencio temporal para advertencias leves */
    uint8_t     fault_code;     /* Código de diagnóstico en estado FALLA (1=BME, 2=ADC, 3=EEP) */
} sys_telemetry_t;

#endif /* INC_APP_TYPES_H_ */
