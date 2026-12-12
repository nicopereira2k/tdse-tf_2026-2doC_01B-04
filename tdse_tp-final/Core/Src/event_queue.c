#include "event_queue.h"
#include "stm32f1xx_hal.h"

static sys_event_t queue_buf[EVENT_QUEUE_SIZE];
static volatile uint8_t head  = 0;
static volatile uint8_t tail  = 0;
static volatile uint8_t count = 0;

void EventQueue_Init(void) {
    __disable_irq();
    head  = 0;
    tail  = 0;
    count = 0;
    __enable_irq();
}

bool EventQueue_Push(sys_event_t ev) {
    if (ev == EV_NONE) {
        return false;
    }

    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    if (count >= EVENT_QUEUE_SIZE) {
        /* Si la cola está llena, solo sobrescribe si entra un fallo crítico */
        if (ev == EV_HW_FAULT) {
            tail = (uint8_t)((tail + 1U) % EVENT_QUEUE_SIZE);
            count--;
        } else {
            if (!primask) { __enable_irq(); }
            return false;
        }
    }

    queue_buf[head] = ev;
    head = (uint8_t)((head + 1U) % EVENT_QUEUE_SIZE);
    count++;

    if (!primask) { __enable_irq(); }
    return true;
}

sys_event_t EventQueue_Pop(void) {
    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    if (count == 0U) {
        if (!primask) { __enable_irq(); }
        return EV_NONE;
    }

    sys_event_t ev = queue_buf[tail];
    tail = (uint8_t)((tail + 1U) % EVENT_QUEUE_SIZE);
    count--;

    if (!primask) { __enable_irq(); }
    return ev;
}

bool EventQueue_IsEmpty(void) {
    return (count == 0U);
}
