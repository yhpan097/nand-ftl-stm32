#ifndef CRC_H_
#define CRC_H_

#include <stdint.h>

void crcInit(void);
uint32_t crcHw(const uint8_t *data, uint32_t len);   // len must be a multiple of 4

#endif /* CRC_H_ */
