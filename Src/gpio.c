#include "gpio.h"

#define GPIO_PORT_SIZE	0x400

void gpioEnableClock(GPIO_TypeDef* port){
	uint32_t index = ((uint32_t)port - (uint32_t)GPIOA) / GPIO_PORT_SIZE;
	RCC->AHB1ENR |= (0x1U << index);
}

void gpioSetMode(GPIO_TypeDef* port, uint32_t pin, uint32_t mode){
	port->MODER &= ~(0x3U << (pin * 2));
	port->MODER |= mode << (pin * 2);
}

void gpioSetPull(GPIO_TypeDef* port, uint32_t pin, uint32_t pull){
	port->PUPDR &= ~(0x3U << (pin * 2));
	port->PUPDR |= pull << (pin * 2);
}

void gpioWrite(GPIO_TypeDef* port, uint32_t pin, uint32_t value){
	if(value){
		port->BSRR = 0x1U << pin;
	}else{
		port->BSRR = 0x1U << (pin + 16U);
	}
}

void gpioSetOutputType(GPIO_TypeDef* port, uint32_t pin, uint32_t type){
	port->OTYPER = (port->OTYPER & ~(0x1U << pin)) | ((type & 0x1U) << pin);
}

uint32_t gpioRead(GPIO_TypeDef* port, uint32_t pin){
	return port->IDR & (0x1U << pin);
}

void gpioToggle(GPIO_TypeDef* port, uint32_t pin){
	port->ODR ^= (1U << pin);
}
