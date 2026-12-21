/*
 * CH32H417 (QingKe V5F) board initialisation for AP_HAL_ChibiOS.
 *
 * This is the RISC-V replacement for hwdef/common/board.c, which is written
 * against the STM32 GPIO register layout (MODER/OTYPER/OSPEEDR/PUPDR/ODR/
 * AFRx).  The CH32H417 has GPIOA..GPIOF with CFGLR/CFGHR and a separate
 * AFIO block holding GPIOx_AFLR/AFHR.
 *
 * The hwdef generator emits VAL_GPIOx_AFRL/AFRH using
 *   PIN_AFIO_AF(n, v) == (v) << ((n % 8) * 4)
 * which is exactly the CH32H417 AFIO nibble layout, so the AF mux tables
 * are written to AFIO verbatim.  The remaining STM32-style bitfields are
 * translated into iomode_t values and applied through the adapt-417 PAL
 * driver, which owns the CFGLR/CFGHR and AFIO programming details.
 */

#include "hal.h"
#include "board.h"
#include "hwdef.h"
#include "stm32_util.h"
#include "usbcfg.h"
#include "watchdog.h"

#if defined(CH32H417)
/* PFIC at 0xE000E000: IRER[8] at offset 0x180 disables IRQs,
   IPRR[8] at offset 0x280 clears pending flags. */
#define CH32_PFIC_IRER_BASE   0xE000E180U
#define CH32_PFIC_IPRR_BASE   0xE000E280U
#endif

#if defined(CH32H417)

/*
 * Clock tree policy for __early_init().
 *
 * The flight image executes in place from the QSPI2 XIP window, but the
 * tree set up by the V3F stub / bootloader (400M SYSCLK / 100M HCLK) is
 * not the target configuration: __early_init() rebuilds it unconditionally
 * to SYSCLK 300MHz / HCLK 150MHz through ch32_clock_init_300m(), which
 * follows the vendor sequence (back to HSI first, then reprogram the PLL
 * and prescalers, flash latency before the PLL switch-back).  Note that
 * if the QSPI2/XIP clock is derived from HCLK, raising HCLK 100M -> 150M
 * also raises the XIP read frequency; the flash timing must tolerate it.
 */

typedef struct {
    GPIO_TypeDef      *gpio;
    volatile uint32_t *aflr;
    volatile uint32_t *afhr;
    uint32_t           moder;
    uint32_t           otyper;
    uint32_t           pupdr;
    uint32_t           odr;
    uint32_t           afrl;
    uint32_t           afrh;
} ch32_gpio_port_t;

#define CH32_GPIO_PORT(x) {                                                  \
    GPIO##x,                                                                 \
    &AFIO->GPIO##x##_AFLR, &AFIO->GPIO##x##_AFHR,                            \
    VAL_GPIO##x##_MODER, VAL_GPIO##x##_OTYPER, VAL_GPIO##x##_PUPDR,          \
    VAL_GPIO##x##_ODR, VAL_GPIO##x##_AFRL, VAL_GPIO##x##_AFRH                 \
}

static const ch32_gpio_port_t ch32_gpio_ports[] = {
    CH32_GPIO_PORT(A),
    CH32_GPIO_PORT(B),
    CH32_GPIO_PORT(C),
    CH32_GPIO_PORT(D),
    CH32_GPIO_PORT(E),
    CH32_GPIO_PORT(F),
};

#define CH32_GPIO_PORT_COUNT (sizeof(ch32_gpio_ports) / sizeof(ch32_gpio_ports[0]))

static void ch32_gpio_clock_enable(void)
{
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_AFIO  |
                          RCC_HB2Periph_GPIOA |
                          RCC_HB2Periph_GPIOB |
                          RCC_HB2Periph_GPIOC |
                          RCC_HB2Periph_GPIOD |
                          RCC_HB2Periph_GPIOE |
                          RCC_HB2Periph_GPIOF,
                          ENABLE);
}

/*
 * In an XIP image the bootloader has already muxed the QSPI2 pads and the
 * application is executing out of that window.  palSetPadMode() is not a
 * no-op even when the new value equals the old one: set_pad_mode() runs
 * GPIO_PinAFConfig() followed by GPIO_Init(), which briefly drops the
 * alternate function and breaks instruction fetch.  Those pads must be
 * left completely untouched here.
 *
 * The line macros are emitted by the hwdef generator from the pin labels
 * in hwdef.dat, and only exist in the application (XIP) build; the
 * bootloader build is guarded out by HAL_XIP_ENABLED.
 */
#if defined(HAL_XIP_ENABLED) && HAL_XIP_ENABLED && defined(HAL_GPIO_PIN_QSPI2_SCK)
static const ioline_t ch32_xip_lines[] = {
    HAL_GPIO_PIN_QSPI2_SCK,
    HAL_GPIO_PIN_QSPI2_SCSN,
    HAL_GPIO_PIN_QSPI2_SCSXN,
    HAL_GPIO_PIN_QSPI2_SIO0,
    HAL_GPIO_PIN_QSPI2_SIO1,
    HAL_GPIO_PIN_QSPI2_SIO2,
    HAL_GPIO_PIN_QSPI2_SIO3,
    HAL_GPIO_PIN_QSPI2_SIOX0,
    HAL_GPIO_PIN_QSPI2_SIOX1,
    HAL_GPIO_PIN_QSPI2_SIOX2,
    HAL_GPIO_PIN_QSPI2_SIOX3,
};

#define CH32_XIP_LINES_COUNT (sizeof(ch32_xip_lines) / sizeof(ch32_xip_lines[0]))

static unsigned ch32_is_xip_pad(GPIO_TypeDef *gpio, unsigned pin)
{
    for (unsigned i = 0U; i < CH32_XIP_LINES_COUNT; i++) {
        if ((PAL_PORT(ch32_xip_lines[i]) == gpio) &&
            (PAL_PAD(ch32_xip_lines[i]) == pin)) {
            return 1U;
        }
    }
    return 0U;
}
#else
#define ch32_is_xip_pad(gpio, pin) 0U
#endif

/* Apply the hwdef pin table, except for the QSPI2 pads in an XIP image.
   The bootloader build has no XIP lines and applies the full table. */
static void ch32_gpio_init(void)
{
    unsigned port_i;

    ch32_gpio_clock_enable();

    for (port_i = 0U; port_i < CH32_GPIO_PORT_COUNT; port_i++) {
        const ch32_gpio_port_t *p = &ch32_gpio_ports[port_i];
        unsigned pin;

        /* Identical nibble layout: AFRL/AFRH -> GPIOx_AFLR/AFHR.
           The PAL driver rewrites the nibble of each alternate-function
           pin through GPIO_PinAFConfig(), but that helper is a read-
           modify-write on a single nibble, so the rest of the table
           survives.  The values are identical by construction. */
        uint32_t aflr = p->afrl;
        uint32_t afhr = p->afrh;
#if defined(HAL_XIP_ENABLED) && HAL_XIP_ENABLED && defined(HAL_GPIO_PIN_QSPI2_SCK)
        /* Keep the bootloader's mux nibble on the QSPI2 pads instead of
           overwriting the whole register while the CPU fetches through
           them.  The generated table should agree, but the XIP handover
           is what actually matters here. */
        for (pin = 0U; pin < 16U; pin++) {
            if (ch32_is_xip_pad(p->gpio, pin)) {
                if (pin < 8U) {
                    const uint32_t mask = 0x0FU << (pin * 4U);
                    aflr = (aflr & ~mask) | (*p->aflr & mask);
                } else {
                    const uint32_t mask = 0x0FU << ((pin - 8U) * 4U);
                    afhr = (afhr & ~mask) | (*p->afhr & mask);
                }
            }
        }
#endif
        *p->aflr = aflr;
        *p->afhr = afhr;

        for (pin = 0U; pin < 16U; pin++) {
            /* palSetPadMode() briefly drops the alternate function on
               these pads (GPIO_PinAFConfig + GPIO_Init), which breaks
               instruction fetch from the QSPI2 XIP window. */
            if (ch32_is_xip_pad(p->gpio, pin)) {
                continue;
            }

            const uint32_t m  = (p->moder  >> (pin * 2U)) & 3U;
            const uint32_t ot = (p->otyper >> pin) & 1U;
            const uint32_t pu = (p->pupdr  >> (pin * 2U)) & 3U;
            const uint32_t af = (pin < 8U)
                              ? ((p->afrl >> ((pin % 8U) * 4U)) & 0x0FU)
                              : ((p->afrh >> ((pin % 8U) * 4U)) & 0x0FU);
            iomode_t mode;

            switch (m) {
            case 0U: /* input */
                if (pu == 1U) {
                    mode = PAL_MODE_INPUT_PULLUP;
                } else if (pu == 2U) {
                    mode = PAL_MODE_INPUT_PULLDOWN;
                } else {
                    mode = PAL_MODE_INPUT;
                }
                break;
            case 1U: /* gpio output */
                mode = ot ? PAL_MODE_OUTPUT_OPENDRAIN : PAL_MODE_OUTPUT_PUSHPULL;
                break;
            case 2U: /* alternate function */
                mode = ot ? PAL_MODE_ALTERNATE_OPENDRAIN(af)
                          : PAL_MODE_ALTERNATE(af);
                break;
            default: /* analog */
                mode = PAL_MODE_INPUT_ANALOG;
                break;
            }

            palSetPadMode(p->gpio, pin, mode);

            /* GPIO_Init() drives BSHR/BCR from the mode for IPU/IPD pins,
               and ODR is meaningless for AF and analog pins.  Writing ODR
               for every pad would silently turn every pull-up input into a
               pull-down/floating one, so only drive plain GPIO outputs. */
            if (m == 1U) {
                if ((p->odr >> pin) & 1U) {
                    palSetPad(p->gpio, pin);
                } else {
                    palClearPad(p->gpio, pin);
                }
            }
        }
    }
}

/*
 * Clock tree selection.  The default 300MHz/150MHz tree is the one
 * described by ch32h417_mcuconf.h; set CH32H417_CLOCK_480M to 1 (for
 * example from hwdef.dat) to build the redundant 480MHz/120MHz tree
 * instead.  The frequency macros in ch32h417_mcuconf.h must match the
 * selected tree, see ch32_clock_init_480m().
 */
#ifndef CH32H417_CLOCK_480M
#define CH32H417_CLOCK_480M 0
#endif

#ifdef CH32H415xx
static void ch32_clock_init_480m(void)
{
    /*
     * Reset the clock configuration to the default state (HSI as SYSCLK,
     * PLLs released, registers back to reset values). This is the vendor
     * SystemInit() preamble, taken from ch32h417_clock_init().
     */
    RCC->CTLR |= (uint32_t)0x00000001;
    RCC->CFGR0 &= (uint32_t)0x305C0000;
    CH32H417_DSB();
    while ((RCC->CFGR0 & (uint32_t)RCC_SWS) != (uint32_t)0x00) {
    }
    RCC->CFGR0 &= (uint32_t)0xFFBFFFFF;
    RCC->PLLCFGR &= (uint32_t)0x7FFFFFFF;
    RCC->CTLR &= (uint32_t)0x6AA6FFFF;
    RCC->CTLR &= (uint32_t)0xFFFBFFFF;
    RCC->PLLCFGR &= (uint32_t)0x0FFFC000;
    RCC->PLLCFGR |= (uint32_t)0x00000004;
    RCC->INTR = 0x00FF0000;
    RCC->CFGR2 &= 0x0C600000;
    RCC->PLLCFGR2 &= 0xFFF0E080;
    RCC->PLLCFGR2 |= 0x00080020;

    /*
     * VDDK = 1.25V.  The vendor and hal_lld.c program it before the PLL
     * is started; the 480MHz V5F core is only rated for that voltage.
     */
    {
        volatile uint32_t *cfgr0 = (volatile uint32_t *)SYS_CFGR0_BASE;
        uint32_t vddk = *cfgr0;

        vddk &= ~(0x7U << 4);
        vddk |= (0x5U << 4);
        *cfgr0 = vddk;
        CH32H417_DSB();
    }

    /* Enable HSE and wait for it to stabilize. */
    {
        uint32_t start_up_counter = 0U;
        uint32_t hse_status;

        RCC->CTLR |= (uint32_t)RCC_HSEON;
        CH32H417_DSB();
        do {
            hse_status = RCC->CTLR & RCC_HSERDY;
            start_up_counter++;
        } while ((hse_status == 0U) && (start_up_counter != HSE_STARTUP_TIMEOUT));

        if ((RCC->CTLR & RCC_HSERDY) == RESET) {
            /* HSE start-up failed: stay on HSI, the system will run at
               the reset clock frequency. */
            return;
        }
    }

    /* USBHS PLL: 25MHz HSE reference, fixed 480MHz output. */
    RCC->PLLCFGR2 &= (uint32_t)~RCC_USBHSPLL_REFSEL;
    RCC->PLLCFGR2 |= (uint32_t)RCC_USBHSPLL_REFSEL_25MHZ;
    RCC->PLLCFGR2 &= (uint32_t)~RCC_USBHSPLLSRC;
    RCC->PLLCFGR2 |= (uint32_t)RCC_USBHSPLLSRC_HSE;
    CH32H417_DSB();
    while ((RCC->PLLCFGR2 & (uint32_t)RCC_USBHSPLLSRC) !=
           (uint32_t)RCC_USBHSPLLSRC_HSE) {
    }

    /* Enable the USBHS PLL and wait for it to lock. */
    RCC->CTLR |= RCC_USBHS_PLLON;
    CH32H417_DSB();
    while ((RCC->CTLR & RCC_USBHS_PLLRDY) != (uint32_t)RCC_USBHS_PLLRDY) {
    }

    /* Select the USBHS PLL as the system PLL source. */
    RCC->PLLCFGR &= (uint32_t)~RCC_SYSPLL_GATE;
    RCC->PLLCFGR &= (uint32_t)~RCC_SYSPLL_SEL;
    RCC->PLLCFGR |= (uint32_t)RCC_SYSPLL_USBHS;
    CH32H417_DSB();
    while ((RCC->PLLCFGR & (uint32_t)RCC_SYSPLL_SEL) !=
           (uint32_t)RCC_SYSPLL_USBHS) {
    }

    /* Configure prescalers:
     *   HPRE_DIV1 -> V5F core = SYSCLK = 480MHz
     *   FPRE_DIV4 -> HCLK = SYSCLK / 4 = 120MHz
     */
    RCC->CFGR0 &= (uint32_t)~RCC_HPRE;
    RCC->CFGR0 |= (uint32_t)RCC_HPRE_DIV1;
    RCC->CFGR0 &= (uint32_t)~RCC_FPRE;
    RCC->CFGR0 |= (uint32_t)RCC_FPRE_DIV4;

    /* Configure the flash clock for HCLK=120MHz: HCLK/2. */
    FLASH->ACTLR = (FLASH->ACTLR & ~((uint32_t)FLASH_ACTLR_SCK_CFG)) |
                   (uint32_t)FLASH_ACTLR_LATENCY_HCLK_DIV2;
    CH32H417_DSB();

    /* Switch SYSCLK to the PLL output. */
    RCC->PLLCFGR |= (uint32_t)RCC_SYSPLL_GATE;
    RCC->CFGR0 &= (uint32_t)~RCC_SW;
    RCC->CFGR0 |= (uint32_t)RCC_SW_PLL;
    CH32H417_DSB();
    while ((RCC->CFGR0 & (uint32_t)RCC_SWS) != (uint32_t)0x08) {
    }
}

#else

#if !CH32H417_CLOCK_480M
/*
 * Configure the clock tree for SYSCLK=300MHz, HCLK=150MHz.
 *
 * Clock path: HSE(25MHz) -> PLL_SRC_DIV=1 -> PLL_MUL=12 -> SYSCLK=300MHz
 *             HPRE_DIV1 -> V5F core = 300MHz
 *             FPRE_DIV2 -> HCLK = 150MHz
 *
 * This runs before .data/.bss are initialized (see crt0.S:223), so only
 * register and rodata operations are allowed.  Like the __early_init() it
 * is called from (.wflow3, common_ch32.ld), it executes from the XIP flash
 * window: the vendor preamble switches SYSCLK back to HSI first, so the
 * fetch path only slows down, never glitches.
 */
static void ch32_clock_init_300m(void)
{
    /*
     * Reset the clock configuration to the default state (HSI as SYSCLK,
     * PLLs released, registers back to reset values). This is the vendor
     * SystemInit() preamble, taken from ch32h417_clock_init().
     */
    RCC->CTLR |= (uint32_t)0x00000001;
    RCC->CFGR0 &= (uint32_t)0x305C0000;
    CH32H417_DSB();
    while ((RCC->CFGR0 & (uint32_t)RCC_SWS) != (uint32_t)0x00) {
    }
    RCC->CFGR0 &= (uint32_t)0xFFBFFFFF;
    RCC->PLLCFGR &= (uint32_t)0x7FFFFFFF;
    RCC->CTLR &= (uint32_t)0x6AA6FFFF;
    RCC->CTLR &= (uint32_t)0xFFFBFFFF;
    RCC->PLLCFGR &= (uint32_t)0x0FFFC000;
    RCC->PLLCFGR |= (uint32_t)0x00000004;
    RCC->INTR = 0x00FF0000;
    RCC->CFGR2 &= 0x0C600000;
    RCC->PLLCFGR2 &= 0xFFF0E080;
    RCC->PLLCFGR2 |= 0x00080020;

    /* Enable HSE and wait for it to stabilize. */
    {
        uint32_t start_up_counter = 0U;
        uint32_t hse_status;

        RCC->CTLR |= (uint32_t)RCC_HSEON;
        CH32H417_DSB();
        do {
            hse_status = RCC->CTLR & RCC_HSERDY;
            start_up_counter++;
        } while ((hse_status == 0U) && (start_up_counter != HSE_STARTUP_TIMEOUT));

        if ((RCC->CTLR & RCC_HSERDY) == RESET) {
            /* HSE start-up failed: stay on HSI, the system will run at
               the reset clock frequency. */
            return;
        }
    }

    /* Configure the main PLL:
     *   PLL_SRC_DIV = 1 (encoded as 0 in the register)
     *   PLL_MUL = 12 (encoded as 0x0B in PLLMUL[4:0])
     *   PLL source = HSE
     */
    RCC->PLLCFGR &= (uint32_t)~RCC_PLLMUL;
    RCC->PLLCFGR |= (uint32_t)0x0BU;  /* x12 */
    RCC->PLLCFGR &= (uint32_t)~RCC_PLL_SRC_DIV;
    RCC->PLLCFGR |= (uint32_t)0x00U;  /* DIV1 (encoded as 0) */
    RCC->PLLCFGR &= (uint32_t)~RCC_PLLSRC;
    RCC->PLLCFGR |= (uint32_t)RCC_PLLSRC_HSE;
    CH32H417_DSB();
    while ((RCC->PLLCFGR & (uint32_t)RCC_PLLSRC) != (uint32_t)RCC_PLLSRC_HSE) {
    }

    /* Enable the main PLL and wait for it to lock. */
    RCC->CTLR |= RCC_PLLON;
    CH32H417_DSB();
    while ((RCC->CTLR & RCC_PLLRDY) != (uint32_t)RCC_PLLRDY) {
    }

    /* Select the main PLL as the system PLL source (SYSPLL_SEL = 0). */
    RCC->PLLCFGR &= (uint32_t)~RCC_SYSPLL_GATE;
    RCC->PLLCFGR &= (uint32_t)~RCC_SYSPLL_SEL;
    CH32H417_DSB();
    while ((RCC->PLLCFGR & (uint32_t)RCC_SYSPLL_SEL) != (uint32_t)0x00) {
    }

    /* Configure prescalers:
     *   HPRE_DIV1 -> V5F core = SYSCLK = 300MHz
     *   FPRE_DIV2 -> HCLK = SYSCLK / 2 = 150MHz
     */
    RCC->CFGR0 &= (uint32_t)~RCC_HPRE;
    RCC->CFGR0 |= (uint32_t)RCC_HPRE_DIV1;
    RCC->CFGR0 &= (uint32_t)~RCC_FPRE;
    RCC->CFGR0 |= (uint32_t)RCC_FPRE_DIV2;

    /* Configure flash latency for HCLK=150MHz.
     * HCLK <= 150MHz requires FLASH_ACTLR_LATENCY_HCLK_DIV4.
     */
    FLASH->ACTLR = (FLASH->ACTLR & ~((uint32_t)FLASH_ACTLR_SCK_CFG)) |
                   (uint32_t)FLASH_ACTLR_LATENCY_HCLK_DIV1;
    CH32H417_DSB();

    /* Switch SYSCLK to the PLL output. */
    RCC->PLLCFGR |= (uint32_t)RCC_SYSPLL_GATE;
    RCC->CFGR0 &= (uint32_t)~RCC_SW;
    RCC->CFGR0 |= (uint32_t)RCC_SW_PLL;
    CH32H417_DSB();
    while ((RCC->CFGR0 & (uint32_t)RCC_SWS) != (uint32_t)0x08) {
    }
}

#endif /* !CH32H417_CLOCK_480M */

#if CH32H417_CLOCK_480M
/*
 * Redundant clock tree for SYSCLK=480MHz, HCLK=120MHz.
 *
 * HSE (25MHz) cannot reach 480MHz through the main PLL (x19.2 is not an
 * available multiplier), so this tree uses the fixed 480MHz USBHS PLL as
 * the system PLL, following the vendor
 * SetSYSCLK_480M_CoreCLK_V5F_480M_V3F_120M_HSE() sequence:
 *
 *   HSE(25MHz) -> USBHS PLL (fixed) -> SYSCLK = 480MHz
 *              -> HPRE_DIV1 -> V5F core = 480MHz
 *              -> FPRE_DIV4 -> HCLK = 120MHz
 *
 * A V5F core above 400MHz requires VDDK = 1.25V, programmed before the
 * PLL is enabled (the same setting hal_lld.c applies for
 * CH32H417_VDDK_BOOST).  HCLK=120MHz requires the HCLK/2 flash clock.
 *
 * Like ch32_clock_init_300m() this runs from crt0 before .data/.bss are
 * initialized, and it executes from the XIP flash window: the vendor
 * preamble switches SYSCLK back to HSI first, so the fetch path only
 * slows down, never glitches.
 *
 * Selecting this tree requires ch32h417_mcuconf.h to match it:
 *   CH32H417_SYSPLL_SOURCE = CH32H417_SYSPLL_USBHS
 *   CH32H417_HPRE_DIV      = 1
 *   CH32H417_FPRE_DIV      = 4
 *   CH32H417_VDDK_BOOST    = TRUE
 * Otherwise the compile-time CH32H417_HCLK (150MHz) disagrees with the
 * hardware and hal_lld_init() asserts.
 */
static void ch32_clock_init_480m(void)
{
    /*
     * Reset the clock configuration to the default state (HSI as SYSCLK,
     * PLLs released, registers back to reset values). This is the vendor
     * SystemInit() preamble, taken from ch32h417_clock_init().
     */
    RCC->CTLR |= (uint32_t)0x00000001;
    RCC->CFGR0 &= (uint32_t)0x305C0000;
    CH32H417_DSB();
    while ((RCC->CFGR0 & (uint32_t)RCC_SWS) != (uint32_t)0x00) {
    }
    RCC->CFGR0 &= (uint32_t)0xFFBFFFFF;
    RCC->PLLCFGR &= (uint32_t)0x7FFFFFFF;
    RCC->CTLR &= (uint32_t)0x6AA6FFFF;
    RCC->CTLR &= (uint32_t)0xFFFBFFFF;
    RCC->PLLCFGR &= (uint32_t)0x0FFFC000;
    RCC->PLLCFGR |= (uint32_t)0x00000004;
    RCC->INTR = 0x00FF0000;
    RCC->CFGR2 &= 0x0C600000;
    RCC->PLLCFGR2 &= 0xFFF0E080;
    RCC->PLLCFGR2 |= 0x00080020;

    /*
     * VDDK = 1.25V.  The vendor and hal_lld.c program it before the PLL
     * is started; the 480MHz V5F core is only rated for that voltage.
     */
    {
        volatile uint32_t *cfgr0 = (volatile uint32_t *)SYS_CFGR0_BASE;
        uint32_t vddk = *cfgr0;

        vddk &= ~(0x7U << 4);
        vddk |= (0x5U << 4);
        *cfgr0 = vddk;
        CH32H417_DSB();
    }

    /* Enable HSE and wait for it to stabilize. */
    {
        uint32_t start_up_counter = 0U;
        uint32_t hse_status;

        RCC->CTLR |= (uint32_t)RCC_HSEON;
        CH32H417_DSB();
        do {
            hse_status = RCC->CTLR & RCC_HSERDY;
            start_up_counter++;
        } while ((hse_status == 0U) && (start_up_counter != HSE_STARTUP_TIMEOUT));

        if ((RCC->CTLR & RCC_HSERDY) == RESET) {
            /* HSE start-up failed: stay on HSI, the system will run at
               the reset clock frequency. */
            return;
        }
    }

    /* USBHS PLL: 25MHz HSE reference, fixed 480MHz output. */
    RCC->PLLCFGR2 &= (uint32_t)~RCC_USBHSPLL_REFSEL;
    RCC->PLLCFGR2 |= (uint32_t)RCC_USBHSPLL_REFSEL_25MHZ;
    RCC->PLLCFGR2 &= (uint32_t)~RCC_USBHSPLLSRC;
    RCC->PLLCFGR2 |= (uint32_t)RCC_USBHSPLLSRC_HSE;
    CH32H417_DSB();
    while ((RCC->PLLCFGR2 & (uint32_t)RCC_USBHSPLLSRC) !=
           (uint32_t)RCC_USBHSPLLSRC_HSE) {
    }

    /* Enable the USBHS PLL and wait for it to lock. */
    RCC->CTLR |= RCC_USBHS_PLLON;
    CH32H417_DSB();
    while ((RCC->CTLR & RCC_USBHS_PLLRDY) != (uint32_t)RCC_USBHS_PLLRDY) {
    }

    /* Select the USBHS PLL as the system PLL source. */
    RCC->PLLCFGR &= (uint32_t)~RCC_SYSPLL_GATE;
    RCC->PLLCFGR &= (uint32_t)~RCC_SYSPLL_SEL;
    RCC->PLLCFGR |= (uint32_t)RCC_SYSPLL_USBHS;
    CH32H417_DSB();
    while ((RCC->PLLCFGR & (uint32_t)RCC_SYSPLL_SEL) !=
           (uint32_t)RCC_SYSPLL_USBHS) {
    }

    /* Configure prescalers:
     *   HPRE_DIV1 -> V5F core = SYSCLK = 480MHz
     *   FPRE_DIV4 -> HCLK = SYSCLK / 4 = 120MHz
     */
    RCC->CFGR0 &= (uint32_t)~RCC_HPRE;
    RCC->CFGR0 |= (uint32_t)RCC_HPRE_DIV1;
    RCC->CFGR0 &= (uint32_t)~RCC_FPRE;
    RCC->CFGR0 |= (uint32_t)RCC_FPRE_DIV4;

    /* Configure the flash clock for HCLK=120MHz: HCLK/2. */
    FLASH->ACTLR = (FLASH->ACTLR & ~((uint32_t)FLASH_ACTLR_SCK_CFG)) |
                   (uint32_t)FLASH_ACTLR_LATENCY_HCLK_DIV1;
    CH32H417_DSB();

    /* Switch SYSCLK to the PLL output. */
    RCC->PLLCFGR |= (uint32_t)RCC_SYSPLL_GATE;
    RCC->CFGR0 &= (uint32_t)~RCC_SW;
    RCC->CFGR0 |= (uint32_t)RCC_SW_PLL;
    CH32H417_DSB();
    while ((RCC->CFGR0 & (uint32_t)RCC_SWS) != (uint32_t)0x08) {
    }
}

#endif /* CH32H417_CLOCK_480M */

#endif

/* Called from crt0 before .data/.bss are set up (see crt0.S:223).  Only
   register/rodata operations are allowed here.  The full GPIO table is
   applied from boardInit(), after static data is valid; ch32_gpio_ports
   lives in flash either way. */
void __early_init(void)
{
    /*
     * Blank the PFIC on entry as a safety net in case a bootloader
     * upgrade forgets.  port_disable() + PFIC clear is the
     * responsibility of the bootloader before jumping, but doing it
     * here costs nothing (mstatus.MIE is already clear from crt0) and
     * protects against stale bootloader firmware.
     */
    {
        volatile uint32_t *irer = (volatile uint32_t *)CH32_PFIC_IRER_BASE;
        volatile uint32_t *iprr = (volatile uint32_t *)CH32_PFIC_IPRR_BASE;
        for (unsigned i = 0; i < 8; i++) {
            irer[i] = 0xFFFFFFFFU;
            iprr[i] = 0xFFFFFFFFU;
        }
        __asm volatile("fence.i");
    }

    ch32_gpio_clock_enable();
#if CH32H417_CLOCK_480M || defined(CH32H415xx)
    ch32_clock_init_480m();
#else
    ch32_clock_init_300m();
#endif
}

void boardInit(void)
{
    ch32_gpio_init();
    HAL_BOARD_INIT_HOOK_CALL;
}

/*
 * Late initialization - the CH32 counterpart of board.c::__late_init().
 *
 * crt0.S calls this hook after DATA/BSS are in place and before the C++
 * constructors (crt0.S:280).  crt1.c supplies a WEAK *empty* default, so
 * leaving it undefined links perfectly cleanly but silently skips the
 * entire HAL and RTOS startup.  In particular boardInit() is reached from
 * halInit(), so without this hook the whole hwdef pin table is never
 * applied either.  This is a boot-time-only failure: no compiler or
 * linker diagnostic can catch it.
 */
void __late_init(void)
{
    /* hal_lld_init(), palInit() and every enabled xxxInit() (sd, spi, i2c,
       pwm, adc, usb, sdu, wspi, trng, wdg, st), then boardInit(). */
    halInit();

    /* Kernel, idle thread, current-thread context and the ST timebase. */
    chSysInit();

    /* No STM32 RNG peripheral here: HAL_USE_TRNG provides TRNGD1 and
       halInit() already called trngInit(), so the upstream RNG->CR block
       has no counterpart. */

    /* Latch the reset flags before anything clears them.  On this port
       WDG_RESET_STATUS is RCC->RSTSCKR, so this is real functionality,
       not a no-op. */
    stm32_watchdog_save_reason();
#ifndef HAL_BOOTLOADER_BUILD
    stm32_watchdog_clear_reason();
#endif

#if CH_CFG_USE_HEAP == TRUE
    /* Sets up the extra memory heaps and, importantly, the 6 KiB
       DMA-reserve heap used by malloc_dma(). */
    malloc_init();
#endif

#ifdef HAL_USB_PRODUCT_ID
    /* Fill in the manufacturer/product/serial USB descriptor strings
       (%BOARD%/%SERIAL% substitution). */
    setup_usb_strings();
#endif

    /* No stm32_flash_set_NRST_MODE() counterpart: this port has no
       option-byte flash interface (HAL_NO_FLASH_SUPPORT). */
}

#endif /* CH32H417 */
