#include "app_fsm.h"
#include "hal_sensors.h"
#include "hal_actuators.h"
#include "event_queue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lcd_i2c.h"

static sys_config_t    sys_cfg;
static sys_config_t    edit_cfg;
static sys_telemetry_t sys_telem;

static uint8_t  setup_step      = 0;
static uint8_t  display_page    = 0;
static uint16_t telem_sec_count = 0;

/* ==========================================================================
 * PROCESAMIENTO DE COMANDOS REMOTOS (BLUETOOTH HM-10 Y TERMINAL CUBEIDE)
 * ========================================================================== */
static void AppFSM_HandleCommand(const char *cmd) {
    char reply[96];

    if (strcmp(cmd, "GET?") == 0) {
        snprintf(reply, sizeof(reply),
                 "CFG -> CO_EMERG:%u ppm | AQ_WARN:%u ppm | PERIOD:%u s | R0_135:%.2f | R0_7:%.2f",
                 sys_cfg.co_emerg_ppm, sys_cfg.aq_warn_ppm, sys_cfg.telem_period_s,
                 sys_cfg.r0_mq135, sys_cfg.r0_mq7);
        Actuators_SendMessage(reply);
    }
    else if (strncmp(cmd, "SET_CO=", 7) == 0) {
        int val = atoi(cmd + 7);
        if (val >= 20 && val <= 300) {
            sys_cfg.co_emerg_ppm = (uint16_t)val;
            if (Actuators_SaveConfigEEPROM(&sys_cfg)) {
                Actuators_SendMessage("OK: CO_EMERG SAVED TO EEPROM");
                Actuators_BeepShort();
            } else {
                EventQueue_Push(EV_HW_FAULT);
            }
        } else {
            Actuators_SendMessage("ERR: RANGE 20..300");
        }
    }
    else if (strncmp(cmd, "SET_AQ=", 7) == 0) {
        int val = atoi(cmd + 7);
        if (val >= 100 && val <= 1500) {
            sys_cfg.aq_warn_ppm = (uint16_t)val;
            if (Actuators_SaveConfigEEPROM(&sys_cfg)) {
                Actuators_SendMessage("OK: AQ_WARN SAVED TO EEPROM");
                Actuators_BeepShort();
            } else {
                EventQueue_Push(EV_HW_FAULT);
            }
        } else {
            Actuators_SendMessage("ERR: RANGE 100..1500");
        }
    }
    else if (strncmp(cmd, "SET_T=", 6) == 0) {
        int val = atoi(cmd + 6);
        if (val >= 1 && val <= 60) {
            sys_cfg.telem_period_s = (uint16_t)val;
            if (Actuators_SaveConfigEEPROM(&sys_cfg)) {
                Actuators_SendMessage("OK: PERIOD SAVED TO EEPROM");
                Actuators_BeepShort();
            } else {
                EventQueue_Push(EV_HW_FAULT);
            }
        } else {
            Actuators_SendMessage("ERR: RANGE 1..60");
        }
    }
    else if (strcmp(cmd, "CAL_R0") == 0) {
        Sensors_CalibrateCleanAir(&sys_cfg);
        if (Actuators_SaveConfigEEPROM(&sys_cfg)) {
            Actuators_SendMessage("OK: CLEAN AIR R0 CALIBRATED & SAVED");
            Actuators_BeepShort();
        } else {
            EventQueue_Push(EV_HW_FAULT);
        }
    }
    else {
        Actuators_SendMessage("CMD? USE: GET? | SET_CO=50 | SET_AQ=300 | SET_T=2 | CAL_R0");
    }
}

/* ==========================================================================
 * EVALUACIÓN DE UMBRALES Y SEGURIDAD DE GASES
 * ========================================================================== */
static void AppFSM_EvaluateThresholds(void) {
    if (sys_telem.state == SYS_STATE_SETUP || sys_telem.state == SYS_STATE_FALLA) {
        return;
    }

    /* Prioridad máxima: Monóxido de Carbono (CO) */
    if (sys_telem.co_ppm >= (float)sys_cfg.co_emerg_ppm) {
        sys_telem.state      = SYS_STATE_EMERGENCIA_CO;
        sys_telem.warn_muted = false; /* Anula cualquier silencio previo */
    }
    else if (sys_telem.state == SYS_STATE_EMERGENCIA_CO) {
        /* Histéresis del 10 % para salir de emergencia */
        if (sys_telem.co_ppm < ((float)sys_cfg.co_emerg_ppm * 0.9f)) {
            sys_telem.state = SYS_STATE_NORMAL;
        }
    }

    /* Rearmar silencio de advertencia de aire cuando baja del umbral */
    if (sys_telem.aq_ppm < ((float)sys_cfg.aq_warn_ppm * 0.9f)) {
        sys_telem.warn_muted = false;
    }
}

/* ==========================================================================
 * ACTUALIZACIÓN DE PANTALLA LCD
 * ========================================================================== */
static void AppFSM_UpdateDisplay(void) {
    char l0[32], l1[32];

    switch (sys_telem.state) {
        case SYS_STATE_NORMAL:
            if (display_page == 0U) {
                /* Página 1: Gases y Temperatura */
                snprintf(l0, sizeof(l0), "CO:%4.0f AQ:%4.0f", sys_telem.co_ppm, sys_telem.aq_ppm);
                snprintf(l1, sizeof(l1), "T:%4.1fC  H:%3.0f%%", sys_telem.temp_c, sys_telem.hum_pct);
            } else if (display_page == 1U) {
                /* Página 2: Clima completo */
                snprintf(l0, sizeof(l0), "T:%4.1fC  H:%3.0f%%", sys_telem.temp_c, sys_telem.hum_pct);
                snprintf(l1, sizeof(l1), "Pres:%6.1f hPa", sys_telem.press_hpa);
            } else {
                /* Página 3: Umbrales configurados */
                snprintf(l0, sizeof(l0), "U.CO:%3u U.AQ:%3u", sys_cfg.co_emerg_ppm, sys_cfg.aq_warn_ppm);
                snprintf(l1, sizeof(l1), "BLE:%2us AUD:%s", sys_cfg.telem_period_s, sys_telem.dip_audio_en ? "ON " : "OFF");
            }
            break;

        case SYS_STATE_SETUP:
            if (setup_step == 1U) {
                snprintf(l0, sizeof(l0), "SETUP 1/4: AQ   ");
                snprintf(l1, sizeof(l1), "Umbral: %4u ppm", edit_cfg.aq_warn_ppm);
            } else if (setup_step == 2U) {
                snprintf(l0, sizeof(l0), "SETUP 2/4: CO   ");
                snprintf(l1, sizeof(l1), "Emerg:  %4u ppm", edit_cfg.co_emerg_ppm);
            } else if (setup_step == 3U) {
                snprintf(l0, sizeof(l0), "SETUP 3/4: CAL  ");
                snprintf(l1, sizeof(l1), "UP=Calibrar R0  ");
            } else {
                snprintf(l0, sizeof(l0), "SETUP 4/4: BLE  ");
                snprintf(l1, sizeof(l1), "Periodo: %2u seg ", edit_cfg.telem_period_s);
            }
            break;

        case SYS_STATE_EMERGENCIA_CO:
            snprintf(l0, sizeof(l0), "!! PELIGRO CO !!");
            snprintf(l1, sizeof(l1), "CO: %5.1f ppm   ", sys_telem.co_ppm);
            break;

        case SYS_STATE_FALLA:
        default:
            snprintf(l0, sizeof(l0), "FALLA HARDWARE  ");
            snprintf(l1, sizeof(l1), "Codigo Err: %u   ", sys_telem.fault_code);
            break;
    }

    LCD_PrintLine(0, l0);
    LCD_PrintLine(1, l1);
}

/* ==========================================================================
 * INICIALIZACIÓN Y DESPACHADOR PRINCIPAL DE EVENTOS
 * ========================================================================== */
void AppFSM_Init(void) {
    memset(&sys_telem, 0, sizeof(sys_telemetry_t));
    sys_telem.state = SYS_STATE_NORMAL;

    Actuators_Init(&sys_cfg);

    LCD_Init();
    LCD_PrintLine(0, "ESTACION AIRE/CO");
    LCD_PrintLine(1, "Iniciando...    ");

    if (!Sensors_Init()) {
        sys_telem.state      = SYS_STATE_FALLA;
        sys_telem.fault_code = 1U;
        AppFSM_UpdateDisplay();
        Actuators_SendMessage("FAULT: BME280 NOT DETECTED ON I2C1 (0x76/0x77)");
    } else {
        AppFSM_UpdateDisplay();
        Actuators_SendMessage("SYSTEM READY - ESTACION AIRE/CO");
    }
}

void AppFSM_Dispatch(sys_event_t ev) {
    char msg[80];

    switch (ev) {
        case EV_TICK_10MS:
            Sensors_ScanInputs10ms(&sys_telem);
            Actuators_UpdateIndicators10ms(&sys_telem, &sys_cfg);
            break;

        case EV_SAMPLE_TIMER:
            if (sys_telem.state != SYS_STATE_FALLA) {
                Sensors_TriggerSampling();
            }
            break;

        case EV_TELEMETRY_TIMER:
            telem_sec_count++;
            if (telem_sec_count >= sys_cfg.telem_period_s) {
                telem_sec_count = 0;
                Actuators_SendTelemetry(&sys_telem, &sys_cfg);
            }
            AppFSM_UpdateDisplay();
            break;

        case EV_ADC_READY:
            Sensors_ProcessADC(&sys_cfg, &sys_telem);
            AppFSM_EvaluateThresholds();
            break;

        case EV_BME_READY:
            Sensors_ProcessBME280(&sys_telem);
            break;

        case EV_BTN_MENU_LONG:
            if (sys_telem.state == SYS_STATE_NORMAL) {
                edit_cfg        = sys_cfg;
                setup_step      = 1;
                sys_telem.state = SYS_STATE_SETUP;
                Actuators_BeepShort();
                snprintf(msg, sizeof(msg), "SETUP [1/4] AQ_WARN: %u ppm (BTN_UP=+50)", edit_cfg.aq_warn_ppm);
                Actuators_SendMessage(msg);
                AppFSM_UpdateDisplay();
            }
            break;

        case EV_BTN_MENU_SHORT:
            if (sys_telem.state == SYS_STATE_NORMAL) {
                display_page = (uint8_t)((display_page + 1U) % 3U);
                Actuators_BeepShort();
                AppFSM_UpdateDisplay();
            }
            else if (sys_telem.state == SYS_STATE_SETUP) {
                setup_step++;
                Actuators_BeepShort();
                if (setup_step == 2) {
                    snprintf(msg, sizeof(msg), "SETUP [2/4] CO_EMERG: %u ppm (BTN_UP=+10)", edit_cfg.co_emerg_ppm);
                    Actuators_SendMessage(msg);
                } else if (setup_step == 3) {
                    Actuators_SendMessage("SETUP [3/4] CAL_R0 AIRE LIMPIO (BTN_UP=CALIBRAR)");
                } else if (setup_step == 4) {
                    snprintf(msg, sizeof(msg), "SETUP [4/4] PERIODO BLE: %u s (BTN_UP=CAMBIAR)", edit_cfg.telem_period_s);
                    Actuators_SendMessage(msg);
                } else {
                    /* Guardar en EEPROM MEM256KI2C y volver a NORMAL */
                    sys_cfg = edit_cfg;
                    if (Actuators_SaveConfigEEPROM(&sys_cfg)) {
                        Actuators_SendMessage("SETUP GUARDADO EN MEM256KI2C");
                    } else {
                        sys_telem.state      = SYS_STATE_FALLA;
                        sys_telem.fault_code = 3U;
                        AppFSM_UpdateDisplay();
                        break;
                    }
                    sys_telem.state = SYS_STATE_NORMAL;
                }
                AppFSM_UpdateDisplay();
            }
            break;

        case EV_BTN_UP_SHORT:
            if (sys_telem.state == SYS_STATE_NORMAL) {
                Actuators_SendTelemetry(&sys_telem, &sys_cfg);
                Actuators_BeepShort();
                AppFSM_UpdateDisplay();
            }
            else if (sys_telem.state == SYS_STATE_SETUP) {
                Actuators_BeepShort();
                if (setup_step == 1) {
                    edit_cfg.aq_warn_ppm = (edit_cfg.aq_warn_ppm >= 1000U) ? 100U : (uint16_t)(edit_cfg.aq_warn_ppm + 50U);
                    snprintf(msg, sizeof(msg), "AQ_WARN = %u ppm", edit_cfg.aq_warn_ppm);
                    Actuators_SendMessage(msg);
                } else if (setup_step == 2) {
                    edit_cfg.co_emerg_ppm = (edit_cfg.co_emerg_ppm >= 200U) ? 30U : (uint16_t)(edit_cfg.co_emerg_ppm + 10U);
                    snprintf(msg, sizeof(msg), "CO_EMERG = %u ppm", edit_cfg.co_emerg_ppm);
                    Actuators_SendMessage(msg);
                } else if (setup_step == 3) {
                    Sensors_CalibrateCleanAir(&edit_cfg);
                    Actuators_SendMessage("R0 CALIBRADO (PRESIONE MENU PARA GUARDAR)");
                } else if (setup_step == 4) {
                    if (edit_cfg.telem_period_s == 1U)      edit_cfg.telem_period_s = 2U;
                    else if (edit_cfg.telem_period_s == 2U) edit_cfg.telem_period_s = 5U;
                    else if (edit_cfg.telem_period_s == 5U) edit_cfg.telem_period_s = 10U;
                    else                                    edit_cfg.telem_period_s = 1U;
                    snprintf(msg, sizeof(msg), "PERIODO BLE = %u s", edit_cfg.telem_period_s);
                    Actuators_SendMessage(msg);
                }
                AppFSM_UpdateDisplay();
            }
            break;

        case EV_BTN_MUTE_SHORT:
            if (sys_telem.state == SYS_STATE_NORMAL) {
                sys_telem.warn_muted = true;
                Actuators_BeepShort();
                AppFSM_UpdateDisplay();
            }
            else if (sys_telem.state == SYS_STATE_SETUP) {
                sys_telem.state = SYS_STATE_NORMAL;
                Actuators_SendMessage("SETUP CANCELADO");
                Actuators_BeepShort();
                AppFSM_UpdateDisplay();
            }
            /* En SYS_STATE_EMERGENCIA_CO se ignora deliberadamente por seguridad */
            break;

        case EV_CMD_READY:
            AppFSM_HandleCommand(Sensors_GetLastCommand());
            AppFSM_UpdateDisplay();
            break;

        case EV_HW_FAULT:
            sys_telem.state      = SYS_STATE_FALLA;
            sys_telem.fault_code = 2U;
            AppFSM_UpdateDisplay();
            break;

        default:
            break;
    }
}

const sys_telemetry_t* AppFSM_GetTelemetry(void) {
    return &sys_telem;
}

const sys_config_t* AppFSM_GetConfig(void) {
    return &sys_cfg;
}
