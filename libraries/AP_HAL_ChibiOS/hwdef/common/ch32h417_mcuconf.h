/*
 * mcuconf.h for the WCH CH32H417 (QingKe V5F) port.
 *
 * Switch names follow the adapt-417 ChibiOS port (os/hal/ports/WCH/LLD
 * driver headers).
 * The defaults here match the CCHv6c pin/peripheral layout:
 *   SERIAL_ORDER OTG1 USART7 USART5 USART1 USART4 USART2
 *   I2C1 / I2C3 / I2C4, SPI1 / SPI4, TIM1/3/4/5 PWM,
 *   CAN1 / CAN3, SDIO, ADC1, USBFS, QSPI2 (external XIP flash).
 *
 * NOTE: hwdef currently emits STM32-style peripheral enable macros, so
 * this file carries the CH32H417_* definitions for now.  Mapping the
 * generated hwdef.h values onto the CH32H417_* names is part of the
 * remaining incremental HAL porting work.
 */

#pragma once

/*
 * The CDC class request codes that WCH's ch32h417_usb.h collides with
 * ChibiOS' hal_usb_cdc.h are handled in ch32_stm32_compat.h.  Do not undef
 * them here: this file is reached from halconf.h, which may be processed
 * before chcore.h pulls in ch32h417_usb.h, and undef'ing in that order
 * defeats the vendor header's #ifndef guard and re-creates the clash.
 */

#ifndef CH32H417_MCUCONF
#define CH32H417_MCUCONF
#endif

/* System timer: the adapt-417 hal_st_lld supports TIM2..TIM5 (16-bit) and
   TIM9..TIM12 (32-bit).  TIM2..5 have a narrow wrap window under tickless,
   so use 32-bit TIM9 (free on this board: PWM uses TIM1/3/4/5).
   Requires CH_CFG_ST_RESOLUTION 32 in chconf.h. */
#ifndef CH32H417_ST_USE_TIMER
#define CH32H417_ST_USE_TIMER              9
#endif

/* Every switch below is wrapped in #ifndef so that a board's hwdef.dat can
   override it.  hwdef.h is included before this file (see mcuconf.h), so a
   board that does not use a peripheral can turn it off there instead of
   having to add a second copy of this file.  The defaults are the CCHv6c
   (CH32H417) layout. */

/* ---- serial / UART units ---- */
#ifndef CH32H417_SERIAL_USE_USART1
#define CH32H417_SERIAL_USE_USART1             TRUE
#endif
#ifndef CH32H417_SERIAL_USE_USART2
#define CH32H417_SERIAL_USE_USART2             TRUE
#endif
#ifndef CH32H417_SERIAL_USE_USART3
#define CH32H417_SERIAL_USE_USART3             TRUE
#endif
#ifndef CH32H417_SERIAL_USE_USART4
#define CH32H417_SERIAL_USE_USART4             TRUE
#endif
#ifndef CH32H417_SERIAL_USE_USART5
#define CH32H417_SERIAL_USE_USART5             TRUE
#endif
#ifndef CH32H417_SERIAL_USE_USART6
#define CH32H417_SERIAL_USE_USART6             FALSE
#endif
#ifndef CH32H417_SERIAL_USE_USART7
#define CH32H417_SERIAL_USE_USART7             TRUE
#endif
#ifndef CH32H417_SERIAL_USE_USART8
#define CH32H417_SERIAL_USE_USART8             FALSE
#endif

/* A unit can only belong to one of SERIAL / SIO / UART, and the LLDs assert
   that at compile time, so a second (or third) driver can only be enabled
   for a unit the board has not already claimed.  The defaults above enable
   the SERIAL driver on USART1..USART5/USART7, i.e. the remaining units are
   the only ones a board may hand to SIO or UART. */
#ifndef CH32H417_SIO_USE_USART1
#define CH32H417_SIO_USE_USART1                FALSE
#endif
#ifndef CH32H417_SIO_USE_USART2
#define CH32H417_SIO_USE_USART2                FALSE
#endif
#ifndef CH32H417_SIO_USE_USART3
#define CH32H417_SIO_USE_USART3                FALSE
#endif
#ifndef CH32H417_SIO_USE_USART4
#define CH32H417_SIO_USE_USART4                FALSE
#endif
#ifndef CH32H417_SIO_USE_USART5
#define CH32H417_SIO_USE_USART5                FALSE
#endif
#ifndef CH32H417_SIO_USE_USART6
#define CH32H417_SIO_USE_USART6                FALSE
#endif
#ifndef CH32H417_SIO_USE_USART7
#define CH32H417_SIO_USE_USART7                FALSE
#endif
#ifndef CH32H417_SIO_USE_USART8
#define CH32H417_SIO_USE_USART8                FALSE
#endif

#ifndef CH32H417_UART_USE_USART1
#define CH32H417_UART_USE_USART1               FALSE
#endif
#ifndef CH32H417_UART_USE_USART2
#define CH32H417_UART_USE_USART2               FALSE
#endif
#ifndef CH32H417_UART_USE_USART3
#define CH32H417_UART_USE_USART3               FALSE
#endif
#ifndef CH32H417_UART_USE_USART4
#define CH32H417_UART_USE_USART4               FALSE
#endif
#ifndef CH32H417_UART_USE_USART5
#define CH32H417_UART_USE_USART5               FALSE
#endif
#ifndef CH32H417_UART_USE_USART6
#define CH32H417_UART_USE_USART6               FALSE
#endif
#ifndef CH32H417_UART_USE_USART7
#define CH32H417_UART_USE_USART7               FALSE
#endif
#ifndef CH32H417_UART_USE_USART8
#define CH32H417_UART_USE_USART8               FALSE
#endif

/* ---- buses used by the board ---- */
#ifndef CH32H417_SPI_USE_SPI1
#define CH32H417_SPI_USE_SPI1                  TRUE
#endif
#ifndef CH32H417_SPI_USE_SPI2
#define CH32H417_SPI_USE_SPI2                  FALSE
#endif
#ifndef CH32H417_SPI_USE_SPI3
#define CH32H417_SPI_USE_SPI3                  FALSE
#endif
#ifndef CH32H417_SPI_USE_SPI4
#define CH32H417_SPI_USE_SPI4                  TRUE
#endif

#ifndef CH32H417_I2C_USE_I2C1
#define CH32H417_I2C_USE_I2C1                  TRUE
#endif
#ifndef CH32H417_I2C_USE_I2C2
#define CH32H417_I2C_USE_I2C2                  FALSE
#endif
#ifndef CH32H417_I2C_USE_I2C3
#define CH32H417_I2C_USE_I2C3                  TRUE
#endif
#ifndef CH32H417_I2C_USE_I2C4
#define CH32H417_I2C_USE_I2C4                  TRUE
#endif

#ifndef CH32H417_PWM_USE_TIM1
#define CH32H417_PWM_USE_TIM1                  TRUE
#endif
#ifndef CH32H417_PWM_USE_TIM2
#define CH32H417_PWM_USE_TIM2                  FALSE
#endif
#ifndef CH32H417_PWM_USE_TIM3
#define CH32H417_PWM_USE_TIM3                  TRUE
#endif
#ifndef CH32H417_PWM_USE_TIM4
#define CH32H417_PWM_USE_TIM4                  TRUE
#endif
#ifndef CH32H417_PWM_USE_TIM5
#define CH32H417_PWM_USE_TIM5                  TRUE
#endif
#ifndef CH32H417_PWM_USE_TIM8
#define CH32H417_PWM_USE_TIM8                  FALSE
#endif
#ifndef CH32H417_PWM_USE_TIM9
#define CH32H417_PWM_USE_TIM9                  FALSE
#endif
#ifndef CH32H417_PWM_USE_TIM10
#define CH32H417_PWM_USE_TIM10                 FALSE
#endif
#ifndef CH32H417_PWM_USE_TIM11
#define CH32H417_PWM_USE_TIM11                 FALSE
#endif
#ifndef CH32H417_PWM_USE_TIM12
#define CH32H417_PWM_USE_TIM12                 FALSE
#endif

#ifndef CH32H417_GPT_USE_TIM7
#define CH32H417_GPT_USE_TIM7                  FALSE
#endif
#ifndef CH32H417_GPT_USE_TIM8
#define CH32H417_GPT_USE_TIM8                  FALSE
#endif
#ifndef CH32H417_ICU_USE_TIM3
#define CH32H417_ICU_USE_TIM3                  FALSE
#endif

#ifndef CH32H417_CAN_USE_CAN1
#define CH32H417_CAN_USE_CAN1                  TRUE
#endif
#ifndef CH32H417_CAN_USE_CAN2
#define CH32H417_CAN_USE_CAN2                  FALSE
#endif
#ifndef CH32H417_CAN_USE_CAN3
#define CH32H417_CAN_USE_CAN3                  TRUE
#endif

/* ---- storage / analog / connectivity ---- */
#ifndef CH32H417_SDC_USE_SDIO
#define CH32H417_SDC_USE_SDIO                  TRUE
#endif
#ifndef CH32H417_SDC_USE_SDMMC
#define CH32H417_SDC_USE_SDMMC                 FALSE
#endif
#ifndef CH32H417_ADC_USE_ADC1
#define CH32H417_ADC_USE_ADC1                  TRUE
#endif
#ifndef CH32H417_ADC_USE_ADC2
#define CH32H417_ADC_USE_ADC2                  FALSE
#endif
#ifndef CH32H417_EFL_USE_EFL1
#define CH32H417_EFL_USE_EFL1                  TRUE
#endif
#ifndef CH32H417_USB_USE_USBFS
#define CH32H417_USB_USE_USBFS                 TRUE
#endif
#ifndef CH32H417_RTC_USE_RTC1
#define CH32H417_RTC_USE_RTC1                  TRUE
#endif
#ifndef CH32H417_TRNG_USE_RNG
#define CH32H417_TRNG_USE_RNG                  TRUE
#endif
#ifndef CH32H417_WDG_USE_IWDG
#define CH32H417_WDG_USE_IWDG                  TRUE
#endif
#ifndef CH32H417_WDG_USE_WWDG
#define CH32H417_WDG_USE_WWDG                  FALSE
#endif

/* QSPI2 carries the application image (XIP window 0x70000000).  The
   bootloader enables memory mapped mode on this unit before jumping. */
#ifndef CH32H417_WSPI_USE_QSPI1
#define CH32H417_WSPI_USE_QSPI1                FALSE
#endif
#ifndef CH32H417_WSPI_USE_QSPI2
#define CH32H417_WSPI_USE_QSPI2                TRUE
#endif

/* Unused on this board. */
#ifndef CH32H417_I2S_USE_SPI2
#define CH32H417_I2S_USE_SPI2                  FALSE
#endif
#ifndef CH32H417_I2S_USE_SPI3
#define CH32H417_I2S_USE_SPI3                  FALSE
#endif
#ifndef CH32H417_DAC_USE_DAC1
#define CH32H417_DAC_USE_DAC1                  FALSE
#endif
#ifndef CH32H417_CRY_USE_ECDC
#define CH32H417_CRY_USE_ECDC                  FALSE
#endif

#ifndef CH32H417_CLOCK_480M
#define CH32H417_CLOCK_480M                    FALSE
#endif

#if defined(CH32H417_CLOCK_480M) && (CH32H417_CLOCK_480M == TRUE)
#ifndef CH32H417_SYSPLL_SOURCE
#define CH32H417_SYSPLL_SOURCE  CH32H417_SYSPLL_USBHS
#endif
#ifndef CH32H417_HPRE_DIV
#define CH32H417_HPRE_DIV       1U
#endif
#ifndef CH32H417_FPRE_DIV
#define CH32H417_FPRE_DIV       4U
#endif
#ifndef CH32H417_VDDK_BOOST
#define CH32H417_VDDK_BOOST     TRUE
#endif
#else
#ifndef CH32H417_PLL_MUL
#define CH32H417_PLL_MUL                     12U
#endif
#ifndef CH32H417_FPRE_DIV
#define CH32H417_FPRE_DIV                    2U
#endif
#endif

#if HAL_XIP_ENABLED
#define CH32_QSPI2_NO_RESET TRUE
#define CH32H417_NO_INIT TRUE
#endif
