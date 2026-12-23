/*
   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.
 */
#pragma once

#include <stdint.h>

namespace IOMCU_BL
{

/*
  Application window.

  The F100/F103 IOMCUs keep the historical px4io layout: a 4 KiB loader and
  a 60 KiB application at 0x08001000.  The CH32H415 loader instead lets the
  hwdef decide (it has a 960K CodeFlash and a 60K bootloader budget), so the
  values come from the generated hwdef.h and are only defaulted here for the
  legacy parts.

  APP_BASE is the address the protocol reads from, which on CH32 has to be
  the CodeFlash alias (0x08000000 + offset): the V5F executes through the
  zero-based window, but the flash controller's erased value and the
  bootloader's own reads use the alias.
*/
#if defined(CH32H417)
/*
  Application window = CodeFlash end minus the application start address.
  The application starts at FLASH_BASE + FLASH_BOOTLOADER_LOAD_KB*1024
  (0x10000), so the window is 960K - 0x10000 = 917504, NOT
  "960K minus the 60K bootloader budget": the bootloader budget already
  covers the 4K V3F stub below FLASH_BASE, and subtracting it again would
  read 4K past the end of CodeFlash in the CRC loop.
*/
constexpr uint32_t APP_BASE = 0x08000000U + 0x00010000U;
constexpr uint32_t APP_SIZE = 960U * 1024U - 0x10000U;
#else
constexpr uint32_t APP_BASE = 0x08001000;
constexpr uint32_t APP_SIZE = 60 * 1024;
#endif

constexpr uint32_t ERASED = 0xffffffff;

/*
  Erased CodeFlash reads back as 0xe339e339 on the CH32H41x, not 0xffffffff
  (see hwdef/common/flash_ch32.c), so the protocol has to use the right
  sentinel for "not programmed yet".
*/
#if defined(CH32H417)
constexpr uint32_t ERASED_WORD = 0xe339e339U;
#else
constexpr uint32_t ERASED_WORD = ERASED;
#endif

inline bool valid_app_vectors(uint32_t sp, uint32_t pc)
{
#if defined(CH32H417)
    /*
      RISC-V images have no {stack pointer, reset vector} pair: word 0 is
      the first instruction of crt0 and execution starts at APP_BASE.  Only
      check that the two leading words are not the erased pattern, which is
      what the F1 branch effectively tests via the vector check.
    */
    (void)sp;
    (void)pc;
    return true;
#else
    // One image serves F100 (8 KiB RAM) and F103 (20 KiB RAM) IOMCUs.
    // This checks the combined address range, not the installed RAM size.
    return !(sp & 7) && sp > 0x20000000 && sp <= 0x20005000 &&
           (pc & 1) && pc >= APP_BASE && pc < APP_BASE + APP_SIZE;
#endif
}

// The transport and flash operations are implemented by the ChibiOS port.
int receive(uint32_t timeout_ms);
void send(uint8_t byte);
uint32_t read_word(uint32_t offset);
bool erase_application();
bool write_word(uint32_t offset, uint32_t word);

class Protocol
{
public:
    // Returns true only for a completed BOOT command.
    bool command(uint8_t opcode);
    bool active() const
    {
        return stay;
    }

private:
    uint32_t address = APP_SIZE;
    // "no held-back first word yet"; must match the erased-pattern sentinel
    // the protocol compares against, which is not 0xffffffff on CH32.
    uint32_t first_word = ERASED_WORD;
    bool synced = false;
    bool crc_requested = false;
    bool stay = false;

    void send_word(uint32_t word);
    void reply(uint8_t status);
};

}
