#include <string.h>
#include "ftl.h"
#include "nand.h"
#include "crc.h"

typedef enum{
	STREAM_HOST = 0,
	STREAM_GC = 1,
	STREAM_COUNT = 2
}Stream;

#if FTL_HOT_COLD
#define GC_STREAM  STREAM_GC
#else
#define GC_STREAM  STREAM_HOST
#endif

#define META_LEN	12
typedef struct{
	uint32_t lba;
	uint32_t seq;
	uint32_t crc;
}PageMeta;

// --------------- Data Structure ---------------
static uint16_t g_L2p[FTL_LBA_COUNT];		// LBA -> PPA
static uint16_t g_P2l[FTL_TOTAL_PAGES];		// PPA -> LBA
static uint8_t g_Valid[FTL_TOTAL_PAGES];
static uint8_t g_BlockFree[FTL_BLOCKS];
static uint8_t g_BlockBad[FTL_BLOCKS];
static uint32_t g_BlockSeq[FTL_BLOCKS];		// Sequence number of the last write

static int g_ActiveBlock[STREAM_COUNT];
static int g_ActivePage[STREAM_COUNT];
static uint32_t g_Seq;
uint32_t g_HostWrites, g_GcWrites, g_MountTorn;

// --------------- PageMeta ---------------
static void metaPack(const PageMeta* m, uint8_t out[META_LEN]){
	out[0] = m->lba >> 0;
	out[1] = m->lba >> 8;
	out[2] = m->lba >> 16;
	out[3] = m->lba >> 24;
	out[4] = m->seq >> 0;
	out[5] = m->seq >> 8;
	out[6] = m->seq >> 16;
	out[7] = m->seq >> 24;
	out[8] = m->crc >> 0;
	out[9] = m->crc >> 8;
	out[10] = m->crc >> 16;
	out[11] = m->crc >> 24;
}

static void metaUnpack(const uint8_t in[META_LEN], PageMeta* m){
	m->lba = (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
	m->seq = (uint32_t)in[4] | ((uint32_t)in[5] << 8) | ((uint32_t)in[6] << 16) | ((uint32_t)in[7] << 24);
	m->crc = (uint32_t)in[8] | ((uint32_t)in[9] << 8) | ((uint32_t)in[10] << 16) | ((uint32_t)in[11] << 24);
}

// --------------- Address Translation ---------------
// For FTL
static int ppaOf(int block, int page){
	if (block < 0|| block >= FTL_BLOCKS || page < 0 || page >= FTL_PAGES_PER_BLOCK) {
		while (1) {}
	}
	return block * FTL_PAGES_PER_BLOCK + page;
}

// For NAND
static uint16_t nandAddrOf(int ppa){
	int block = ppa / FTL_PAGES_PER_BLOCK;
	int page = ppa % FTL_PAGES_PER_BLOCK;
	return NAND_PAGE_ADDR(block + FTL_FIRST_BLOCK, page);
}

// --------------- Table Initialization ---------------
static void resetTable(void){
	for(int i = 0; i < FTL_LBA_COUNT; i++){
		g_L2p[i] = FTL_INVALID;
	}
	for(int i = 0; i < FTL_TOTAL_PAGES; i++){
		g_P2l[i] = FTL_INVALID;
		g_Valid[i] = 0;
	}
	for (int b = 0; b < FTL_BLOCKS; b++) {
		g_BlockFree[b] = 0;
		g_BlockBad[b] = 0;
		g_BlockSeq[b] = 0;
	}

	for(int s = 0; s < STREAM_COUNT; s++){
		g_ActiveBlock[s] = -1;
		g_ActivePage[s] = 0;
	}

	g_Seq = 0;
	g_HostWrites = 0;
	g_GcWrites = 0;
	g_MountTorn = 0;
}

// --------------- Block Management ---------------
static int findFreeBlock(void){
	for(int b = 0; b < FTL_BLOCKS; b++){
		if(g_BlockFree[b] && !g_BlockBad[b]){
			return b;
		}
	}
	return -1;
}

static int countFreeBlocks(void){
	int n = 0;
	for(int b = 0; b < FTL_BLOCKS; b++){
		if(g_BlockFree[b] && !g_BlockBad[b]){
			n++;
		}
	}
	return n;
}

static int countValidPage(int block){
	int n = 0;
	for(int p = 0; p < FTL_PAGES_PER_BLOCK; p++){
		int ppa = ppaOf(block, p);
		if(g_Valid[ppa]){
			n++;
		}
	}
	return n;
}

static int eraseBlock(int block){
	int r = nandBlockErase(block + FTL_FIRST_BLOCK);
	if(r == -2){
		g_BlockBad[block] = 1;
		g_BlockFree[block] = 0;
		return -2;
	}

	if(r != 0) return -1;  // Communication error

	g_BlockFree[block] = 1;
	g_BlockSeq[block] = 0;

	for(int p = 0; p < FTL_PAGES_PER_BLOCK; p++){
		int ppa = ppaOf(block, p);
		g_Valid[ppa] = 0;
		g_P2l[ppa] = FTL_INVALID;
	}
	return 0;
}

static int needNewBlock(Stream s){
	return g_ActiveBlock[s] < 0 || g_ActivePage[s] == FTL_PAGES_PER_BLOCK;
}

static int isOpenActive(int b){
	for(int s = 0; s < STREAM_COUNT; s++){
		if(g_ActiveBlock[s] == b && g_ActivePage[s] < FTL_PAGES_PER_BLOCK){
			return 1;
		}
	}
	return 0;
}

// --------------- Format and Debug ---------------
int ftlFormat(void){
	crcInit();
	resetTable();
	for(int b = 0; b < FTL_BLOCKS; b++){
		uint8_t bad;
		if(nandIsBad(b + FTL_FIRST_BLOCK, &bad) != 0) return -1;
		g_BlockBad[b] = bad;
		if(bad) continue;
		if(eraseBlock(b) == -1) return -1;
	}
	return 0;
}

void ftlDebugInfo(int *freeBlocks, int *badBlocks){
    int bad = 0;
    for (int b = 0; b < FTL_BLOCKS; b++) bad += g_BlockBad[b];
    *freeBlocks = countFreeBlocks();
    *badBlocks  = bad;
}

uint32_t ftlDebugSeq(void){
	return g_Seq;
}

// --------------- Write ---------------
// Program the next page of a stream. Returns the PPA, or a negative error code.
static int programNextPage(uint32_t lba, const uint8_t* data, uint32_t crc, Stream s){
	// Check whether a new block is needed
	if(needNewBlock(s)){
		int block = findFreeBlock();
		if(block < 0) return -1;
		g_ActiveBlock[s] = block;
		g_ActivePage[s] = 0;
		g_BlockFree[block] = 0;
	}

	int ppa = ppaOf(g_ActiveBlock[s], g_ActivePage[s]);
	g_Seq++;
	g_BlockSeq[g_ActiveBlock[s]] = g_Seq;

	// Prepare PageMeta
	PageMeta m = { .lba = lba, .seq = g_Seq, .crc = crc };
	uint8_t meta[META_LEN];
	metaPack(&m, meta);

	// Write into NAND
	int r = nandProgramPageMeta(nandAddrOf(ppa), data, FTL_SECTOR_SIZE, NAND_META_COLUMN, meta, META_LEN);
	g_ActivePage[s]++;
	return (r != 0) ? r : ppa;
}

static int writePage(uint32_t lba, const uint8_t* data, Stream s){
	int ppa = programNextPage(lba, data, crcHw(data, FTL_SECTOR_SIZE), s);
	if(ppa < 0) return ppa;

	// Update table
	uint16_t old = g_L2p[lba];
	if(old != FTL_INVALID){
		g_Valid[old] = 0;
	}
	g_L2p[lba] = ppa;
	g_P2l[ppa] = lba;
	g_Valid[ppa] = 1;
	return 0;
}

// Fault injection
int ftlDebugWriteTorn(uint32_t lba, const uint8_t* data){
	if(lba >= FTL_LBA_COUNT) return -1;
	uint32_t badCrc = crcHw(data, FTL_SECTOR_SIZE) + 1; // Create a bad crc
	int ppa = programNextPage(lba, data, badCrc, STREAM_HOST);
	return (ppa < 0) ? ppa : 0;
}

uint32_t ftlDebugTorn(void){
	return g_MountTorn;
}

// --------------- GC ---------------
static int gcSelectVictim(void){
	int victim = -1;
		int minValid = FTL_PAGES_PER_BLOCK;

	#if FTL_VICTIM_CB
		// Cost-Benefit
		uint32_t bestValid = 0, bestAge = 0;

		for(int b = 0; b < FTL_BLOCKS; b++){
			if(isOpenActive(b))  continue;
			if(g_BlockBad[b])		continue;
			if(g_BlockFree[b])		continue;

			int valid = countValidPage(b);
			if(valid == 0) return b;
			if(valid == FTL_PAGES_PER_BLOCK) continue;

			uint32_t age = g_Seq - g_BlockSeq[b];

			// Block score criteria: (64 - valid) * age / valid > (64 - bestValid) * bestAge / bestValid
			uint64_t score = (uint64_t)bestValid * (FTL_PAGES_PER_BLOCK - valid) * age;
			uint64_t bestScore = (uint64_t)valid * (FTL_PAGES_PER_BLOCK - bestValid) * bestAge;

			if(victim < 0 || score > bestScore){
				victim = b;
				bestAge = age;
				bestValid = valid;
			}
		}

	#else
		// Greedy
		for(int b = 0; b < FTL_BLOCKS; b++){
			if(isOpenActive(b))  continue;
			if(g_BlockBad[b])		continue;
			if(g_BlockFree[b])		continue;

			int valid = countValidPage(b);
			if(valid < minValid){
				minValid = valid;
				victim = b;
			}
		}
	#endif

	return victim;
}

static uint8_t s_GcBuf[FTL_SECTOR_SIZE];
static int gcRun(void){
	int victim = gcSelectVictim();
	if(victim < 0) return -1;

	for(int p = 0; p < FTL_PAGES_PER_BLOCK; p++){
		int ppa = ppaOf(victim, p);
		if(!g_Valid[ppa]) continue;

		if(nandReadPage(nandAddrOf(ppa), s_GcBuf, FTL_SECTOR_SIZE) != 0) return -1;
		uint32_t lba = g_P2l[ppa];
		if(writePage(lba, s_GcBuf, GC_STREAM) != 0) return -1;
		g_GcWrites++;
	}
	return (eraseBlock(victim) == -1) ? -1 : 0;
}

// --------------- Host Interface ---------------
int ftlWrite(uint32_t lba, const uint8_t* data){
	if(lba >= FTL_LBA_COUNT) return -1;

	while(needNewBlock(STREAM_HOST) && countFreeBlocks() <= FTL_GC_RESERVE_BLOCKS){
		if(gcRun() != 0) return -1;
	}

	if(writePage(lba, data, STREAM_HOST) != 0) return -1;
	g_HostWrites++;
	return 0;
}

int ftlRead(uint32_t lba, uint8_t* data){
	if(lba >= FTL_LBA_COUNT) return -1;
	uint16_t ppa = g_L2p[lba];
	if(ppa == FTL_INVALID){
		memset(data, 0xFF, FTL_SECTOR_SIZE);
		return 1;
	}
	return nandReadPage(nandAddrOf(ppa), data, FTL_SECTOR_SIZE);
}

void ftlDebugLba(uint32_t lba, int *ppa, int *valid)
{
    uint16_t p = g_L2p[lba];
    *ppa   = (p == FTL_INVALID) ? -1 : p;
    *valid = (p == FTL_INVALID) ? 0  : g_Valid[p];
}

void ftlDebugStats(uint32_t* host, uint32_t* gc){
	*host = g_HostWrites;
	*gc = g_GcWrites;
}

// --------------- Mount ---------------
#define FTL_MOUNT_CRC	1

static uint32_t s_LbaSeq[FTL_LBA_COUNT];
static PageMeta s_BlkMeta[FTL_PAGES_PER_BLOCK];
static uint8_t  s_BlkOk[FTL_PAGES_PER_BLOCK];
static uint8_t  s_PageBuf[FTL_SECTOR_SIZE];

int ftlMount(void){
	crcInit();
	resetTable();
	for(int i = 0; i < FTL_LBA_COUNT; i++){
		s_LbaSeq[i] = 0;
	}

	for(int b = 0; b < FTL_BLOCKS; b++){
		uint8_t bad;
		if(nandIsBad(b + FTL_FIRST_BLOCK, &bad) != 0) return -1;
		g_BlockBad[b] = bad;
		if(bad) continue;

		// Read the metadata up to the first blank page
		int used = 0;
		for(int p = 0; p < FTL_PAGES_PER_BLOCK; p++){
			int ppa = ppaOf(b, p);
			uint8_t raw[META_LEN], sr3;

			if(nandReadColumn(nandAddrOf(ppa), NAND_META_COLUMN, raw, META_LEN) != 0) return -1;
			if(nandReadStatus(NAND_SR3_STAT, &sr3) != 0) return -1;

			metaUnpack(raw, &s_BlkMeta[p]);

			// Uncorrectable ECC error
			if((sr3 & NAND_SR3_ECC_MASK) == NAND_SR3_ECC_UNCORR){
				s_BlkOk[p] = 0;
				used = p + 1;
				continue;
			}

			if(s_BlkMeta[p].lba == 0xFFFFFFFF){
				break;
			}
			s_BlkOk[p] = 1;
			used = p + 1;
		}

		if(used == 0){
			if(eraseBlock(b) == -1) return -1;  // eraseBlock will set g_BlockFree = 1
			continue;
		}

#if FTL_MOUNT_CRC
		// Check the CRC of the last used page
		int last = used - 1;
		if(s_BlkOk[last] == 1){
			int ppa = ppaOf(b, last);
			if(nandReadPage(nandAddrOf(ppa), s_PageBuf, FTL_SECTOR_SIZE) != 0) return -1;
			if(crcHw(s_PageBuf, FTL_SECTOR_SIZE) != s_BlkMeta[last].crc){
				s_BlkOk[last] = 0;
				g_MountTorn++;
			}
		}
#endif

		// Rebuild the tables from the trusted pages
		for(int p = 0; p < used; p++){
			if(!s_BlkOk[p]) continue;
			PageMeta *m = &s_BlkMeta[p];
			if(m->lba >= FTL_LBA_COUNT) continue;

			if(m->seq > g_BlockSeq[b]) g_BlockSeq[b] = m->seq;

			// Rebuild P2L
			int ppa = ppaOf(b, p);
			g_P2l[ppa] = (uint16_t)m->lba;
			if(m->seq > g_Seq) g_Seq = m->seq;

			// Rebuild L2P
			uint16_t cur = g_L2p[m->lba];
			if(cur == FTL_INVALID || m->seq > s_LbaSeq[m->lba]){
				if(cur != FTL_INVALID){
					g_Valid[cur] = 0;
				}
				g_L2p[m->lba] = (uint16_t)ppa;
				g_Valid[ppa] = 1;
				s_LbaSeq[m->lba] = m->seq;
			}
		}
	}
	return 0;
}
