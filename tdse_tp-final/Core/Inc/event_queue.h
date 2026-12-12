#ifndef INC_EVENT_QUEUE_H_
#define INC_EVENT_QUEUE_H_

#include "app_types.h"

#define EVENT_QUEUE_SIZE    32

void        EventQueue_Init(void);
bool        EventQueue_Push(sys_event_t ev);
sys_event_t EventQueue_Pop(void);
bool        EventQueue_IsEmpty(void);

#endif /* INC_EVENT_QUEUE_H_ */
