/*
   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.
 */
/*
  IOMCU bootloader hardware layer for the CH32H415 (QingKe V5F, RISC-V).

  This is the CH32 counterpart of the F100/F103 code in bootloader.cpp: it
  provides the same transport and flash primitives (receive/send/read_word/
  erase_application/write_word) that protocol.cpp is written against, so the
  protocol itself, and therefore the FMU-side uploader, is shared.

  Transport: USART7 (the FMU link) polled at the bootloader baud rate.  A
  polled byte loop keeps the loader independent of the DMA and interrupt
  setup the application firmware needs, and matches what the F1 loader does.

  Flash: the ChibiOS EFL lld wrapped by hwdef/common/flash_ch32.c, which
  already knows the erased pattern (0xe339e339), the 4K/8K sector size and
  the address range that must stay clear of this loader.
 */
#include "hal.h"
#include "ch.h"
#include <AP_HAL_ChibiOS/hwdef/common/flash.h>
#include "protocol.h"

#if defined(CH32H417)

namespace IOMCU_BL
{

#if !defined(HAL_GPIO_PIN_SAFETY_INPUT) || !defined(HAL_GPIO_PIN_LED_BOOTLOADER)
#error "The CH32 IOMCU bootloader needs SAFETY_INPUT and LED_BOOTLOADER pins"
#endif

static Protocol protocol;

/* USART7, the FMU link (see hwdef-bl.dat). */
#ifndef IOMCU_BL_UART
#define IOMCU_BL_UART USART7
#endif

static_assert(FLASH_BOOTLOADER_LOAD_KB == 60,
              "The IOMCU application window is derived from this budget");

int receive(uint32_t timeout_ms)
{
    const systime_t start = chVTGetSystemTimeX();
    do {
        const uint16_t status = IOMCU_BL_UART->STATR;
        if ((status & (USART_STATR_RXNE | USART_STATR_ORE | USART_STATR_NE |
                       USART_STATR_FE | USART_STATR_PE)) != 0) {
            const uint8_t byte = (uint8_t)IOMCU_BL_UART->DATAR;
            if ((status & (USART_STATR_ORE | USART_STATR_NE |
                           USART_STATR_FE | USART_STATR_PE)) == 0) {
                return byte;
            }
        }
    } while (chVTTimeElapsedSinceX(start) < sysinterval_t(TIME_MS2I(timeout_ms)));
    return -1;
}

void send(uint8_t byte)
{
    while ((IOMCU_BL_UART->STATR & USART_STATR_TXE) == 0) {
    }
    IOMCU_BL_UART->DATAR = byte;
}

uint32_t read_word(uint32_t offset)
{
    return *reinterpret_cast<volatile const uint32_t *>(APP_BASE + offset);
}

bool erase_application()
{
    /*
      Walk the pages that cover the application window.  flash_ch32.c rejects
      anything below the application base, so starting at the first page of
      the window is enough and there is no need to name the loader's own
      pages here.
    */
    const uint32_t page_size = stm32_flash_getpagesize(0);
    const uint32_t num_pages = stm32_flash_getnumpages();
    const uint32_t app_start = APP_BASE - CH32H417_EFL_BASE_ADDR;

    if (page_size == 0) {
        return false;
    }

    for (uint32_t page = app_start / page_size; page < num_pages; page++) {
        if (!stm32_flash_erasepage(page)) {
            return false;
        }
    }
    return true;
}

bool write_word(uint32_t offset, uint32_t word)
{
    if ((offset & 3) || offset >= APP_SIZE) {
        return false;
    }
    return stm32_flash_write(APP_BASE + offset, &word, sizeof(word));
}

static void jump_to_app()
{
    /*
      A RISC-V image has no vector table to validate: word 0 is crt0 and
      execution starts at APP_BASE.  Refuse only if the window is still
      erased, which means there is nothing to run.
    */
    if (read_word(0) == ERASED_WORD) {
        return;
    }

    while ((IOMCU_BL_UART->STATR & USART_STATR_TC) == 0) {
    }

    /* hand the core over with interrupts off; the application's crt0
       sets up its own stacks, ECLIC and peripheral clocks. */
    chSysDisable();

    using entry_t = void (*)(void);
    entry_t entry = reinterpret_cast<entry_t>(APP_BASE);
    entry();
    __builtin_unreachable();
}

}

extern "C" int main(void)
{
    using namespace IOMCU_BL;

    /* The loader's clocks and USART7 were set up by the ChibiOS platform
       init before main(); bring the port up in the same 8N1 mode the FMU
       uploader uses. */
    IOMCU_BL_UART->CTLR1 = USART_CTLR1_UE | USART_CTLR1_TE | USART_CTLR1_RE;

    /* PB5 equivalent: holding the safety button at reset keeps the loader in
       recovery mode.  Releasing it does not cancel recovery. */
    const bool safety_pressed = palReadLine(HAL_GPIO_PIN_SAFETY_INPUT) != 0;

    const systime_t start = chVTGetSystemTimeX();
    bool boot_attempted = false;

    while (true) {
        const int c = receive(0);
        if (c >= 0 && protocol.command(c)) {
            jump_to_app();
        }
        if (!boot_attempted && !safety_pressed && !protocol.active() &&
            chVTTimeElapsedSinceX(start) >= TIME_MS2I(200)) {
            boot_attempted = true;
            jump_to_app();
        }
        const bool led_on = (chVTGetSystemTimeX() / TIME_MS2I(50)) & 1;
        palWriteLine(HAL_GPIO_PIN_LED_BOOTLOADER, led_on);
    }
}

#endif // CH32H417
