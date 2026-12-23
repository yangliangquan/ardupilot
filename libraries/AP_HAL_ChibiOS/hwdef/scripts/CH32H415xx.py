#!/usr/bin/env python3

# flake8: noqa
# AP_FLAKE8_CLEAN
'''
CH32H415 (QingKe V5F, RISC-V) MCU description for chibios_hwdef.py.

The CH32H415 shares the V5F core, the SRAM split and every peripheral LLD
with the CH32H417 already supported by this port; only the package and the
CodeFlash size differ (H415 = QFN60, 960K CodeFlash).  The pin/alt-function
and ADC tables are therefore inherited from CH32H417xx instead of being
copied, so a correction to the datasheet transcription only has to be made
in one place.

The family-level CH32H417 define is kept as the gate for the shared register
model (every `#if defined(CH32H417)` branch in AP_HAL_ChibiOS is really
"this is a CH32H41x"), and CH32H415 is added to identify the part itself.
'''

from CH32H417xx import (           # noqa: F401
    pincount,
    MCU_ARCH,
    MCU_ABI,
    MCU_CMODEL,
    build,
    DMA_Map,
    AltFunction_map,
    ADC1_map,
)

mcu = {
    # Selects the RISC-V startup / linker path in chibios_hwdef.py.
    'ARCH' : 'riscv',

    # 12-byte CPU serial number, same electronic-signature / IDCODE window
    # as the CH32H417 (the vendor DBGMCU driver reads 0x1FFFF704).
    'UDID_START' : 0x1FFFF704,

    # ---- flash windows ----
    # Same dual-core layout as the H417: the V3F owns 0x00000000..0x0000FFFF
    # and the V5F image starts at 0x00001000.
    # CodeFlash is 960K with DBMODE=1 (480K with DBMODE=0); the port runs
    # DBMODE=1, which is also the factory default.
    'FLASH_BASE' : 0x00001000,
    'FLASH_SIZE_KB' : 960,
    # This part has no QSPI, so nothing may link against an external window.
    'EXT_FLASH_BASE' : 0x70000000,
    # Bootloader budget inside the internal CodeFlash.  The IOMCU
    # bootloader is small (no USB, no filesystem); 60K matches the H417 and
    # leaves the application a 900K window.
    'FLASH_BOOTLOADER_MAX_KB' : 60,

    # ---- RAM ----
    # 896K SRAM, split identically to the H417: 128K ITCM, 256K DTCM and
    # 512K shared.  See CH32H417xx.py for the meaning of each entry.
    'RAM_MAP' : [
        (0x20100000, 512, 3),  # shared SRAM: .sram/.ram2 static at base, heap tail
        ],
    'RAM_MAP_BOOTLOADER' : [
        (0x20100000, 512, 3),  # shared SRAM: default heap (= linker HEAP_RAM)
        ],
    'RAM_MAP_EXTERNAL_FLASH' : [
        (0x20100000, 512, 3),  # shared SRAM: default heap (= linker HEAP_RAM)
        ],

    'INSTRUCTION_RAM' : (0x200A0000, 128),
    'FLASH_RAM' : (0x20100000, 512),
    'DATA_RAM' : (0x200C0200, 255),

    'EXPECTED_CLOCK' : 400000000,

    'DEFINES' : {
        # CH32H417 is the family gate for the shared register model and LLD
        # behaviour in AP_HAL_ChibiOS and hwdef/common.
        'CH32H417' : '1',
        # The part itself, for anything that really is H415 specific.
        'CH32H415' : '1',
        'HAL_HAVE_HARDWARE_DOUBLE' : '0',
        'HAL_USE_HW_RNG' : 'TRUE',
        # Same icache address-space strategy as the internal-CodeFlash H417
        # layout: cache CODE_AREA, no QSPI on this part.
        "PORT_RISCV_ICACHE_ENABLE":"1",
        "PORT_RISCV_ICACHE_SRAM_AREA":"0",
        "PORT_RISCV_ICACHE_MEM1_AREA":"0",
        },

    'CPU_FLAGS' : '-march=%s -mabi=%s -mcmodel=%s' % (MCU_ARCH, MCU_ABI, MCU_CMODEL),
    'CORTEX' : 'QingKe-V5F',

    'LINKER_CONFIG' : 'common_ch32.ld',
    'LINKER_CONFIG_BOOTLOADER' : 'common_ch32_boot.ld',
    }
