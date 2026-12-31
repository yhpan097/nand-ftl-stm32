#ifndef FTL_H_
#define FTL_H_

#include <stdint.h>

#define FTL_FIRST_BLOCK		10
#define FTL_BLOCKS			64
#define FTL_PAGES_PER_BLOCK	64
#define FTL_TOTAL_PAGES		((FTL_BLOCKS) * (FTL_PAGES_PER_BLOCK))
#define FTL_USER_PCT		60
#define FTL_LBA_COUNT		((FTL_BLOCKS) * (FTL_PAGES_PER_BLOCK) * (FTL_USER_PCT) / (100))
#define FTL_SECTOR_SIZE		2048
#define FTL_INVALID			0xFFFF

//--------------- GC Configuration ---------------
#define FTL_GC_RESERVE_BLOCKS	2
#define FTL_HOT_COLD			1
#define FTL_VICTIM_CB			1		// 0 = Greedy, 1 = Cost-Benefit

_Static_assert(FTL_TOTAL_PAGES < FTL_INVALID, "PPA must fit in uint16_t");
_Static_assert(FTL_FIRST_BLOCK + FTL_BLOCKS <= 1024, "Exceeds the number of blocks of the W25N01KV");
_Static_assert(FTL_LBA_COUNT <= (FTL_BLOCKS - FTL_GC_RESERVE_BLOCKS - 1) * FTL_PAGES_PER_BLOCK, "Not enough over-provisioning for GC");

//--------------- Host interface ---------------
int ftlFormat(void);
int ftlMount(void);									// Rebuild all tables from NAND after power-up
int ftlWrite(uint32_t lba, const uint8_t* data);
int ftlRead(uint32_t lba, uint8_t* data);

//--------------- Test ---------------
void ftlDebugInfo(int *freeBlocks, int *badBlocks);
void ftlDebugLba(uint32_t lba, int *ppa, int *valid);
void ftlDebugStats(uint32_t* host, uint32_t* gc);
uint32_t ftlDebugSeq(void);
uint32_t ftlDebugTorn(void);
int ftlDebugWriteTorn(uint32_t lba, const uint8_t* data);

#endif /* FTL_H_ */
