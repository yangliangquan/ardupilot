/*
   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
/*
   analog capture for IOMCU. This uses direct register access to avoid
   using up a DMA channel and to minimise latency. We capture a single
   sample at a time
 */

#include "ch.h"
#include "hal.h"
#include "analog.h"

#ifdef HAL_DISABLE_ADC_DRIVER

#if HAL_USE_ADC != TRUE
#error "HAL_USE_ADC must be set"
#endif
// we build this file with optimisation to lower the interrupt
// latency.
#pragma GCC optimize("O2")

#if defined(CH32H417)

/*
  CH32H41x variant.

  The ADC is the F1 model (regular group, one conversion at a time, EOC
  flag) but the vendor header names the blocks STATR/CTLR1/CTLR2/SAMPTR1/
  SAMPTR2/RSQR1/RSQR2/RSQR3/RDATAR.

  The sample is taken by polling instead of the end-of-conversion interrupt:
  the shared ADC1_2 vector belongs to the ChibiOS ADC LLD (which the rest of
  this firmware does not use but which is always linked in), and polling one
  conversion from the 20Hz status update costs nothing.  That also keeps the
  IOMCU from needing an ADC DMA channel.

  The board has one servo-rail sense channel (PA2 = ADC1_IN2) and no RSSI
  channel, so VRSSI stays at its 0xFFFF "no data" value.
*/

/* ADC channel of the servo rail sense pin (PA2 -> ADC1_IN2). */
#ifndef IOMCU_VSERVO_ADC_CHANNEL
#define IOMCU_VSERVO_ADC_CHANNEL 2
#endif

#define CH32_ADC_SQ1(ch)        (((uint32_t)(ch) << 0) & ADC_SQ1)
/* longest sample time (41.5 ADC clock cycles at this part's ADCCLK) */
#define CH32_ADC_SAMPLE_TIME    ADC_SampleTime_CyclesMode7
/* bail out rather than hang if a conversion never completes */
#define CH32_ADC_TIMEOUT_LOOPS  100000U

static uint16_t vrssi_val = 0xFFFF;
static uint16_t vservo_val = 0xFFFF;

/* the channel currently programmed into RSQR3 */
static uint8_t current_channel = IOMCU_VSERVO_ADC_CHANNEL;

static void adc_select_channel(uint8_t chan)
{
    current_channel = chan;
    ADC1->RSQR3 = CH32_ADC_SQ1(chan);
}

/*
  initialise ADC capture
 */
void adc_init(void)
{
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_ADC1, ENABLE);

    ADC1->CTLR1 = 0;
    ADC1->CTLR2 = ADC_ADON;

    /* Reset calibration just to be safe.*/
    ADC1->CTLR2 |= ADC_RSTCAL;
    while ((ADC1->CTLR2 & ADC_RSTCAL) != 0) {
    }

    /* Calibration.*/
    ADC1->CTLR2 |= ADC_CAL;
    while ((ADC1->CTLR2 & ADC_CAL) != 0) {
    }

    /* capture one sample at a time: no scan, no continuous mode, no EOC
       interrupt */
    ADC1->CTLR1 = 0;
    ADC1->CTLR2 |= ADC_ADON;
    ADC1->RSQR1 = 0;
    ADC1->RSQR2 = 0;
    adc_select_channel(IOMCU_VSERVO_ADC_CHANNEL);

    /* set the sample time for the servo rail channel */
    if (IOMCU_VSERVO_ADC_CHANNEL < 10) {
        ADC1->SAMPTR2 |= CH32_ADC_SAMPLE_TIME << (3 * IOMCU_VSERVO_ADC_CHANNEL);
    } else {
        ADC1->SAMPTR1 |= CH32_ADC_SAMPLE_TIME << (3 * (IOMCU_VSERVO_ADC_CHANNEL - 10));
    }
}

/*
  enable the RSSI channel (kept for protocol compatibility)
 */
void adc_enable_vrssi(void)
{
}

/*
  disable the RSSI channel (kept for protocol compatibility)
 */
void adc_disable_vrssi(void)
{
}

/*
  start another sample and read the previous one
 */
void adc_sample_channels()
{
    /* a single software-triggered conversion on the selected channel:
       EXTTRIG must be set for SWSTART to be taken */
    ADC1->CTLR2 |= ADC_ADON;
    ADC1->CTLR2 |= (ADC_EXTTRIG | ADC_SWSTART);

    uint32_t loops = CH32_ADC_TIMEOUT_LOOPS;
    while ((ADC1->STATR & ADC_EOC) == 0) {
        if (--loops == 0) {
            return;
        }
    }

    const uint16_t sample = (uint16_t)(ADC1->RDATAR & ADC_RDATAR_DATA);
    ADC1->STATR &= ~(ADC_EOC | ADC_STRT);

    if (current_channel == IOMCU_VSERVO_ADC_CHANNEL) {
        vservo_val = sample;
    } else {
        vrssi_val = sample;
    }

    /* only the servo rail is sampled on this board */
    adc_select_channel(IOMCU_VSERVO_ADC_CHANNEL);
}

/*
  capture VSERVO in mV
 */
uint16_t adc_vservo(void)
{
    return vservo_val;
}

/*
  capture VRSSI in mV
 */
uint16_t adc_vrssi(void)
{
    return vrssi_val;
}

#else // CH32H417

extern "C" {
    extern void Vector88();
}

#define STM32_ADC1_NUMBER 18
#define STM32_ADC1_HANDLER Vector88

const uint32_t VSERVO_CHANNEL = ADC_SQR3_SQ1_N(ADC_CHANNEL_IN4);
const uint32_t VRSSI_CHANNEL = ADC_SQR3_SQ1_N(ADC_CHANNEL_IN5);

static uint16_t vrssi_val = 0xFFFF;
static uint16_t vservo_val = 0xFFFF;
static bool sample_vrssi_enable = true;
static bool sampling_vservo = true;

/*
  initialise ADC capture
 */
void adc_init(void)
{
    rccEnableADC1(true);
    ADC1->CR1 = 0;
    ADC1->CR2 = ADC_CR2_ADON;

    /* Reset calibration just to be safe.*/
    ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_RSTCAL;
    while ((ADC1->CR2 & ADC_CR2_RSTCAL) != 0)
      ;

    /* Calibration.*/
    ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_CAL;
    while ((ADC1->CR2 & ADC_CR2_CAL) != 0)
      ;

    /* set channels 4 and 5 for 28.5us sample time */
    ADC1->SMPR2 = ADC_SMPR2_SMP_AN4(ADC_SAMPLE_28P5) | ADC_SMPR2_SMP_AN5(ADC_SAMPLE_28P5);

    /* capture one sample at a time */
    ADC1->SQR1 = 0;
    ADC1->SQR2 = 0;

    ADC1->CR1 |= ADC_CR1_EOCIE;

    nvicEnableVector(STM32_ADC1_NUMBER, STM32_ADC_ADC1_IRQ_PRIORITY);
}

/*
  capture VSERVO in mV
 */
void adc_enable_vrssi(void)
{
    sample_vrssi_enable = true;
}

/*
  don't capture VRSSI
 */
void adc_disable_vrssi(void)
{
    sample_vrssi_enable = false;
}

/*
  capture one sample on a channel
 */
void adc_sample_channels()
{
    chSysLock();

    if (ADC1->SR & ADC_SR_STRT) {
        return; // still waiting for sample
    }

    /* capture another sample */
    ADC1->CR2 |= ADC_CR2_ADON;

    chSysUnlock();
}

/*
  capture VSERVO in mV
 */
uint16_t adc_vservo(void)
{
    return vservo_val;
}

/*
  capture VRSSI in mV
 */
uint16_t adc_vrssi(void)
{
    return vrssi_val;
}

static void adc_read_sample()
{
    if (ADC1->SR & ADC_SR_EOC) {

        ADC1->SR &= ~(ADC_SR_EOC | ADC_SR_STRT);

        if (sampling_vservo) {
            vservo_val = ADC1->DR;
            if (sample_vrssi_enable) {
                /* capture another sample */
                ADC1->SQR3 = VRSSI_CHANNEL;
                ADC1->CR2 |= ADC_CR2_ADON;
                sampling_vservo = false;
            }
        } else {
            vrssi_val = ADC1->DR;
            ADC1->SQR3 = VSERVO_CHANNEL;
            sampling_vservo = true;
        }
    }
}

OSAL_IRQ_HANDLER(STM32_ADC1_HANDLER) {
    OSAL_IRQ_PROLOGUE();

    chSysLockFromISR();

    adc_read_sample();

    chSysUnlockFromISR();

    OSAL_IRQ_EPILOGUE();
}

#endif // CH32H417

#else
#include <AP_HAL/AP_HAL.h>

extern const AP_HAL::HAL& hal;

AP_HAL::AnalogSource *vrssi;

void adc_init(void)
{
    vrssi = hal.analogin->channel(HAL_IOMCU_RSSI_ADC_CHANNEL);
}

/*
  unused stub methods
 */
void adc_enable_vrssi(void) {}
void adc_disable_vrssi(void) {}
void adc_sample_channels() {}

/*
  capture VSERVO in mV
 */
uint16_t adc_vservo(void)
{
    return hal.analogin->servorail_voltage() * 1000;
}

/*
  capture VRSSI in mV
 */
uint16_t adc_vrssi(void)
{
    return vrssi->voltage_average() * 1000;
}

#endif // HAL_DISABLE_ADC_DRIVER
