#include <string.h>
#include "stm32f4xx.h"
#include "crc.h"

void crcInit(void){
	RCC->AHB1ENR |= RCC_AHB1ENR_CRCEN;
}

uint32_t crcHw(const uint8_t *data, uint32_t len){
	CRC->CR = CRC_CR_RESET;
	for(uint32_t i = 0; i < len; i += 4){
		uint32_t w;
		memcpy(&w, &data[i], 4);
		CRC->DR = __RBIT(w);
	}
	return ~(__RBIT(CRC->DR));
}
