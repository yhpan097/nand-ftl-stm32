#ifndef GPIO_H_
#define GPIO_H_

#include "stm32f4xx.h"

typedef enum{
	GPIO_PULL_NONE,
	GPIO_PULL_UP,
	GPIO_PULL_DOWN
}gpio_pull_t;

#define GPIO_MODE_INPUT		0U
#define GPIO_MODE_OUTPUT	1U
#define GPIO_MODE_AF		2U
#define GPIO_MODE_ANALOG	3U

#define GPIO_OTYPE_PP		0U
#define GPIO_OTYPE_OD		1U

void gpioEnableClock(GPIO_TypeDef* port);
void gpioSetMode(GPIO_TypeDef* port, uint32_t pin, uint32_t mode);
void gpioSetPull(GPIO_TypeDef* port, uint32_t pin, uint32_t pull);
void gpioWrite(GPIO_TypeDef* port, uint32_t pin, uint32_t value);
void gpioSetOutputType(GPIO_TypeDef* port, uint32_t pin, uint32_t type);
uint32_t gpioRead(GPIO_TypeDef* port, uint32_t pin);
void gpioToggle(GPIO_TypeDef* port, uint32_t pin);

#endif /* GPIO_H_ */
