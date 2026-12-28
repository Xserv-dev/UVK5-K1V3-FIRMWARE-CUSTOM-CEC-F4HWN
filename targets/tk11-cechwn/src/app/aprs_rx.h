#ifndef APP_APRS_RX_H
#define APP_APRS_RX_H

#include "driver/keyboard.h"
#include "type.h"

bool APRS_RX_Start(void);
void APRS_RX_Stop(void);
void APRS_RX_Update(void);
void APRS_RX_HandleKey(KEY_Code_t key, KEY_State_t event);
void APRS_RX_Render(void);
bool APRS_RX_Active(void);
bool APRS_RX_TakeDirty(void);

#endif
