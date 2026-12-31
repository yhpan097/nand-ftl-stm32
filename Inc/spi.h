#ifndef SPI_H_
#define SPI_H_

#include <stdint.h>

void spi1Init(void);
int spiTransfer(uint8_t tx, uint8_t* rx);
int spiWait(void);
void spiDmaInit(void);
int spiDmaTransfer(const uint8_t *tx, uint8_t *rx, uint16_t len);

#endif /* SPI_H_ */
