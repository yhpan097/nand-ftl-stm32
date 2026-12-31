#ifndef TEST_H_
#define TEST_H_

#include "stm32f4xx.h"

/*
// Mode 1: Basic read and write
// Mode 2: GC
// Mode 3: power off recovery
// Mode 4: Halfway writing simulation
// Mode 5: Sudden power off recovery
*/
#define TEST_MODE	2

#define LED_PORT	GPIOA
#define LED_PIN		5

void blinkForever(uint32_t ms);
void testRun(void);

#endif /* TEST_H_ */
