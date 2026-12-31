#ifndef SYSTICK_H_
#define SYSTICK_H_

#include <stdint.h>

void sysTickInit(void);
uint32_t millis(void);
void delay(uint32_t ms);


#endif /* SYSTICK_H_ */
