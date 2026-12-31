#include <stddef.h>
#include "spi.h"
#include "stm32f4xx.h"
#include "systick.h"

#define SPI_TIMEOUT_MS	10
#define SPI_DMA_TIMEOUT_MS  50

void spi1Init(void){
	// Avoid repeated initialization
	static uint8_t s_Inited = 0;
	if (s_Inited) return;
	s_Inited = 1;

	// Enable clock
	RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
	RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;

	// Set AF mode
	GPIOB->MODER &= ~(GPIO_MODER_MODER3_Msk | GPIO_MODER_MODER4_Msk | GPIO_MODER_MODER5_Msk);
	GPIOB->MODER |= (GPIO_MODER_MODER3_1 | GPIO_MODER_MODER4_1 | GPIO_MODER_MODER5_1);
	// Set AF5(SPI1)
	GPIOB->AFR[0] &= ~(GPIO_AFRL_AFSEL3_Msk | GPIO_AFRL_AFSEL4_Msk | GPIO_AFRL_AFSEL5_Msk);
	GPIOB->AFR[0] |= (0x5UL << GPIO_AFRL_AFSEL3_Pos | 0x5UL << GPIO_AFRL_AFSEL4_Pos | 0x5UL << GPIO_AFRL_AFSEL5_Pos);
	// Set clock speed
	GPIOB->OSPEEDR &= ~(GPIO_OSPEEDR_OSPEED3_Msk | GPIO_OSPEEDR_OSPEED5_Msk);
	GPIOB->OSPEEDR |= (GPIO_OSPEEDR_OSPEED3_0 | GPIO_OSPEEDR_OSPEED5_0);

	SPI1->CR1 = 0;
	SPI1->CR1 |= 0x1UL << SPI_CR1_BR_Pos;			// fPCLK / 4 = 4 MHz
	SPI1->CR1 |= SPI_CR1_SSM | SPI_CR1_SSI;		// CS is driven by software
	SPI1->CR1 |= SPI_CR1_MSTR;

	SPI1->CR1 |= SPI_CR1_SPE;
}

int spiTransfer(uint8_t tx, uint8_t* rx){
	uint32_t start = millis();

	while(!(SPI1->SR & SPI_SR_TXE)){
		if(millis() - start >= SPI_TIMEOUT_MS) return -1;
	}
	SPI1->DR = tx;

	while(!(SPI1->SR & SPI_SR_RXNE)){
		if(millis() - start >= SPI_TIMEOUT_MS) return -1;
	}
	uint8_t data = (uint8_t)SPI1->DR;
	if(rx != NULL){
		*rx = data;
	}

	return 0;
}

int spiWait(void){
	uint32_t start = millis();
	while(SPI1->SR & SPI_SR_BSY){
		if(millis() - start >= SPI_TIMEOUT_MS) return -1;
	}
	return 0;
}

static uint8_t s_DummyTx = 0xFF;
static uint8_t s_DummyRx;

void spiDmaInit(void){
	RCC->AHB1ENR |= RCC_AHB1ENR_DMA2EN;
}

// RX: DMA2 Stream0 Channel3, TX: DMA2 Stream3 Channel3
int spiDmaTransfer(const uint8_t *tx, uint8_t *rx, uint16_t len){
	int err = 0;
	DMA_Stream_TypeDef *rxs = DMA2_Stream0;
	DMA_Stream_TypeDef *txs = DMA2_Stream3;

	__asm volatile ("" ::: "memory");	// Finish CPU writes to tx before DMA reads them

	// 1. Both streams must be disabled before they are configured
	rxs->CR &= ~DMA_SxCR_EN;
	while(rxs->CR & DMA_SxCR_EN){}
	txs->CR &= ~DMA_SxCR_EN;
	while(txs->CR & DMA_SxCR_EN){}

	// 2. Clear flags on stream0 and stream3
	DMA2->LIFCR = 0x0F40003D;

	// 3. RX: SPI -> Memory
	rxs->PAR = (uint32_t)&SPI1->DR;
	rxs->M0AR = (uint32_t)(rx ? rx : &s_DummyRx);
	rxs->NDTR = len;
	rxs->CR = (0x3U << DMA_SxCR_CHSEL_Pos) | (0x0U << DMA_SxCR_DIR_Pos) | (rx ? DMA_SxCR_MINC : 0);

	// 4. TX: Memory -> SPI
	txs->PAR = (uint32_t)&SPI1->DR;
	txs->M0AR = (uint32_t)(tx ? tx : &s_DummyTx);
	txs->NDTR = len;
	txs->CR = (0x3U << DMA_SxCR_CHSEL_Pos) | (0x1U << DMA_SxCR_DIR_Pos) | (tx ? DMA_SxCR_MINC : 0);

	// 5. Start: RX first, so no received byte is lost
	(void)SPI1->DR;	// Clear RXNE
	(void)SPI1->SR;	// Clear OVR
	SPI1->CR2 |= SPI_CR2_RXDMAEN;
	rxs->CR |= DMA_SxCR_EN;
	txs->CR |= DMA_SxCR_EN;
	SPI1->CR2 |= SPI_CR2_TXDMAEN;

	// 6. RX complete means the last byte has really been shifted out
	uint32_t start = millis();
	while(!(DMA2->LISR & DMA_LISR_TCIF0)) {
		if (DMA2->LISR & (DMA_LISR_TEIF0 | DMA_LISR_TEIF3)) { err = -1; break; }
		if (millis() - start >= SPI_DMA_TIMEOUT_MS)        { err = -1; break; }
	}
	if(spiWait() != 0) err = -1;

	SPI1->CR2 &= ~(SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN);
	rxs->CR &= ~DMA_SxCR_EN;
	txs->CR &= ~DMA_SxCR_EN;

	__asm volatile("" ::: "memory"); // DMA changed rx behind the compiler's back

	return err;
}
