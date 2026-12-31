#include "stm32f4xx.h"
#include "systick.h"
#include "gpio.h"
#include "button.h"
#include "nand.h"
#include "test.h"
#include "ftl.h"

int main(void)
{
	// Enable the FPU
	SCB->CPACR |= (0xFU << 20);
	__DSB();
	__ISB();

	sysTickInit();
	gpioEnableClock(LED_PORT);
	gpioSetMode(LED_PORT, LED_PIN, GPIO_MODE_OUTPUT);
	buttonInit();
	if(nandInit() != 0) blinkForever(50);

	testRun();
}
