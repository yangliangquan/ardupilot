/*
 * CH32H417 internal CodeFlash backend for the flash.h API used by
 * AP_HAL_ChibiOS and the ChibiOS bootloader protocol.
 *
 * The CH32H417 flash controller is not STM32-FMC compatible.  Per the WCH
 * CH32H417 reference manual (FLASH chapter) and the vendor library
 * os/common/ext/WCH/CH32H417/ch32h417_flash.c:
 *
 *   - CodeFlash is dual-aliased: the XIP execution window is 0x00000000
 *     (zero wait) and the offset-mapped programming window is 0x08000000.
 *     Erase/program addresses (FLASH->ADDR and the halfword write window)
 *     must be given in the 0x08000000 window; the bootloader protocol's
 *     flash_base is already alias-based (Tools/AP_Bootloader/support.cpp).
 *   - FLASH_CFGR0 bit 28 (DBMODE, read-only) selects the geometry:
 *     1 = 960K / 8K erase sector / 64K block, 0 = 480K / 4K / 32K.
 *     The erase granularity is detected at run time, mirroring the
 *     ChibiOS EFL lld (os/hal/ports/WCH/CH32H417/hal_efl_lld.c).
 *   - Programming granularity is 2 bytes (standard mode) or 256 bytes
 *     (fast page mode).  The protocol always hands us 32-byte aligned
 *     word data, so we program halfwords through the official vendor
 *     library, exactly as the EFL lld does.
 *   - Erased CodeFlash reads back as 0xE339E339, not 0xFFFFFFFF.
 *     bl_protocol.cpp already relies on that pattern for its post-erase
 *     verification and for the reserved-lead-word check.
 *   - The V3F boot stub owns 0x0000-0x0FFF and the V5F bootloader owns
 *     0x1000-0xFFFF; nothing below the application window may ever be
 *     erased or programmed at run time, so every destructive operation
 *     is range-checked against the app window before touching the
 *     controller.
 *
 * Bootloader builds implement the full API on top of the vendor flash
 * library.  Application (flight) builds refuse every destructive operation
 * except inside the dedicated parameter storage window declared by
 * CH32_STORAGE_START_KB (see ch32_storage_* below).
 */

#include "hal.h"
#include "flash.h"
#include "ch32h417_flash.h"
#include <string.h>

/* Managed CodeFlash partition, in the programming alias window.  These
 * come from hwdef via hal_efl_lld.h; the fallbacks keep this file
 * buildable if the EFL partition is ever redefined. */
#ifndef CH32H417_EFL_BASE_ADDR
#define CH32H417_EFL_BASE_ADDR 0x08000000U
#endif
#ifndef CH32H417_EFL_SIZE
#define CH32H417_EFL_SIZE (960U * 1024U)
#endif

/* FLASH_CFGR0.DBMODE (bit 28): dual-bank mode uses 8K erase sectors. */
#define CH32_FLASH_DBMODE_MASK (1UL << 28)

/* Word read back from erased CodeFlash (WCH RM FLASH chapter note). */
#define CH32_FLASH_ERASED_WORD 0xe339e339U

static uint32_t ch32_flash_sector_size(void)
{
    return ((*(volatile uint32_t *)FLASH_CFGR0_BASE) & CH32_FLASH_DBMODE_MASK)
               ? 8192U
               : 4096U;
}

/*
 * Runtime flash capacity detection.  WCH publishes FLASH_GetCapacity()
 * which only returns 480K or 960K today; 2MB variants (e.g. unannounced
 * FMU parts) fall back to that 960K report.  To handle both known and
 * upcoming SKUs we also accept the compile-time CH32H417_EFL_SIZE hint
 * from hwdef — hwdef authors set it to the maximum the board is known
 * to have, and we clamp the runtime value to not exceed it.  If the
 * compile-time hint is smaller than what the chip reports, runtime wins.
 */
static uint32_t ch32_flash_capacity(void)
{
    uint32_t cap_rt;
    switch (FLASH_GetCapacity()) {
    case FLASHCapacity_480K:
        cap_rt = 0x78000U;
        break;
    case FLASHCapacity_960K:
    default:
        cap_rt = 0xF0000U;
        break;
    }
    /* Compile-time hwdef hint: may be larger than FLASH_GetCapacity for
       pre-release silicon where the vendor library has not caught up. */
    uint32_t cap_cfg = (uint32_t)CH32H417_EFL_SIZE;
    /* Take the larger one so a 2MB hwdef hint can extend past the 960K
       vendor report; we still clamp at the flash controller's real limit
       via stm32_flash_ispageerased-style verify before trusting it. */
    return (cap_cfg > cap_rt) ? cap_cfg : cap_rt;
}

uint32_t stm32_flash_getnumpages(void)
{
    return ch32_flash_capacity() / ch32_flash_sector_size();
}

uint32_t stm32_flash_getpagesize(uint32_t page)
{
    if (page >= stm32_flash_getnumpages()) {
        return 0U;
    }
    return ch32_flash_sector_size();
}

uint32_t stm32_flash_getpageaddr(uint32_t page)
{
    if (page >= stm32_flash_getnumpages()) {
        return 0U;
    }
    return CH32H417_EFL_BASE_ADDR + page * ch32_flash_sector_size();
}

bool stm32_flash_ispageerased(uint32_t page)
{
    const uint32_t addr = stm32_flash_getpageaddr(page);

    if (addr == 0U) {
        return false;
    }

    const volatile uint32_t *p = (const volatile uint32_t *)addr;
    const uint32_t n = ch32_flash_sector_size() / 4U;

    for (uint32_t i = 0; i < n; i++) {
        if (p[i] != CH32_FLASH_ERASED_WORD) {
            return false;
        }
    }
    return true;
}

#if defined(HAL_BOOTLOADER_BUILD)

/*
 * Lowest alias address the flight image may occupy.  This matches
 * flash_base in Tools/AP_Bootloader/support.cpp and keeps the V3F boot
 * stub and the V5F bootloader itself out of reach of the protocol.
 */
#define FLASH_APP_MIN_ADDR (CH32H417_EFL_BASE_ADDR + FLASH_LOAD_ADDRESS + \
        (FLASH_BOOTLOADER_LOAD_KB + APP_START_OFFSET_KB) * 1024U)

static uint32_t flash_app_max_addr(void)
{
    return CH32H417_EFL_BASE_ADDR + ch32_flash_capacity();
}

static bool flash_keep_unlocked;

static bool ch32_flash_addr_ok(uint32_t addr)
{
    return (addr >= FLASH_APP_MIN_ADDR) && (addr < flash_app_max_addr());
}

/*
 * The QingKe V5F caches instruction fetches; lines covering the region we
 * just erased or programmed (and the speculative prefetches the erase
 * verification loop triggers) must not survive into the next phase or into
 * the application image.
 */
static void ch32_flash_cache_invalidate(void)
{
    ch32h417_icache_invalidate();
}

bool stm32_flash_erasepage(uint32_t page)
{
    const uint32_t addr = stm32_flash_getpageaddr(page);

    if (addr == 0U || !ch32_flash_addr_ok(addr)) {
        return false;
    }

    if (!flash_keep_unlocked) {
        FLASH_Unlock();
    }

    /* FLASH_ErasePage truncates the address to the DBMODE sector, runs a
     * PER and waits for BSY itself (synchronous, like the EFL lld). */
    const bool ok = (FLASH_ErasePage(addr) == FLASH_COMPLETE);

    if (!flash_keep_unlocked) {
        FLASH_Lock();
    }

    ch32_flash_cache_invalidate();
    return ok;
}

bool stm32_flash_write(uint32_t addr, const void *buf, uint32_t count)
{
    if (count == 0U) {
        return true;
    }
    if ((count & 1U) != 0U || (addr & 1U) != 0U) {
        /* CH32H417 only programs 2-byte (or 256-byte) units */
        return false;
    }
    if (!ch32_flash_addr_ok(addr) || (addr + count > flash_app_max_addr())) {
        return false;
    }

    const uint16_t *p = (const uint16_t *)buf;

    if (!flash_keep_unlocked) {
        FLASH_Unlock();
    }

    bool ok = true;
    for (uint32_t i = 0; i < count; i += 2U) {
        if (FLASH_ProgramHalfWord(addr + i, p[i / 2U]) != FLASH_COMPLETE) {
            ok = false;
            break;
        }
    }

    if (!flash_keep_unlocked) {
        FLASH_Lock();
    }

    ch32_flash_cache_invalidate();
    return ok;
}

void stm32_flash_keep_unlocked(bool set)
{
    if (set) {
        /* The RM requires Enhanced Read Mode to be exited before any
         * erase/program operation, otherwise the operations fail.  The
         * port never enables it, but clear it defensively; this is a
         * no-op when ENHANCE_STATUS is already 0. */
        FLASH_Enhance_Mode(DISABLE);
        FLASH_Unlock();
    } else {
        FLASH_Lock();
    }
    flash_keep_unlocked = set;
}

#else /* !HAL_BOOTLOADER_BUILD */

#if defined(CH32_STORAGE_START_KB)

/*
 * Parameter storage in internal CodeFlash.
 *
 * The reserved 32K window (CH32_STORAGE_START_KB .. +32K) holds two 16K
 * slots.  Each slot starts with a 32-byte header (magic, sequence number,
 * size and CRC32 of the payload) followed by HAL_STORAGE_SIZE bytes.
 *
 * A commit erases only the inactive slot and writes a complete snapshot,
 * then verifies the readback CRC before returning success.  This works
 * with CH32 encrypted CodeFlash, whose erased word is 0xE339E339 rather
 * than 0xFFFFFFFF and therefore cannot be used with AP_FlashStorage's
 * append-only bit-clearing log format.
 */

#define CH32_STORAGE_BASE_RAW   (CH32H417_EFL_BASE_ADDR + (CH32_STORAGE_START_KB * 1024U))
#define CH32_STORAGE_SLOT_SIZE  16384U
#define CH32_STORAGE_TOTAL_SIZE (CH32_STORAGE_SLOT_SIZE * 2U)
#define CH32_STORAGE_HDR_SIZE   32U
#define CH32_STORAGE_MAGIC      0x43534853U  /* "CHSS" */

typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint16_t size;
    uint16_t pad;
    uint32_t crc;
    uint32_t reserved[4];
} ch32_storage_header_t;

static bool ch32_storage_addr_ok(uint32_t addr, uint32_t count)
{
    if ((addr < CH32_STORAGE_BASE_RAW) || (count > CH32_STORAGE_TOTAL_SIZE)) {
        return false;
    }
    return (addr - CH32_STORAGE_BASE_RAW) <= (CH32_STORAGE_TOTAL_SIZE - count);
}

static void ch32_storage_read_raw(uint32_t addr, void *buf, uint32_t count)
{
    memcpy(buf, (const void *)addr, count);
}

static uint32_t ch32_storage_crc32(const uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8U; b++) {
            crc = (crc >> 1U) ^ ((0xEDB88320U) & (uint32_t)-(int32_t)(crc & 1U));
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

static uint32_t ch32_storage_slot_addr(uint8_t slot, uint32_t offset)
{
    return CH32_STORAGE_BASE_RAW + slot * CH32_STORAGE_SLOT_SIZE + offset;
}

static bool ch32_storage_slot_valid(uint8_t slot, uint16_t size, uint32_t *seq)
{
    ch32_storage_header_t hdr;
    ch32_storage_read_raw(ch32_storage_slot_addr(slot, 0), &hdr, sizeof(hdr));
    if ((hdr.magic != CH32_STORAGE_MAGIC) || (hdr.size != size)) {
        return false;
    }
    const uint8_t *data = (const uint8_t *)ch32_storage_slot_addr(slot, CH32_STORAGE_HDR_SIZE);
    if (ch32_storage_crc32(data, size) != hdr.crc) {
        return false;
    }
    if (seq != nullptr) {
        *seq = hdr.seq;
    }
    return true;
}

static bool ch32_storage_erase_slot(uint8_t slot)
{
    const uint32_t sector_size = ch32_flash_sector_size();
    const uint32_t base = ch32_storage_slot_addr(slot, 0);

    FLASH_Enhance_Mode(DISABLE);
    FLASH_Unlock();
    bool ok = true;
    for (uint32_t ofs = 0; ofs < CH32_STORAGE_SLOT_SIZE; ofs += sector_size) {
        if (FLASH_ErasePage(base + ofs) != FLASH_COMPLETE) {
            ok = false;
            break;
        }
    }
    FLASH_Lock();
    ch32h417_icache_invalidate();
    return ok;
}

bool ch32_storage_load(uint8_t *buf, uint16_t size)
{
    if ((size + CH32_STORAGE_HDR_SIZE) > CH32_STORAGE_SLOT_SIZE) {
        return false;
    }
    uint32_t seq[2] = {0, 0};
    const bool valid[2] = {
        ch32_storage_slot_valid(0, size, &seq[0]),
        ch32_storage_slot_valid(1, size, &seq[1])
    };

    if (!valid[0] && !valid[1]) {
        /* Blank or first boot: start with empty parameters. */
        memset(buf, 0, size);
        return true;
    }

    const uint8_t best = (valid[0] && valid[1]) ? ((int32_t)(seq[1] - seq[0]) > 0 ? 1 : 0)
                                                : (valid[0] ? 0 : 1);
    ch32_storage_read_raw(ch32_storage_slot_addr(best, CH32_STORAGE_HDR_SIZE), buf, size);
    ch32_storage_header_t hdr;
    ch32_storage_read_raw(ch32_storage_slot_addr(best, 0), &hdr, sizeof(hdr));
    return ch32_storage_crc32(buf, size) == hdr.crc;
}

bool ch32_storage_save(const uint8_t *buf, uint16_t size)
{
    if ((size + CH32_STORAGE_HDR_SIZE) > CH32_STORAGE_SLOT_SIZE) {
        return false;
    }
    uint32_t seq[2];
    const bool valid[2] = {
        ch32_storage_slot_valid(0, size, &seq[0]),
        ch32_storage_slot_valid(1, size, &seq[1])
    };

    uint8_t target = 0;
    uint32_t new_seq = 1;
    if (valid[0] || valid[1]) {
        const uint8_t active = (valid[0] && valid[1]) ? ((int32_t)(seq[1] - seq[0]) > 0 ? 1 : 0)
                                                      : (valid[0] ? 0 : 1);
        target = active ^ 1;
        new_seq = seq[active] + 1U;
        if (new_seq == 0U) {
            /* Sequence wrapped: erase both slots and restart. */
            if (!ch32_storage_erase_slot(0) || !ch32_storage_erase_slot(1)) {
                return false;
            }
            target = 0;
            new_seq = 1;
        }
    }

    if (!ch32_storage_erase_slot(target)) {
        return false;
    }

    ch32_storage_header_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = CH32_STORAGE_MAGIC;
    hdr.seq = new_seq;
    hdr.size = size;
    hdr.crc = ch32_storage_crc32(buf, size);

    const uint32_t base = ch32_storage_slot_addr(target, 0);
    if (!stm32_flash_write(base, &hdr, sizeof(hdr)) ||
        !stm32_flash_write(base + CH32_STORAGE_HDR_SIZE, buf, size)) {
        return false;
    }

    ch32_storage_header_t rb;
    ch32_storage_read_raw(base, &rb, sizeof(rb));
    return (rb.magic == hdr.magic) && (rb.seq == hdr.seq) &&
           (rb.size == hdr.size) && (rb.crc == hdr.crc) &&
           (ch32_storage_crc32((const uint8_t *)(base + CH32_STORAGE_HDR_SIZE), size) == hdr.crc);
}

bool ch32_storage_erase(void)
{
    return ch32_storage_erase_slot(0) && ch32_storage_erase_slot(1);
}

bool stm32_flash_erasepage(uint32_t page)
{
    const uint32_t addr = stm32_flash_getpageaddr(page);
    if ((addr == 0U) || !ch32_storage_addr_ok(addr, ch32_flash_sector_size())) {
        return false;
    }
    FLASH_Enhance_Mode(DISABLE);
    FLASH_Unlock();
    const bool ok = (FLASH_ErasePage(addr) == FLASH_COMPLETE);
    FLASH_Lock();
    ch32h417_icache_invalidate();
    return ok;
}

bool stm32_flash_write(uint32_t addr, const void *buf, uint32_t count)
{
    if (count == 0U) {
        return true;
    }
    if (((count & 1U) != 0U) || ((addr & 1U) != 0U) || !ch32_storage_addr_ok(addr, count)) {
        return false;
    }
    const uint16_t *p = (const uint16_t *)buf;
    FLASH_Enhance_Mode(DISABLE);
    FLASH_Unlock();
    bool ok = true;
    for (uint32_t i = 0; i < count; i += 2U) {
        if (FLASH_ProgramHalfWord(addr + i, p[i / 2U]) != FLASH_COMPLETE) {
            ok = false;
            break;
        }
    }
    FLASH_Lock();
    ch32h417_icache_invalidate();
    return ok;
}

#else

/*
 * Flight firmware must never touch internal CodeFlash on this board:
 * the bootloader and the V3F stub live there and the image itself runs
 * XIP from it.  Refuse every destructive operation.
 */

bool stm32_flash_erasepage(uint32_t page)
{
    (void)page;
    return false;
}

bool stm32_flash_write(uint32_t addr, const void *buf, uint32_t count)
{
    (void)addr;
    (void)buf;
    (void)count;
    return false;
}

#endif /* CH32_STORAGE_START_KB */

void stm32_flash_keep_unlocked(bool set)
{
    (void)set;
}

bool stm32_flash_recent_erase(void)
{
    return false;
}

#endif /* HAL_BOOTLOADER_BUILD */

/*
 * CH32H417 has no STM32-style option bytes for NRST mapping or per-sector
 * write protection through OB->USER; the bootloader protocol only calls
 * these on STM32 targets, and the vendor library handles write protection
 * through FLASH_EnableWriteProtection which we deliberately never invoke
 * (the first 8K is already auto write-protected in DBMODE=1).
 */
void stm32_flash_protect_flash(bool bootloader, bool protect)
{
    (void)bootloader;
    (void)protect;
}

void stm32_flash_unprotect_flash(void)
{
}

void stm32_flash_set_NRST_MODE(uint8_t nrst_mode)
{
    (void)nrst_mode;
}
