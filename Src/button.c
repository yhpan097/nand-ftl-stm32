#include "stm32f4xx.h"
#include "button.h"
#include "gpio.h"
#include "systick.h"

#define BUTTON_PORT     GPIOA
#define BUTTON_PIN      8U
#define DEBOUNCE_MS     20U

static volatile uint32_t s_edgePending = 0;
static volatile uint32_t s_edgeTime    = 0;

volatile uint32_t g_buttonIrqCount = 0;

void buttonInit(void){
    gpioEnableClock(BUTTON_PORT);
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;

    gpioSetMode(BUTTON_PORT, BUTTON_PIN, GPIO_MODE_INPUT);
    gpioSetPull(BUTTON_PORT, BUTTON_PIN, GPIO_PULL_UP);

    SYSCFG->EXTICR[2] &= ~SYSCFG_EXTICR3_EXTI8;
    SYSCFG->EXTICR[2] |=  SYSCFG_EXTICR3_EXTI8_PA;
    EXTI->FTSR |= EXTI_FTSR_TR8;

    EXTI->IMR |= EXTI_IMR_MR8;

    EXTI->PR = EXTI_PR_PR8;

    NVIC_EnableIRQ(EXTI9_5_IRQn);
}

uint32_t buttonPressed(void){
    if (!s_edgePending) {
        return 0;
    }
    if (millis() - s_edgeTime < DEBOUNCE_MS) {
        return 0;
    }

    uint32_t pressed = (gpioRead(BUTTON_PORT, BUTTON_PIN) == 0U);

    s_edgePending = 0;
    EXTI->PR   = EXTI_PR_PR8;
    EXTI->IMR |= EXTI_IMR_MR8;

    return pressed;
}

void EXTI9_5_IRQHandler(void){
    if (EXTI->PR & EXTI_PR_PR8) {
        EXTI->PR   = EXTI_PR_PR8;
        EXTI->IMR &= ~EXTI_IMR_MR8;
        s_edgeTime    = millis();
        s_edgePending = 1;
        g_buttonIrqCount++;
    }
}
