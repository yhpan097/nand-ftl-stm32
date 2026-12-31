#ifndef NAND_H_
#define NAND_H_

#include <stdint.h>

#define NAND_SR1_PROT   0xA0
#define NAND_SR2_CONF   0xB0
#define NAND_SR3_STAT   0xC0

#define NAND_SR3_BUSY   (1U << 0x0)
#define NAND_SR3_WEL    (1U << 0x1)
#define NAND_SR3_EFAIL  (1U << 0x2)
#define NAND_SR3_PFAIL  (1U << 0x3)
#define NAND_SR3_ECC_MASK    (3U << 4)
#define NAND_SR3_ECC_UNCORR  (2U << 4)

#define NAND_PAGES_PER_BLOCK    64
#define NAND_PAGE_ADDR(block, page)  ((uint16_t)((block) * NAND_PAGES_PER_BLOCK + (page)))

#define NAND_PAGE_SIZE        2048
#define NAND_SPARE_COLUMN     0x800        // spare area start point
#define NAND_BBM_COLUMN       0x800        // Bad block
#define NAND_META_COLUMN      0x804

int nandInit(void);
int nandReadJedecId(uint8_t id[3]);
int nandReadStatus(uint8_t addr, uint8_t *value);
int nandWriteStatus(uint8_t addr, uint8_t value);
int nandWaitReady(uint32_t timeoutMs);   // Wait BUSY = 0
int nandBlockErase(uint16_t block);
int nandProgramPageMeta(uint16_t pageAddr, const uint8_t* data, uint16_t len, uint16_t metaColumn, const uint8_t* meta, uint16_t metaLen);
int nandReadColumn(uint16_t pageAddr, uint16_t column, uint8_t* buf, uint16_t len);
int nandReadPage(uint16_t pageAddr, uint8_t* buf, uint16_t len);
int nandIsBad(uint16_t block, uint8_t* isBad);

#endif /* NAND_H_ */
