#include "systick.h"
#include "stm32f4xx.h"

volatile uint32_t ticks = 0;

void sysTickInit(void){
	SysTick->LOAD = 16000U - 1U;
	SysTick->VAL = 0;
	SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}

void SysTick_Handler(void){
	ticks++;
}

uint32_t millis(void){
	return ticks;
}

void delay(uint32_t ms){
	uint32_t now = millis();
	while(millis() - now < ms){}
}
