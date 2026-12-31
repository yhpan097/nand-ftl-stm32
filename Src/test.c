#include <stdint.h>
#include <string.h>
#include "test.h"
#include "ftl.h"
#include "gpio.h"
#include "systick.h"
#include "button.h"

/* ======================================== Buffer ======================================== */
static uint8_t g_Buf[FTL_SECTOR_SIZE];    // Buffer for reading and writing from sector
static uint8_t g_Expect[FTL_SECTOR_SIZE]; // Used in isConsistent() to check whether data is the same
static uint32_t g_Model[FTL_LBA_COUNT];   // Version numbers of each LBA

/* ======================================== Result ======================================== */
uint32_t g_TestTime;				// Total run time in ms
// Test mode 1
volatile int g_Fail;          	// Number of failed checks
volatile int g_Step;			// Current step
volatile int g_FailStep = -1;
volatile uint32_t g_FailLba;
volatile int g_FreeAfter;		// Free blocks after test

// Test mode 2
volatile uint32_t g_Wrote;			// Number of overwrites
volatile int g_MinFree = 99;
volatile int g_BadBlk;
volatile uint32_t g_DHost, g_DGc;	// Host writes / GC copies in the measured phase
volatile uint32_t g_WafX100;		// WAF * 100

/* ======================================== Shared functions ======================================== */
static void fillData(uint8_t* buf, uint32_t lba, uint32_t ver){
	memcpy(&buf[0], &lba, 4);
	memcpy(&buf[4], &ver, 4);
	for(int i = 8; i < FTL_SECTOR_SIZE; i++){
		buf[i] = (uint8_t)(i + lba * 7 + ver);
	}
}

static int isConsistent(uint8_t* buf, uint32_t lba, uint32_t* ver){
	uint32_t gotLba;
	memcpy(&gotLba, &buf[0], 4);
	memcpy(ver, &buf[4], 4);
	if(gotLba != lba) return 0;
	fillData(g_Expect, lba, *ver);

	return memcmp(buf, g_Expect, FTL_SECTOR_SIZE) == 0;
}

static void check(int ok, uint32_t lba){
	if(ok) return;
	g_Fail++;
	if(g_FailStep < 0){
		g_FailStep = g_Step;
		g_FailLba = lba;
	}
}

void blinkForever(uint32_t ms){
    while (1) {
        gpioToggle(LED_PORT, LED_PIN);
        delay(ms);
    }
}

/* ======================================== Tests ======================================== */
// ---------------------------------------- Mode 1 ----------------------------------------
static void testBasic(void){
	uint32_t ver;
	int freeBlk, badBlk;

	// Layer 1: Write once and read
	g_Step = 1;
	check(ftlFormat() == 0, 0);
	uint32_t lba = 5;
	fillData(g_Buf, lba, 100);
	check(ftlWrite(lba, g_Buf) == 0, lba);
	memset(g_Buf, 0, FTL_SECTOR_SIZE);
	check(ftlRead(lba, g_Buf) == 0, lba);
	check(isConsistent(g_Buf, lba, &ver) && (ver == 100), lba);

	// Layer 2: Write the LBA again and check if the version is newer
	g_Step = 2;
	fillData(g_Buf, lba, 101);
	check(ftlWrite(lba, g_Buf) == 0, lba);
	memset(g_Buf, 0, FTL_SECTOR_SIZE);
	check(ftlRead(lba, g_Buf) == 0, lba);
	check(isConsistent(g_Buf, lba, &ver) && (ver == 101), lba);
	lba = 6;
	check(ftlRead(lba, g_Buf) == 1, lba);

	// Layer 3: Write all and read
	g_Step = 3;
	check(ftlFormat() == 0, 0);
	for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
		g_Model[lba] = lba + 100;
		fillData(g_Buf, lba, g_Model[lba]);
		check(ftlWrite(lba, g_Buf) == 0, lba);
	}

	for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
		memset(g_Buf, 0, FTL_SECTOR_SIZE);
		check(ftlRead(lba, g_Buf) == 0, lba);
		check(isConsistent(g_Buf, lba, &ver) && (ver == g_Model[lba]), lba);
	}

	ftlDebugInfo(&freeBlk, &badBlk);
	g_BadBlk = badBlk;
	g_FreeAfter = freeBlk;
}

// ---------------------------------------- Mode 2 ----------------------------------------
#define GC_WORKLOAD		2						// 0 = sequential, 1 = uniform random, 2 = hot/cold (80% of writes to 10% of LBAs)
#define HOT_LBAS		(FTL_LBA_COUNT / 10)
#define GC_WARMUP		(2 * FTL_LBA_COUNT)		// Not counted: reach the steady state first
#define GC_MEASURE		(3 * FTL_LBA_COUNT)
#define GC_VERIFY_EVERY	(FTL_LBA_COUNT)

#define RNG_SEED		12345

static uint32_t s_Rng = RNG_SEED;
static uint32_t xorshift32(void){
	s_Rng ^= s_Rng << 13;
	s_Rng ^= s_Rng >> 17;
	s_Rng ^= s_Rng << 5;
	return s_Rng;
}

static uint32_t pickLba(uint32_t k){
	(void)k;	// Only used by the sequential workload
#if GC_WORKLOAD == 0
	return (k - 1) % FTL_LBA_COUNT;
#elif GC_WORKLOAD == 1
	return xorshift32() % FTL_LBA_COUNT;
#else
	uint32_t r = xorshift32();
	if(r % 10 < 8) return xorshift32() % HOT_LBAS;    			 // Hot data
	return HOT_LBAS + xorshift32() % (FTL_LBA_COUNT - HOT_LBAS); // Cold data
#endif
}

static void verifyAll(void){
	uint32_t ver;
	for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
		memset(g_Buf, 0, FTL_SECTOR_SIZE);
		check(ftlRead(lba, g_Buf) == 0, lba);
		check(isConsistent(g_Buf, lba, &ver) && (ver == g_Model[lba]), lba);
	}
}

static void testGc(void){
	int freeBlk, badBlk;
	uint32_t host0 = 0, gc0 = 0, host1, gc1;

	// 1. Format and fill all blocks
	g_Step = 1;
	check(ftlFormat() == 0, 0);
	for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
		g_Model[lba] = 0;
		fillData(g_Buf, lba, 0);
		check(ftlWrite(lba, g_Buf) == 0, lba);
	}

	// 2. Continuously overwriting
	g_Step = 2;
	for(uint32_t k = 1; k <= GC_WARMUP + GC_MEASURE; k++){
		if(k == GC_WARMUP + 1) ftlDebugStats(&host0, &gc0);
		uint32_t lba = pickLba(k);
		g_Model[lba] = k;
		fillData(g_Buf, lba, g_Model[lba]);
		if(ftlWrite(lba, g_Buf) != 0){
			check(0, lba);
			return;
		}
		g_Wrote = k;

		ftlDebugInfo(&freeBlk, &badBlk);
		g_BadBlk = badBlk;
		if(freeBlk < g_MinFree) g_MinFree = freeBlk;

		if(k % GC_VERIFY_EVERY == 0){
			g_Step = 3;
			verifyAll();
			g_Step = 2;
		}
	}

	// 3. Final check + WAF calculation
	g_Step = 4;
	verifyAll();
	ftlDebugStats(&host1, &gc1);
	g_DHost = host1 - host0;
	g_DGc = gc1 - gc0;
	g_WafX100 = (g_DHost + g_DGc) * 100 / g_DHost;
}

// ---------------------------------------- Mode 3 ----------------------------------------
#define PS_BATCH		300
#define TORN_VER_BASE	0x40000000		// Version marker of injected torn pages (mode 4)

static uint32_t g_Got[FTL_LBA_COUNT];

volatile uint32_t g_SeqAfterMount;  // Sequence number restored by mount
volatile int g_FreeAfterMount;	    // Free blocks after mount
volatile uint32_t g_MaxK;			// Largest version found = last completed write
volatile int g_ErrMissing;			// LBAs that read as never written
volatile int g_ErrCorrupt;			// LBAs with inconsistent data
volatile uint32_t g_TornSeen;		// Torn pages rejected by mount
volatile int g_ErrTornAccepted;		// Torn pages returned to the host (must be 0)

static uint32_t randomLba(void){
	return xorshift32() % FTL_LBA_COUNT;
}

static void buildModel(uint32_t maxK){
	s_Rng = RNG_SEED;
	for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
		g_Model[lba] = 0;
	}

	for(uint32_t i = 1; i <= maxK; i++){
		g_Model[randomLba()] = i;
	}
}

static void waitButton(uint32_t blinkMs){
	uint32_t t = millis();

	(void)buttonPressed();
	while(!buttonPressed()){
		if(millis() - t >= blinkMs){
			gpioToggle(LED_PORT, LED_PIN);
			t = millis();
		}
	}
	gpioWrite(LED_PORT, LED_PIN, 0);
}

static void formatAndFill(void){
	g_Step = 3;
	check(ftlFormat() == 0, 0);
	for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
		fillData(g_Buf, lba, 0);
		check(ftlWrite(lba, g_Buf) == 0, lba);
	}
}

static void mountVerifyOrReset(void){
	int freeBlk, badBlk;
	uint32_t ver;

	// 1. Mount
	g_Step = 1;
	check(ftlMount() == 0, 0);
	g_SeqAfterMount = ftlDebugSeq();
	ftlDebugInfo(&freeBlk, &badBlk);
	g_BadBlk = badBlk;
	g_FreeAfterMount = freeBlk;
	g_TornSeen = ftlDebugTorn();

	// 2. Read every LBA and find the last completed write
	g_Step = 2;
	for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
		memset(g_Buf, 0, FTL_SECTOR_SIZE);
		int r = ftlRead(lba, g_Buf);
		if(r == 1){
			g_ErrMissing++;
			continue;
		}
		check(r == 0, lba);
		if(!isConsistent(g_Buf, lba, &ver)){
			g_ErrCorrupt++;
			check(0, lba);
			continue;
		}
		if(ver >= TORN_VER_BASE){
			g_ErrTornAccepted++;
			check(0, lba);
			continue;
		}
		g_Got[lba] = ver;
		if(ver > g_MaxK) g_MaxK = ver;
	}

	int fresh = (freeBlk + badBlk == FTL_BLOCKS);

	// 3. Replay the writes and compare every version
	if(!fresh){
		check(g_ErrMissing == 0, 0);
		g_Step = 4;
		buildModel(g_MaxK);
		for(uint32_t lba = 0; lba < FTL_LBA_COUNT; lba++){
			check(g_Got[lba] == g_Model[lba], lba);
		}
	}

	// 4. Empty NAND or failure
	if(fresh || g_Fail){
		waitButton(fresh ? 5000 : 100);
		g_Fail = 0;
		g_FailStep = -1;
		formatAndFill();
		g_MaxK = 0;
		buildModel(0);
	}
}

// Returns the LBA of the last write
static uint32_t writeBatch(void){
	uint32_t lba = 0;
	g_Step = 5;
	for(uint32_t k = g_MaxK + 1; k <= g_MaxK + PS_BATCH; k++){
		lba = randomLba();
		fillData(g_Buf, lba, k);
		check(ftlWrite(lba, g_Buf) == 0, lba);
		if(g_Fail) return lba;

		if(k % 8 == 0) gpioToggle(LED_PORT, LED_PIN);
	}
	return lba;
}

static void testPowerSafe(void){
	mountVerifyOrReset();
	if(g_Fail) return;
	writeBatch();
}

// ---------------------------------------- Mode 4 ----------------------------------------
static void testTorn(void){
	mountVerifyOrReset();
	if(g_Fail) return;

	uint32_t lastLba = writeBatch();
	if(g_Fail) return;

	g_Step = 6;
	fillData(g_Buf, lastLba, TORN_VER_BASE);
	check(ftlDebugWriteTorn(lastLba, g_Buf) == 0, lastLba);
}

// ---------------------------------------- Mode 5 ----------------------------------------
volatile uint32_t g_Writes;

static void writeForever(void){
	g_Step = 5;
	g_Writes = 0;
	for(uint32_t k = g_MaxK + 1; ; k++){
		uint32_t lba = randomLba();
		fillData(g_Buf, lba, k);
		if(ftlWrite(lba, g_Buf) != 0){
			check(0, lba);
			return;
		}
		g_Writes++;
		if(k % 8 == 0) gpioToggle(LED_PORT, LED_PIN);
	}
}

static void testSpor(void){
	mountVerifyOrReset();
	if(g_Fail) return;

	gpioWrite(LED_PORT, LED_PIN, 1);
	delay(1000);

	writeForever();
}

/* ======================================== Entry point ======================================== */
_Static_assert((TEST_MODE >= 1 && TEST_MODE <= 5) || TEST_MODE == 100, "Unknown TEST_MODE");

void testRun(void){
	g_TestTime = millis();
	switch(TEST_MODE){
	case 1:   testBasic();     break;
	case 2:   testGc();        break;
	case 3:   testPowerSafe(); break;
	case 4:   testTorn();      break;
	case 5:   testSpor();      break;
	case 100: ftlFormat();     break;
	}
	g_TestTime = millis() - g_TestTime;
	if(g_Fail == 0) gpioWrite(LED_PORT, LED_PIN, 1);
	else			blinkForever(100);
	while(1){}
}
