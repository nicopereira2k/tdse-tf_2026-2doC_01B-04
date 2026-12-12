<img width="762" height="292" alt="552850374-f4169b6a-832d-42a4-a46d-fa6cc8cc8f36" src="https://github.com/user-attachments/assets/3d29fd43-1374-4c57-a8d7-1c4288e9907d" />

# **Estación de Monitoreo de Calidad de Aire, Clima y CO (EMAC-CO) - INFORME FINAL**

**Autor:** Nicolás Manuel Pereira 
**Padron:** 105269
**Fecha:** 2do cuatrimestre 2026

---

## 0.1 Objetivo del Trabajo

El objetivo de este trabajo es diseñar e implementar un sistema embebido autónomo de monitoreo ambiental y detección temprana de gases peligrosos, capaz de supervisar de manera continua la concentración de monóxido de carbono (CO), la calidad general del aire (AQ) y las variables climáticas ambientales (temperatura, humedad relativa y presión atmosférica).

El sistema gestiona cuatro estados operativos bien definidos y proporciona señalización local (display LCD 16x2, LEDs de estado y alarma sonora mediante buzzer) junto con telemetría remota:

*   **Modo NORMAL:** monitoreo continuo dentro de parámetros seguros, con visualización rotativa en tres páginas del LCD y encendido del LED verde.
*   **Modo ADVERTENCIA:** superación del umbral configurado de calidad del aire, activando el LED amarillo y una alerta sonora intermitente silenciable por el usuario (`BTN_MUTE`).
*   **Modo ALARMA:** superación del umbral crítico de monóxido de carbono, disparando el LED rojo intermitente, alarma sonora continua de alta prioridad y envío inmediato de alerta telemétrica.
*   **Modo SETUP y Modo FALLA:** menú interactivo local para configurar umbrales, período de telemetría y calibración de resistencia base (R0) en EEPROM externa, además de un estado de protección ante fallas de hardware o sensores desconectados.

Como resultado esperado se obtiene un prototipo funcional basado en arquitectura Bare Metal Event-Triggered con código estrictamente no bloqueante, adquisición analógica mediante ADC con DMA, bus I2C compartido para sensores/display/memoria y comunicación serie dual por Bluetooth y USB.

---

## 0.2 Motivaciones

La exposición prolongada a bajas concentraciones de monóxido de carbono o a ambientes interiores mal ventilados con acumulación de gases contaminantes representa un riesgo crítico para la salud, dado que el es un gas incoloro e inodoro altamente tóxico producto de la combustión incompleta en calefactores, calderas, cocinas o motores en espacios cerrados.

Entre las principales problemáticas que aborda este sistema se destacan:

*   **Detección temprana de intoxicación por CO: permite alertar de manera inmediata mediante señales acústicas, visuales y remotas antes de alcanzar niveles letales en hogares, laboratorios o talleres.
*   **Control de calidad ambiental y confort térmico: el seguimiento simultáneo de AQ, temperatura, humedad y presión facilita la gestión de ventilación en espacios cerrados (aulas, oficinas o viviendas).
*   **Trazabilidad y registro remoto: la transmisión periódica de tramas estructuradas vía Bluetooth (`HM-10`) y consola USB permite registrar historiales ambientales y auditar eventos de alarma sin necesidad de supervisión presencial constante.
En este contexto, contar con una estación de monitoreo embebida de bajo consumo, configurable y con almacenamiento no volátil brinda una solución confiable y escalable para la seguridad ambiental en interiores.

---

## 1. Hardware Obligatorio & Adicional

El sistema se basa en la placa de desarrollo STM32 y diversos periféricos analógicos y digitales para censado, almacenamiento, interfaz y actuación:

**Hardware Obligatorio:**
*   **Placa de desarrollo:** NUCLEO-F103RB (ARM Cortex-M3 a 72 MHz).
*   **Interfaz de usuario visual:** Display LCD 16x2 alfanumérico con adaptador I2C (`PCF8574`), conectado al bus `I2C1` (`PB8` SCL / `PB9` SDA) con resistencias pull-up externas de 4.7K y capacitor de desacople de 100nF.
*   **Interfaz de usuario física:**
    *   3 botones pulsadores con pull-up interno (activos en bajo hacia `GND`):** `BTN_MENU` (`PC0`), `BTN_UP` (`PC1`) y `BTN_MUTE` (`PC2`).
    *   2 interruptores DIP con pull-down interno:** `DIP1` (`PC3` para modo diagnóstico) y `DIP2` (`PC4` para habilitación de modo bajo consumo).

##Hardware Adicional:##
*   **Sensores Analógicos (Gases):**
    *   Sensor MQ-7 conectado a `PA0` (`ADC1_IN0`) para medición de concentración de Monóxido de Carbono (CO en ppm).
    *   Sensor MQ-135 conectado a `PA1` (`ADC1_IN1`) para medición de Calidad del Aire (AQ en ppm).
*   **Sensor Digital Ambiental:** Módulo BME280 conectado al bus `I2C1` (dirección `0x76` / `0x77`) para medición de temperatura (C°), humedad relativa (%) y presión atmosférica (hPa).
*   **Memoria No Volátil:** Memoria EEPROM externa 24LC256 (`MEM256KI2C`) conectada al bus `I2C1` para persistencia de umbrales, período de envío y calibración R0.
*   **Módulo de Comunicación Remota:** Módulo Bluetooth Low Energy HM-10 conectado a `USART1` (`PA9` TX / `PA10` RX) a 9600 bps, complementado con consola serie USB en `USART2` (`PA2` / `PA3`).
*   **Actuadores Visuales y Sonoros:**
    *   3 LEDs de estado: Verde (`PB0`), Amarillo (`PB1`) y Rojo (`PB2`).
    *   1 Buzzer activo (`PB10`) para alertas sonoras diferenciadas por prioridad.

---

## 2. Programación Obligatoria & Adicional

El firmware del sistema se desarrolló como código Bare Metal Event-Triggered, estructurado en capas modulares (`event_queue`, `app_fsm`, `hal_sensors`, `hal_actuators`, `lcd_i2c`) sin llamadas bloqueantes en el lazo principal:

**Programación Obligatoria:**
*   **Máquinas de Estados Finitos (FSM) y Cola de Eventos:** Arquitectura impulsada por eventos (`EV_TICK_10MS`, `EV_SAMPLE_TIMER`, `EV_TELEMETRY_TIMER`, `EV_ADC_READY`, `EV_BME_READY`, eventos de botones y `EV_HW_FAULT`) almacenados en una cola circular protegida por secciones críticas (`__disable_irq()`).
*   **GPIO:** Lectura de pulsadores con antirrebote por software cada 10 ms y detección de pulsación corta vs. pulsación prolongada (2 s), lectura de DIP switches y control no bloqueante de LEDs y buzzer.
*   **Soft RTC (SysTick):** Base de tiempos de 1 ms (`HAL_SYSTICK_Callback`) que genera los disparos periódicos de escaneo de entradas (10 ms), muestreo de sensores (250 ms) y telemetría/refresco de pantalla (1 s).

**Programación Adicional:
*   **ADC con DMA:** Conversión multicanal (`ADC1_IN0` y `ADC1_IN1`) transferida automáticamente a memoria mediante `DMA1 Channel 1` en modo no bloqueante (`HAL_ADC_Start_DMA`), disparando `EV_ADC_READY` en `HAL_ADC_ConvCpltCallback`.
*   **I2C (Inter-Integrated Circuit):** Bus compartido a 100 kHz (`I2C1`) con lectura asíncrona por interrupciones (`HAL_I2C_Mem_Read_IT`) para el sensor BME280, control del display LCD vía PCF8574 y lectura/escritura con validación de checksum en la EEPROM 24LC256.
*   **USART1 y USART2 por Interrupciones:** Transmisión no bloqueante (`HAL_UART_Transmit_IT`) de tramas de telemetría `$AIR,CO:...,AQ:...,T:...,H:...,P:...,ST:...` hacia el módulo Bluetooth HM-10 y la terminal USB, junto con recepción de comandos remotos por interrupción (`HAL_UART_Receive_IT`).

---

## 3. Pruebas de Integración

En esta sección se detalla la prueba de integración final, validando el correcto funcionamiento conjunto de todos los módulos del firmware y periféricos del hardware según los casos de uso definidos (monitoreo normal, disparo de advertencia por AQ, disparo de alarma crítica por CO, configuración en `SETUP` con persistencia en EEPROM y detección de fallas de hardware).

Link al Video:
[A COMPLETAR: enlace al video de demostración acá]

---

## 4. Esquema Eléctrico y Vistas de Cableado

A continuación se presenta el conexionado final de los componentes del sistema.

**Esquema Eléctrico:**

<img width="727" height="673" alt="conexion electrica proyecto embebidos" src="https://github.com/user-attachments/assets/00533ce1-0fcf-4606-893c-04a51b70f924" />

**Vista de Cableado (Prototipo Físico):**

<img width="3124" height="2574" alt="P_20261212_010714_1" src="https://github.com/user-attachments/assets/abb562d0-2233-4c23-894b-1022464f8f41" />

---

## 5. Descripción del Comportamiento

El comportamiento del sistema es gestionado por una Máquina de Estados Finitos (FSM) centralizada en `app_fsm.c` que coordina la adquisición, evaluación de umbrales, interfaz de usuario y comunicaciones:

*   **Modo NORMAL (`SYS_STATE_NORMAL`):** Estado inicial tras validar el hardware. Cada 250 ms se disparan las lecturas del ADC (MQ-7 y MQ-135) y del BME280. Con cada muestra nueva se recalculan las resistencias Rs y las concentraciones en ppm. El LED verde permanece encendido y el usuario puede alternar entre las 3 páginas del LCD mediante pulsación corta de `BTN_MENU` (Página 1: `CO` y `AQ`; Página 2: `T`, `H` y `Pres`; Página 3: umbrales activos, período BLE y estado de audio).
*   **Modo ADVERTENCIA (`SYS_STATE_ADVERTENCIA`):** Se activa cuando AQ supera su umbral (y CO permanece por debajo de su límite crítico). Se enciende el LED amarillo y se emite un patrón sonoro intermitente cada 2 segundos, el cual puede silenciarse manualmente presionando `BTN_MUTE`.
*   **Modo ALARMA (`SYS_STATE_ALARMA`):** Se activa de forma prioritaria cuando CO supera su umbral. Se enciende el LED rojo de manera intermitente, se activa el buzzer de forma continua, se fuerza el envío inmediato de una trama de alerta por Bluetooth/USB y se muestra el aviso crítico en el LCD.
*   **Modo SETUP (`SYS_STATE_SETUP`):** Se accede manteniendo presionado `BTN_MENU` durante 2 segundos. Permite recorrer 4 pantallas secuenciales (`1/4` Umbral AQ, `2/4` Umbral CO, `3/4` Período de telemetría en segundos y `4/4` Calibración de R0 en aire limpio), modificando valores con `BTN_UP`, confirmando y guardando en EEPROM al finalizar el paso `4/4`, o cancelando sin guardar mediante `BTN_MUTE`.
*   **Modo FALLA (`SYS_STATE_FALLA`):** Se ingresa automáticamente si el sensor BME280 no responde en el bus `I2C1` durante el arranque o si ocurre un error de comunicación con la EEPROM externa, indicando el código de error específico en pantalla (`Err: 1` BME280, `Err: 3` EEPROM).

### 5.1 Diagrama de Estados (Statechart)

El siguiente diagrama representa la Máquina de Estados Finitos (FSM) principal de la estación de monitoreo.

```mermaid
stateDiagram-v2
    direction LR
    [*] --> MODO_NORMAL : Power ON / AppFSM_Init()
    state MODO_NORMAL {
        direction TB
        [*] --> MONITOREO_ACTIVO
        
        MONITOREO_ACTIVO : MONITOREO_ACTIVO
        MONITOREO_ACTIVO : entry / Actuators_UpdateIndicators10ms(VERDE, true)
        MONITOREO_ACTIVO : entry / Actuators_UpdateIndicators10ms(ROJO, false)
        MONITOREO_ACTIVO : do / Sensors_TriggerSampling() y Evaluar umbrales CO/AQ
    }
    state MODO_SETUP {
        direction TB
        [*] --> MENU_CONFIG
        
        MENU_CONFIG : MENU_CONFIG
        MENU_CONFIG : entry / Actuators_UpdateIndicators10ms(VERDE, false)
        MENU_CONFIG : do / Interfaz de configuración en LCD (Pasos 1/4 a 4/4)
    }
    state MODO_FALLA {
        direction TB
        [*] --> EMERGENCIA
        
        EMERGENCIA : EMERGENCIA
        EMERGENCIA : entry / Actuators_UpdateIndicators10ms(ROJO, true)
        EMERGENCIA : entry / Actuators_UpdateIndicators10ms(BUZZER, true)
        EMERGENCIA : do / AppFSM_UpdateDisplay(FAULT_CODE)
        EMERGENCIA : exit / Actuators_UpdateIndicators10ms(ROJO, false)
        EMERGENCIA : exit / Actuators_UpdateIndicators10ms(BUZZER, false)
    }
    MODO_NORMAL --> MODO_SETUP  : EV_BTN_MENU_LONG / Guardar estado previo
    MODO_SETUP  --> MODO_NORMAL : EV_BTN_MENU_SHORT [paso == 4/4] / Guardar en EEPROM
    MODO_SETUP  --> MODO_NORMAL : EV_BTN_MUTE_SHORT / Descartar cambios
    MODO_NORMAL --> MODO_FALLA  : [EV_HW_FAULT || co_ppm >= umbral_co]
    MODO_SETUP  --> MODO_FALLA  : [EV_HW_FAULT]
    MODO_FALLA  --> MODO_NORMAL : [co_ppm < umbral_co && sensores_ok]
```
<p align="center"><em>Figura 5.1: Diagrama de estados (Statechart) del EMAC-CO — FSM principal</em></p>

---

##6. Salida (Console & Build Analyzer)

Reporte del uso de memoria generado por STM32CubeIDE tras la compilación del firmware (`tdse_tp-final.elf`).

**Build Analyzer (Tamaños en bytes):**
*  `text` (Código y constantes en Flash): [A COMPLETAR: Pegar tamaño acá] bytes
*  `data` (Variables globales inicializadas): [A COMPLETAR: Pegar tamaño acá] bytes
*  `bss` (Variables globales sin inicializar): [A COMPLETAR: Pegar tamaño acá] bytes

**Regiones de Memoria (STM32F103RBT6):**
*   **RAM:** [A COMPLETAR: Pegar uso en bytes] bytes / 20,480 bytes ( [A COMPLETAR: Pegar %] % )
*   **FLASH:** [A COMPLETAR: Pegar uso en bytes] bytes / 131,072 bytes ( [A COMPLETAR: Pegar %] % )

[A COMPLETAR: Pegar captura del Build Analyzer de STM32CubeIDE acá]

---

##7. Medición de Tiempos (WCET)

Se analizaron los tiempos de ejecución en el peor de los casos (Worst-Case Execution Time, $C_i$) mediante el contador de ciclos de hardware DWT (`DWT->CYCCNT`) del núcleo Cortex-M3 operando a 72MHz (1 ciclo = 13.89ns), verificando que ninguna rutina supere el período base de 10ms del sistema.

| Tarea / Evento |	Tiempo de ejecución WCET |
| :--- | :--- |
| `HAL_SYSTICK_Callback()` |	[A COMPLETAR: Tiempo en µs] |
| `EV_TICK_10MS` (Escaneo botones + LEDs/Buzzer) |	[A COMPLETAR: Tiempo en µs] |
|`EV_SAMPLE_TIMER` (Disparo ADC DMA + I2C BME280 IT) |	[A COMPLETAR: Tiempo en µs] |
| `EV_ADC_READY` + `EV_BME_READY` (Cálculo ppm y compensación)	|	[A COMPLETAR: Tiempo en µs] |
|`EV_TELEMETRY_TIMER` (`LCD_UpdateDisplay` + `SendTelemetry`)	|	[A COMPLETAR: Tiempo en µs] |

---

## 8. Factor de Uso (U)

El factor de uso o utilización de la CPU se calcula a partir de la sumatoria de la relación entre el tiempo de ejecución en el peor de los casos ($C_i$) y el período de ejecución ($T_i$) de cada tarea periódica del sistema:

$$U = \sum \frac{C_i}{T_i} = \frac{C_1}{T_1} + \frac{C_2}{T_2} + \dots + \frac{C_n}{T_n}$$

**Factor de Uso (U) calculado:** [A COMPLETAR: Pegar resultado numérico de U acá] %

---

##9. Medición y Análisis de Consumo##

El sistema dispone de un modo de bajo consumo activable mediante el interruptor `DIP2` (`PC4`), el cual pone al núcleo Cortex-M3 en modo Sleep (`__WFI()`) entre eventos cuando no existen tareas pendientes en la cola. A continuación se detallan las mediciones de corriente del conjunto:

| Condición de Alimentación |	Modo de Trabajo |	Consumo Medido (mA) |	Observaciones |
| :--- | :--- | :--- | :--- |
| 3.3V (Núcleo MCU) |	Normal (`DIP2 = OFF`) |	[A COMPLETAR]	| CPU activa a 72 MHz despachando la cola de eventos. |
| 3.3V (Núcleo MCU) |	Sleep (`DIP2 = ON` / WFI) |	[A COMPLETAR]	| CPU en estado Sleep entre interrupciones de periféricos. |
| 5V (Sistema completo)	Normal (Con calefactores MQ) |	[A COMPLETAR] |	Incluye consumo de calefactores internos MQ-7/MQ-135 (~300 mA) y backlight LCD. |
| 5V (Sistema completo) |	Alarma activa (Buzzer + LEDs) |	[A COMPLETAR] |	Consumo pico durante señalización acústica y luminosa. |

[A COMPLETAR: Pegar capturas del osciloscopio o fotos del multímetro acá]
