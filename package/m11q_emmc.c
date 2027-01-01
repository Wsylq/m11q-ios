/*
 * Samsung Galaxy M11 (m11q) read-only internal eMMC driver for SDCC1.
 *
 * SDCC1 on MSM8953 is an SDHCI host behind Qualcomm's MCI core:
 * MCI core at 0x07824000 (SDHCI registers at +0x900) and GCC SDCC1 clocks
 * at 0x01842000. The bootloader leaves the controller and card in a state
 * this driver does not rely on, so it re-initialises the card from scratch:
 * GCC clocks, MCI reset, 400 kHz identification, 1.8 V signalling, 8-bit
 * high-speed transfer and 50 MHz, then reads data by ADMA2 with a PIO
 * fallback. There is no write path.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/errno.h>
#include <kern/locks.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>
#include <libkern/libkern.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern uint64_t kvtophys(vm_offset_t addr);
extern void flush_dcache(vm_offset_t addr, unsigned count, int phys);

#define SDCC1_PHYS      0x07824000ul
#define GCC_SDCC1_PHYS  0x01842000ul
#define HC              0x900u

#define MCI_POWER       0x000
#define MCI_STATUS2     0x06c
#define MCI_HC_MODE     0x078
#define PWRCTL_STATUS   0x0dc
#define PWRCTL_CLEAR    0x0e4
#define PWRCTL_CTL      0x0e8

#define BLKSZ           0x04
#define ARG             0x08
#define XFER            0x0c
#define RESP0           0x10
#define BUF             0x20
#define PSTATE          0x24
#define HOSTCTL         0x28
#define CLKCTL          0x2c
#define INTSTS          0x30
#define INTEN           0x34
#define SIGEN           0x38
#define HOSTCTL2        0x3c
#define CAP0            0x40
#define ADMA_ERR        0x54
#define ADMA_ADDR       0x58
#define ADMA_ADDR_HI    0x5c
#define HC_ADMA32       (2u << 3)
#define VENDOR_SPEC     0x10c

#define VS_MCLK_MASK    (3u << 8)
#define VS_MCLK_DFLT    (2u << 8)
#define VS_IO_PAD_EN    (1u << 15)
#define VS_IO_PAD_18V   (1u << 16)
#define VS_SELECT_IN    (0xfu << 18)

#define PS_CMD_INHIBIT  (1u << 0)
#define PS_DAT_INHIBIT  (1u << 1)
#define INT_CMD         (1u << 0)
#define INT_XFER        (1u << 1)
#define INT_DMA         (1u << 3)
#define INT_WRREADY     (1u << 4)
#define INT_RDREADY     (1u << 5)
#define INT_ERR         (1u << 15)
#define CLK_INT_EN      (1u << 0)
#define CLK_STABLE      (1u << 1)
#define CLK_SD_EN       (1u << 2)
#define TIMEOUT_MAX     (0xeu << 16)
#define RST_CMD         (1u << 25)
#define RST_DAT         (1u << 26)
#define HC_HISPEED      (1u << 2)
#define HC_8BIT         (1u << 5)
#define PWR_18V_ON      (0x0bu << 8)
#define HC2_18V         (1u << (16 + 3))

#define XM_DMA          (1u << 0)
#define XM_BLKCNT       (1u << 1)
#define XM_ACMD12       (1u << 2)
#define XM_READ         (1u << 4)
#define XM_MULTI        (1u << 5)

#define C_R136          0x01
#define C_R48           0x02
#define C_R48B          0x03
#define C_CRC           0x08
#define C_IDX           0x10
#define C_DATA          0x20
#define F_R1            (C_R48 | C_CRC | C_IDX)
#define F_R1B           (C_R48B | C_CRC | C_IDX)
#define F_R2            (C_R136 | C_CRC)
#define F_R3            C_R48

#define RCA             2u
#define OCR_SECTOR_18V  0x40ff8080u
#define R1_ERR          0xfd380080u

#define RCG_400K        0x2017u, 1u, 4u
#define RCG_50M         0x011fu, 0u, 0u

#define SECTOR          512u
#define MAX_SECTORS     256u

static struct {
	vm_offset_t base;
	vm_offset_t gcc;
	uint32_t wdelay_us;
	uint32_t resp;
	uint32_t err;
	uint64_t first, nsect;
	bool ready;
	uint32_t dma_phys;
	uint32_t adma_phys;
	bool use_dma;
} vm;

static uint32_t m11q_mmc_bounce[MAX_SECTORS * SECTOR / 4] __attribute__((aligned(131072)));
struct m11q_adma32_desc {
	uint16_t attr;
	uint16_t len;
	uint32_t addr;
} __attribute__((packed));
static struct m11q_adma32_desc m11q_mmc_adma[8] __attribute__((aligned(64)));

static LCK_GRP_DECLARE(m11q_mmc_grp, "m11q_mmc");
static LCK_MTX_DECLARE(m11q_mmc_lock, &m11q_mmc_grp);

static inline uint32_t
hc_rd(uint32_t off)
{
	return *(volatile uint32_t *)(vm.base + HC + off);
}

static inline void
hc_wr(uint32_t off, uint32_t v)
{
	*(volatile uint32_t *)(vm.base + HC + off) = v;
	if (vm.wdelay_us) {
		delay(vm.wdelay_us);
	}
}

static inline uint32_t
core_rd(uint32_t off)
{
	return *(volatile uint32_t *)(vm.base + off);
}

static inline void
core_wr(uint32_t off, uint32_t v)
{
	*(volatile uint32_t *)(vm.base + off) = v;
}

static inline void
rcg_wr(uint32_t i, uint32_t v)
{
	((volatile uint32_t *)(vm.gcc + 4))[i] = v;
}

static uint64_t
deadline_ms(uint32_t ms)
{
	uint64_t t;
	nanoseconds_to_absolutetime((uint64_t)ms * NSEC_PER_MSEC, &t);
	return mach_absolute_time() + t;
}

static int
mmc_poll(volatile uint32_t *reg, uint32_t mask, uint32_t want, uint32_t ms)
{
	uint64_t end = deadline_ms(ms);
	for (;;) {
		uint32_t v = *reg;
		if ((v & mask) == want) {
			return 0;
		}
		if (mach_absolute_time() > end) {
			vm.err = v;
			return ETIMEDOUT;
		}
	}
}

#define HCREG(o)        ((volatile uint32_t *)(vm.base + HC + (o)))
#define COREREG(o)      ((volatile uint32_t *)(vm.base + (o)))

static int
wait_int(uint32_t mask, uint32_t ms)
{
	uint64_t end = deadline_ms(ms);
	for (;;) {
		uint32_t s = hc_rd(INTSTS);
		if (s & INT_ERR) {
			vm.err = s;
			return EIO;
		}
		if (s & mask) {
			hc_wr(INTSTS, s & mask);
			return 0;
		}
		if (mach_absolute_time() > end) {
			vm.err = s | 0x8000u;
			return ETIMEDOUT;
		}
	}
}

static void
pwrctl_ack(void)
{
	uint32_t s = core_rd(PWRCTL_STATUS);
	if (s) {
		core_wr(PWRCTL_CLEAR, s);
		core_wr(PWRCTL_CTL, ((s & 3) ? 1u : 0) | ((s & 0xc) ? 4u : 0));
	}
}

static void
recover(void)
{
	hc_wr(INTSTS, ~0u);
	hc_wr(CLKCTL, hc_rd(CLKCTL) | RST_CMD | RST_DAT);
	(void)mmc_poll(HCREG(CLKCTL), RST_CMD | RST_DAT, 0, 100);
	hc_wr(INTSTS, ~0u);
}

static int
mmc_cmd(uint32_t idx, uint32_t arg, uint32_t flags, uint32_t xfer, uint32_t blocks)
{
	uint32_t busy = PS_CMD_INHIBIT | ((flags & C_DATA) || (flags & 3) == C_R48B ? PS_DAT_INHIBIT : 0);
	int error = mmc_poll(HCREG(PSTATE), busy, 0, 100);
	if (error) {
		return error;
	}
	hc_wr(INTSTS, ~0u);
	if (flags & C_DATA) {
		hc_wr(BLKSZ, (7u << 12) | SECTOR | (blocks << 16));
	}
	hc_wr(ARG, arg);
	hc_wr(XFER, xfer | ((idx << 8 | flags) << 16));
	error = wait_int(INT_CMD, 100);
	if (error) {
		return error;
	}
	vm.resp = hc_rd(RESP0);
	if ((flags & 3) == C_R48B) {
		error = wait_int(INT_XFER, 1000);
	}
	return error;
}

static int
mmc_state(void)
{
	if (mmc_cmd(13, RCA << 16, F_R1, 0, 0)) {
		recover();
		return -1;
	}
	return (int)((vm.resp >> 9) & 0xf);
}

static int
rcg_set(uint32_t cfg, uint32_t m, uint32_t n)
{
	rcg_wr(1, cfg);
	if (n) {
		rcg_wr(2, m);
		rcg_wr(3, ~(n - m) & 0xff);
		rcg_wr(4, ~n & 0xff);
	}
	rcg_wr(0, 1);
	return mmc_poll((volatile uint32_t *)(vm.gcc + 4), 1, 0, 10);
}

static int
set_clock(uint32_t cfg, uint32_t m, uint32_t n, uint32_t wdelay_us)
{
	hc_wr(CLKCTL, TIMEOUT_MAX | CLK_INT_EN);
	if (rcg_set(cfg, m, n)) {
		return EIO;
	}
	vm.wdelay_us = wdelay_us;
	if (mmc_poll(HCREG(CLKCTL), CLK_STABLE, CLK_STABLE, 20)) {
		return EIO;
	}
	hc_wr(CLKCTL, TIMEOUT_MAX | CLK_INT_EN | CLK_SD_EN);
	delay(100);
	return 0;
}

static int
switch_byte(uint32_t index, uint32_t value)
{
	if (mmc_cmd(6, 3u << 24 | index << 16 | value << 8, F_R1B, 0, 0)) {
		return EIO;
	}
	return (mmc_state() == 4 && !(vm.resp & 0x80)) ? 0 : EIO;
}

static int
mmc_card_init(void)
{
	int step = 0;
	uint64_t end;
#define STEP(n, cond) do { step = (n); if (cond) goto fail; } while (0)

	vm.wdelay_us = 0;
	printf("M11Q MMC: s0 pre-rcg CMD=0x%08x CFG=0x%08x CLKCTL=0x%08x\n",
	    *(volatile uint32_t *)(vm.gcc + 4), *(volatile uint32_t *)(vm.gcc + 8), hc_rd(CLKCTL));
	hc_wr(CLKCTL, TIMEOUT_MAX | CLK_INT_EN);
	STEP(1, rcg_set(RCG_50M));
	delay(10);
	core_wr(MCI_POWER, core_rd(MCI_POWER) | 0x80);
	STEP(2, mmc_poll(COREREG(MCI_STATUS2), 1, 0, 10) || mmc_poll(COREREG(MCI_POWER), 0x80, 0, 10));
	core_wr(MCI_HC_MODE, 1);
	core_wr(MCI_HC_MODE, 1 | 1u << 13);
	pwrctl_ack();
	hc_wr(VENDOR_SPEC, (hc_rd(VENDOR_SPEC) & ~(VS_SELECT_IN | VS_MCLK_MASK)) |
	    VS_MCLK_DFLT | VS_IO_PAD_EN | VS_IO_PAD_18V);
	hc_wr(SIGEN, 0);
	hc_wr(INTEN, 0x03ff003bu);
	hc_wr(HOSTCTL, PWR_18V_ON);
	delay(1000);
	pwrctl_ack();
	hc_wr(HOSTCTL2, HC2_18V);
	delay(1000);
	pwrctl_ack();
	STEP(3, set_clock(RCG_400K, 10));
	delay(1000);

	STEP(4, mmc_cmd(0, 0, 0, 0, 0));
	delay(1000);
	end = deadline_ms(1000);
	for (;;) {
		STEP(5, mmc_cmd(1, OCR_SECTOR_18V, F_R3, 0, 0));
		if (vm.resp & 0x80000000u) {
			break;
		}
		STEP(6, mach_absolute_time() > end);
		delay(1000);
	}
	STEP(7, mmc_cmd(2, 0, F_R2, 0, 0));
	if (mmc_cmd(3, RCA << 16, F_R1, 0, 0)) {
		recover();
		STEP(8, mmc_state() != 3);
	}
	STEP(9, mmc_cmd(7, RCA << 16, F_R1B, 0, 0));
	STEP(10, switch_byte(183, 2));
	hc_wr(HOSTCTL, PWR_18V_ON | HC_8BIT);
	STEP(11, switch_byte(185, 1));
	hc_wr(HOSTCTL, PWR_18V_ON | HC_8BIT | HC_HISPEED);
	STEP(12, set_clock(RCG_50M, 0));
	STEP(13, mmc_state() != 4);
	{
		unsigned dma_opt = 1;
		PE_parse_boot_argn("mmcdma", &dma_opt, sizeof(dma_opt));
		uint32_t cap0 = hc_rd(CAP0);
		uint64_t p0 = kvtophys((vm_offset_t)m11q_mmc_bounce);
		uint64_t p1 = kvtophys((vm_offset_t)m11q_mmc_bounce + sizeof(m11q_mmc_bounce) - 1);
		uint64_t ap = kvtophys((vm_offset_t)m11q_mmc_adma);
		if (dma_opt && p0 && ap && (p1 - p0 == sizeof(m11q_mmc_bounce) - 1) &&
		    p1 <= 0xffffffffULL && ap <= 0xffffffffULL) {
			vm.dma_phys = (uint32_t)p0;
			vm.adma_phys = (uint32_t)ap;
			vm.use_dma = true;
			printf("M11Q MMC: ADMA2 enabled (cap0=0x%08x data=0x%08x desc=0x%08x)\n",
			    cap0, vm.dma_phys, vm.adma_phys);
		} else {
			printf("M11Q MMC: ADMA2 off (opt=%u cap0=0x%08x p0=0x%llx p1=0x%llx), PIO\n",
			    dma_opt, cap0, p0, p1);
		}
	}
	return 0;
fail:
	printf("M11Q MMC: init failed at step %d (status 0x%08x)\n", step, vm.err);
	recover();
	return EIO;
#undef STEP
}

static int
mmc_read_sectors(uint64_t lba, uint32_t n)
{
	if (lba > UINT32_MAX || n == 0 || n > MAX_SECTORS) {
		return EINVAL;
	}
	if (vm.use_dma) {
		uint32_t bytes = n * SECTOR;
		uint32_t left = bytes;
		uint32_t addr = vm.dma_phys;
		uint32_t idx = 0;
		while (left > 0 && idx < 8) {
			uint32_t chunk = left > 32768u ? 32768u : left;
			bool last = (chunk == left);
			m11q_mmc_adma[idx].attr = last ? 0x0023u : 0x0021u;
			m11q_mmc_adma[idx].len = (uint16_t)chunk;
			m11q_mmc_adma[idx].addr = addr;
			addr += chunk;
			left -= chunk;
			idx++;
		}
		flush_dcache((vm_offset_t)m11q_mmc_adma, idx * sizeof(m11q_mmc_adma[0]), 0);
		flush_dcache((vm_offset_t)m11q_mmc_bounce, bytes, 0);
		hc_wr(HOSTCTL, PWR_18V_ON | HC_8BIT | HC_HISPEED | HC_ADMA32);
		hc_wr(ADMA_ADDR, vm.adma_phys);
		hc_wr(ADMA_ADDR_HI, 0);
		uint32_t xm = XM_DMA | XM_READ | XM_BLKCNT | (n > 1 ? XM_MULTI | XM_ACMD12 : 0);
		int error = mmc_cmd(n > 1 ? 18 : 17, (uint32_t)lba, F_R1 | C_DATA, xm, n);
		if (!error && (vm.resp & R1_ERR)) {
			vm.err = vm.resp;
			error = EIO;
		}
		uint64_t end = deadline_ms(2000);
		while (!error) {
			uint32_t s = hc_rd(INTSTS);
			if (s & INT_ERR) {
				vm.err = s;
				error = EIO;
				break;
			}
			if (s & INT_XFER) {
				hc_wr(INTSTS, s & (INT_XFER | INT_DMA));
				break;
			}
			if (mach_absolute_time() > end) {
				vm.err = s | 0x8000u;
				error = ETIMEDOUT;
				break;
			}
		}
		if (!error) {
			flush_dcache((vm_offset_t)m11q_mmc_bounce, bytes, 0);
			return 0;
		}
		uint32_t adma_err = hc_rd(ADMA_ERR);
		printf("M11Q MMC: ADMA2 failed (err=%d sts=0x%08x admaerr=0x%08x), falling back to PIO\n",
		    error, vm.err, adma_err);
		hc_wr(HOSTCTL, PWR_18V_ON | HC_8BIT | HC_HISPEED);
		recover();
		vm.use_dma = false;
	}
	uint32_t xm = XM_READ | XM_BLKCNT | (n > 1 ? XM_MULTI | XM_ACMD12 : 0);
	int error = mmc_cmd(n > 1 ? 18 : 17, (uint32_t)lba, F_R1 | C_DATA, xm, n);
	if (!error && (vm.resp & R1_ERR)) {
		vm.err = vm.resp;
		error = EIO;
	}
	uint32_t *w = m11q_mmc_bounce;
	for (uint32_t b = 0; !error && b < n; b++) {
		error = wait_int(INT_RDREADY, 1000);
		for (uint32_t i = 0; !error && i < SECTOR / 4; i++) {
			*w++ = hc_rd(BUF);
		}
	}
	if (!error) {
		error = wait_int(INT_XFER, 1000);
	}
	if (error) {
		printf("M11Q MMC: read of %u sectors at 0x%llx failed (status 0x%08x)\n", n, lba, vm.err);
		recover();
	}
	return error;
}

static uint32_t
crc32_le(const uint8_t *p, size_t n)
{
	uint32_t c = 0xffffffffu;
	while (n--) {
		c ^= *p++;
		for (int k = 0; k < 8; k++) {
			c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
		}
	}
	return ~c;
}

static int
mmc_find_partition(const char *want)
{
	static uint8_t hdr[SECTOR];
	const uint8_t *b = (const uint8_t *)m11q_mmc_bounce;
	int error = mmc_read_sectors(1, 1);
	if (error) {
		return error;
	}
	memcpy(hdr, b, SECTOR);
	if (memcmp(hdr, "EFI PART", 8) != 0) {
		printf("M11Q MMC: no GPT\n");
		return ENXIO;
	}
	uint64_t entry_lba;
	uint32_t hsz, hcrc, nent, esz, ecrc;
	memcpy(&hsz, hdr + 12, 4);
	memcpy(&hcrc, hdr + 16, 4);
	memcpy(&entry_lba, hdr + 72, 8);
	memcpy(&nent, hdr + 80, 4);
	memcpy(&esz, hdr + 84, 4);
	memcpy(&ecrc, hdr + 88, 4);
	if (hsz < 92 || hsz > SECTOR || esz != 128 || nent == 0 || nent * esz > MAX_SECTORS * SECTOR) {
		printf("M11Q MMC: unsupported GPT (header %u, entries %u x %u)\n", hsz, nent, esz);
		return ENXIO;
	}
	memset(hdr + 16, 0, 4);
	if (crc32_le(hdr, hsz) != hcrc) {
		printf("M11Q MMC: GPT header CRC mismatch\n");
		return EIO;
	}
	error = mmc_read_sectors(entry_lba, (nent * esz + SECTOR - 1) / SECTOR);
	if (error) {
		return error;
	}
	if (crc32_le(b, nent * esz) != ecrc) {
		printf("M11Q MMC: GPT entry CRC mismatch\n");
		return EIO;
	}
	for (uint32_t i = 0; i < nent; i++) {
		const uint8_t *e = b + i * esz;
		char name[37];
		unsigned c;
		for (c = 0; c < 36; c++) {
			uint16_t ch = (uint16_t)(e[56 + 2 * c] | e[57 + 2 * c] << 8);
			if (ch == 0 || ch > 0x7f) {
				break;
			}
			name[c] = (char)ch;
		}
		name[c] = 0;
		if (strcmp(name, want) != 0) {
			continue;
		}
		uint64_t first, last;
		memcpy(&first, e + 32, 8);
		memcpy(&last, e + 40, 8);
		if (last < first) {
			return ENXIO;
		}
		vm.first = first;
		vm.nsect = last - first + 1;
		return 0;
	}
	printf("M11Q MMC: no GPT partition named \"%s\"\n", want);
	return ENOENT;
}

static const char *
mmc_fs_signature(void)
{
	if (mmc_read_sectors(vm.first, 4)) {
		return "unreadable";
	}
	const uint8_t *p = (const uint8_t *)m11q_mmc_bounce + 1024;
	if ((p[0] == 'H' && p[1] == '+') || (p[0] == 'H' && p[1] == 'X')) {
		return "HFS+";
	}
	if (p[0x38] == 0x53 && p[0x39] == 0xef) {
		return "ext4";
	}
	if (p[0] == 0x10 && p[1] == 0x20 && p[2] == 0xf5 && p[3] == 0xf2) {
		return "F2FS";
	}
	return "unknown";
}

static int
m11q_mmc_init(void)
{
	char want[64] = "userdata";
	int error;

	PE_parse_boot_argn("mmcroot", want, sizeof(want));
	printf("M11Q MMC: probing SDCC1 (want=%s)...\n", want);
	vm.base = ml_io_map(SDCC1_PHYS, 0x1000);
	vm.gcc = ml_io_map(GCC_SDCC1_PHYS, 0x1000);
	if (!vm.base || !vm.gcc) {
		printf("M11Q MMC: ml_io_map failed SDCC1=0x%lx GCC=0x%lx\n",
		    (unsigned long)vm.base, (unsigned long)vm.gcc);
		return ENOMEM;
	}

	lck_mtx_lock(&m11q_mmc_lock);
	volatile uint32_t *apps_cbcr = (volatile uint32_t *)(vm.gcc + 0x18);
	volatile uint32_t *ahb_cbcr = (volatile uint32_t *)(vm.gcc + 0x1c);
	printf("M11Q MMC: pre-clk AHB=0x%08x APPS=0x%08x\n", *ahb_cbcr, *apps_cbcr);
	*ahb_cbcr |= 1u;
	(void)mmc_poll(ahb_cbcr, 1u << 31, 0, 10);
	*apps_cbcr |= 1u;
	(void)mmc_poll(apps_cbcr, 1u << 31, 0, 10);
	printf("M11Q MMC: post-clk AHB=0x%08x APPS=0x%08x\n", *ahb_cbcr, *apps_cbcr);
	uint32_t lk_cmd = (hc_rd(XFER) >> 24) & 0x3f;
	printf("M11Q MMC: SDCC1 alive, last CMD%u, running mmc_card_init()...\n", lk_cmd);
	error = mmc_card_init();
	if (!error) {
		error = mmc_find_partition(want);
	}
	const char *fs = error ? "" : mmc_fs_signature();
	if (error) {
		lck_mtx_unlock(&m11q_mmc_lock);
		printf("M11Q MMC: eMMC root unavailable: %d (LK's last command CMD%u)\n", error, lk_cmd);
		return error;
	}
	vm.ready = true;
	lck_mtx_unlock(&m11q_mmc_lock);
	printf("M11Q MMC: \"%s\" at sector 0x%llx, %llu MiB, %s, read-only (8-bit HS 50 MHz, %s)\n",
	    want, vm.first, vm.nsect * SECTOR >> 20, fs, vm.use_dma ? "ADMA2" : "PIO");
	return 0;
}

int m11q_mmc_open_window(const char *window_name, uint64_t *out_lba, uint64_t *out_sectors);
int m11q_mmc_read_raw(uint64_t abs_lba, uint32_t count, void *dst);

int
m11q_mmc_open_window(const char *window_name, uint64_t *out_lba, uint64_t *out_sectors)
{
	if (!window_name || !out_lba || !out_sectors) {
		return EINVAL;
	}
	if (!vm.ready) {
		int err = m11q_mmc_init();
		if (err) {
			return err;
		}
	}
	lck_mtx_lock(&m11q_mmc_lock);
	if (vm.nsect < 8) {
		lck_mtx_unlock(&m11q_mmc_lock);
		return EIO;
	}
	int err = mmc_read_sectors(vm.first, 8);
	if (err) {
		lck_mtx_unlock(&m11q_mmc_lock);
		printf("M11Q MMC: failed to read SHNGROOT header: %d\n", err);
		return err;
	}
	const uint8_t *hdr = (const uint8_t *)m11q_mmc_bounce;
	if (memcmp(hdr, "SHNGROOT", 8) != 0) {
		lck_mtx_unlock(&m11q_mmc_lock);
		printf("M11Q MMC: no SHNGROOT header on userdata (magic=%02x%02x%02x%02x)\n",
		    hdr[0], hdr[1], hdr[2], hdr[3]);
		return ENOENT;
	}
	uint32_t count = 0;
	memcpy(&count, hdr + 12, 4);
	if (count > 8) {
		count = 8;
	}
	for (uint32_t i = 0; i < count; i++) {
		const uint8_t *row = hdr + 24 + 128 * i;
		if (strncmp((const char *)row, window_name, 32) == 0) {
			uint64_t off = 0, sz = 0;
			memcpy(&off, row + 32, 8);
			memcpy(&sz, row + 40, 8);
			if ((off % SECTOR) != 0 || (sz % SECTOR) != 0 || sz == 0) {
				lck_mtx_unlock(&m11q_mmc_lock);
				return EINVAL;
			}
			*out_lba = vm.first + (off / SECTOR);
			*out_sectors = sz / SECTOR;
			lck_mtx_unlock(&m11q_mmc_lock);
			printf("M11Q MMC: window \"%s\" at LBA 0x%llx (%llu MiB)\n",
			    window_name, *out_lba, sz >> 20);
			return 0;
		}
	}
	lck_mtx_unlock(&m11q_mmc_lock);
	printf("M11Q MMC: window \"%s\" not found in SHNGROOT\n", window_name);
	return ENOENT;
}

int
m11q_mmc_read_raw(uint64_t abs_lba, uint32_t count, void *dst)
{
	uint8_t *out = (uint8_t *)dst;
	uint32_t done = 0;

	if (!vm.ready || !dst) {
		return ENXIO;
	}
	lck_mtx_lock(&m11q_mmc_lock);
	while (done < count) {
		uint32_t chunk = count - done;
		if (chunk > MAX_SECTORS) {
			chunk = MAX_SECTORS;
		}
		int err = mmc_read_sectors(abs_lba + done, chunk);
		if (err) {
			lck_mtx_unlock(&m11q_mmc_lock);
			return err;
		}
		memcpy(out + (size_t)done * SECTOR, m11q_mmc_bounce, (size_t)chunk * SECTOR);
		done += chunk;
	}
	lck_mtx_unlock(&m11q_mmc_lock);
	return 0;
}
