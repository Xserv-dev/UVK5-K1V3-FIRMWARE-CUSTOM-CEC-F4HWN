#ifndef APP_AUDIO_RX_H
#define APP_AUDIO_RX_H

#include "type.h"

#define AUDIO_RX_OUTPUT_MAX 104u

bool AUDIO_RX_Start(uint8_t vfo);
void AUDIO_RX_Stop(void);
uint16_t AUDIO_RX_Read(uint16_t *samples, uint16_t capacity);
bool AUDIO_RX_Active(void);

#endif
