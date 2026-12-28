#ifndef APP_SSTV_RX_H
#define APP_SSTV_RX_H

#include "driver/keyboard.h"
#include "type.h"

bool SSTV_RX_Start(void);
void SSTV_RX_Stop(void);
void SSTV_RX_Update(void);
void SSTV_RX_HandleKey(KEY_Code_t key, KEY_State_t event);
void SSTV_RX_Render(void);
bool SSTV_RX_Active(void);
bool SSTV_RX_TakeDirty(void);

#endif
