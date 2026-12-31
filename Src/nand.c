#include <stddef.h>
#include "nand.h"
#include "spi.h"
#include "gpio.h"
#include "systick.h"

#define NAND_CS_PORT	GPIOB
#define NAND_CS_PIN		6

#define NAND_POWERUP_TIME_MS	2

#define NAND_CMD_JEDEC_ID		0x9F
#define NAND_CMD_READ_SR   		0x0F
#define NAND_CMD_WRITE_SR  		0x1F
#define NAND_CMD_WRITE_ENABLE   0x06
#define NAND_CMD_BLOCK_ERASE    0xD8
#define NAND_CMD_LOAD_PROGRAM   0x02
#define NAND_CMD_RANDOM_LOAD  	0x84
#define NAND_CMD_PROGRAM_EXEC   0x10
#define NAND_CMD_PAGE_READ      0x13
#define NAND_CMD_READ_DATA      0x03

#define NAND_DUMMY_BYTE		0xFF

#define NAND_SR1_BP_TB_MASK 0x7C  // BP3~BP0 + TB


static void csLow(void){
	gpioWrite(NAND_CS_PORT, NAND_CS_PIN, 0);
}

static void csHigh(void){
	gpioWrite(NAND_CS_PORT, NAND_CS_PIN, 1);
}

// ---------- Initialization ----------
int nandInit(void){
	gpioEnableClock(NAND_CS_PORT);
	csHigh();
	gpioSetMode(NAND_CS_PORT, NAND_CS_PIN, GPIO_MODE_OUTPUT);

	spiDmaInit();
	spi1Init();

	uint32_t start = millis();
	while(millis() - start <= NAND_POWERUP_TIME_MS){}

	uint8_t id[3];
	if(nandReadJedecId(id) != 0) return -1;
	if(id[0] != 0xEF || id[1] != 0xAE || id[2] != 0x21) return -1;

	uint8_t sr1;
	if(nandReadStatus(NAND_SR1_PROT, &sr1) != 0) return -1;
	sr1 &= ~NAND_SR1_BP_TB_MASK;
	if(nandWriteStatus(NAND_SR1_PROT, sr1) != 0) return -1;

	return 0;
}

// ---------- JEDEC ID ----------
int nandReadJedecId(uint8_t id[3]){
	int err = 0;

	csLow();
	err |= spiTransfer(NAND_CMD_JEDEC_ID, NULL);
	err |= spiTransfer(NAND_DUMMY_BYTE, NULL);
	for(int i = 0; i < 3; i++){
		err |= spiTransfer(NAND_DUMMY_BYTE, &id[i]);
	}
	spiWait();
	csHigh();
	return err ? -1 : 0;
}

// ---------- Status Register ----------
int nandReadStatus(uint8_t addr, uint8_t *value){
    int err = 0;
    csLow();
    err |= spiTransfer(NAND_CMD_READ_SR, NULL);
    err |= spiTransfer(addr, NULL);
    err |= spiTransfer(NAND_DUMMY_BYTE, value);
    spiWait();
    csHigh();
    return err ? -1 : 0;
}

int nandWriteStatus(uint8_t addr, uint8_t value){
	int err = 0;
	csLow();
	err |= spiTransfer(NAND_CMD_WRITE_SR, NULL);
	err |= spiTransfer(addr, NULL);
	err |= spiTransfer(value, NULL);
	spiWait();
	csHigh();
	return err ? -1 : 0;
}

int nandWaitReady(uint32_t timeoutMs){
	uint32_t start = millis();
	uint8_t sr3;
	do{
		if(nandReadStatus(NAND_SR3_STAT, &sr3) != 0){
			return -1;
		}
		if(millis() - start >= timeoutMs){
			return -1;
		}
	}while(sr3 & NAND_SR3_BUSY);

	return 0;
}

// ---------- Shared Command: dummy + 16-bit page address ----------
// For 0xD8(Block erase); 0x10(Program execute); 0x13(Page data read)
static int sendPageCmd(uint8_t cmd, uint16_t pageAddr){
	int err = 0;
	csLow();
	err |= spiTransfer(cmd, NULL);
	err |= spiTransfer(NAND_DUMMY_BYTE, NULL);
	err |= spiTransfer((uint8_t)(pageAddr >> 8), NULL);
	err |= spiTransfer((uint8_t)(pageAddr & 0xFF), NULL);
	spiWait();
	csHigh();
	return err ? -1 : 0;
}

static int writeEnable(void){
	int err = 0;
	csLow();
	err |= spiTransfer(NAND_CMD_WRITE_ENABLE, NULL);
	spiWait();
	csHigh();
	return err ? -1 : 0;
}

// ---------- Erase ----------
int nandBlockErase(uint16_t block){
	uint16_t pageAddr = block * NAND_PAGES_PER_BLOCK;
	uint8_t sr3;

	if(writeEnable() != 0) 									return -1;
	if(sendPageCmd(NAND_CMD_BLOCK_ERASE, pageAddr) != 0) 	return -1;
	if(nandWaitReady(20) != 0) 								return -1;
	if(nandReadStatus(NAND_SR3_STAT, &sr3) != 0) 			return -1;
	if(sr3& NAND_SR3_EFAIL) 								return -2; // Erase failure;

	return 0;
}

// ---------- Write ----------
static int loadData(uint8_t cmd, uint16_t column, const uint8_t* buf, uint16_t len){
	int err = 0;
	csLow();
	err |= spiTransfer(cmd, NULL);
	err |= spiTransfer((uint8_t)(column >> 8), NULL);   // Column Address high;
	err |= spiTransfer((uint8_t)(column & 0xFF), NULL); // Column Address low;
	err |= spiDmaTransfer(buf, NULL, len);				// DMA

	spiWait();
	csHigh();

	return err ? -1 : 0;
}

int nandProgramPageMeta(uint16_t pageAddr, const uint8_t* data, uint16_t len, uint16_t metaColumn, const uint8_t* meta, uint16_t metaLen){
	uint8_t sr3;

	if(writeEnable() != 0) 											return -1;
	if(loadData(NAND_CMD_LOAD_PROGRAM, 0, data, len) != 0)				return -1;
	if(loadData(NAND_CMD_RANDOM_LOAD, metaColumn, meta, metaLen) != 0)	return -1;

	// Program execute
	if(sendPageCmd(NAND_CMD_PROGRAM_EXEC, pageAddr) != 0) 				return -1;
	if(nandWaitReady(5) != 0) 											return -1;
	if(nandReadStatus(NAND_SR3_STAT, &sr3) != 0) 						return -1;
	if(sr3 & NAND_SR3_PFAIL) 											return -2;

	return 0;
}

// ---------- Read ----------
int nandReadColumn(uint16_t pageAddr, uint16_t column, uint8_t* buf, uint16_t len){
	int err = 0;

	// Page data read
	if(sendPageCmd(NAND_CMD_PAGE_READ, pageAddr) != 0) return -1;
	if(nandWaitReady(5) != 0) return -1;

	// Read data to buffer
	csLow();
	err |= spiTransfer(NAND_CMD_READ_DATA, NULL);
	err |= spiTransfer((uint8_t) (column >> 8), NULL);   // CA high;
	err |= spiTransfer((uint8_t) (column & 0xFF), NULL); // CA low;
	err |= spiTransfer(NAND_DUMMY_BYTE, NULL);
	err |= spiDmaTransfer(NULL, buf, len);

	spiWait();
	csHigh();

	return err ? -1 : 0;
}

int nandReadPage(uint16_t pageAddr, uint8_t* buf, uint16_t len){
	return nandReadColumn(pageAddr, 0, buf, len);
}

// ---------- Bad block check ----------
int nandIsBad(uint16_t block, uint8_t* isBad){
	uint8_t buf;
	if(nandReadColumn(NAND_PAGE_ADDR(block, 0), NAND_BBM_COLUMN, &buf, 1) != 0) return -1;
	*isBad = (buf != 0xFF);
	return 0;
}
