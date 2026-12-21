#!/usr/bin/env python3

# flake8: noqa
# AP_FLAKE8_CLEAN
'''
CH32H415 (QingKe V5F, RISC-V) MCU description for chibios_hwdef.py.

The CH32H415 is the smaller-CodeFlash member of the same family as the
CH32H417: same QingKe V5F core, same 896K of SRAM (128K ITCM / 512K
shared SRAM / 255K DTCM) and the same peripheral set, so the whole
description is inherited from CH32H417xx.py.  Only the CodeFlash size
differs (1024K instead of 2M); the build/flash settings and the pin mux
tables are identical and stay in one place there.
'''

from CH32H417xx import *  # noqa: F401,F403
from CH32H417xx import mcu as _mcu_h417

# 1024K internal CodeFlash on the CH32H415.  The flash reservation and
# RAM layout are inherited unchanged from CH32H417xx.py.
mcu = dict(_mcu_h417)
mcu['FLASH_SIZE_KB'] = 1024
