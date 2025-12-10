#ifndef I2C_H_
#define I2C_H_

#include "S32K144.h"
void LPI2C0_Init(void);
void LPI2C0_SendFrame(uint8_t slaveAddr, uint8_t *data, uint8_t length);

#endif