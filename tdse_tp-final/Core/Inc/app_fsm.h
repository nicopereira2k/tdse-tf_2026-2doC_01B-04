#ifndef INC_APP_FSM_H_
#define INC_APP_FSM_H_

#include "app_types.h"

void AppFSM_Init(void);
void AppFSM_Dispatch(sys_event_t ev);
const sys_telemetry_t* AppFSM_GetTelemetry(void);
const sys_config_t*    AppFSM_GetConfig(void);

#endif /* INC_APP_FSM_H_ */
