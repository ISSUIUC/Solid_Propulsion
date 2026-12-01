/**
  * @file    daq_board.h
  * @brief   Board wiring for the DAQ: two SPI buses, one ADC on each (issue #49).
  *
  *   Thermocouple ADC: TI ADS7066 (8 thermocouple amps)                -> SPI1
  *   Load cell + pressure transducer ADC: TI ADS1235 (24-bit, PGA)     -> SPI2
  *
  * SPI pins are from the schematic (confirmed 2026-11-30). Both buses use the standard
 * AF5 pins for SPI1 and SPI2.
 *
 * If a pin is ever unconfirmed again, set DAQ_BOARD_PINS_CONFIRMED to 0: the firmware
 * still builds (main must always compile) but never touches the SPI or chip select
 * pins, and the collection loop reports every sample as invalid.
 *
 * ADC wiring below is from the schematic (2026-11-30). Hardware issue: the ADS1235
 * START pin is unconnected (see Bus B).
 */
#ifndef DAQ_BOARD_H
#define DAQ_BOARD_H

#include "stm32h7xx_hal.h"
#include "ads1235.h"

#ifndef DAQ_BOARD_PINS_CONFIRMED
#define DAQ_BOARD_PINS_CONFIRMED 1 /* SPI pins below match the schematic */
#endif

#if !DAQ_BOARD_PINS_CONFIRMED
#warning "DAQ_BOARD_PINS_CONFIRMED is 0: ADCs are disabled"
#endif

/* ---- Bus A: thermocouple ADC (ADS7066), schematic nets T_ADC_* ---------------
   PA4 T_ADC_CS, PA5 T_ADC_SCK, PA6 T_ADC_MISO, PA7 T_ADC_MOSI */
#define DAQ_SPI_TC_INSTANCE   SPI1
#define DAQ_SPI_TC_CLK_ENABLE() __HAL_RCC_SPI1_CLK_ENABLE()
#define DAQ_SPI_TC_AF         GPIO_AF5_SPI1
#define DAQ_SPI_TC_SCK_PORT   GPIOA
#define DAQ_SPI_TC_SCK_PIN    GPIO_PIN_5
#define DAQ_SPI_TC_MISO_PORT  GPIOA
#define DAQ_SPI_TC_MISO_PIN   GPIO_PIN_6
#define DAQ_SPI_TC_MOSI_PORT  GPIOA
#define DAQ_SPI_TC_MOSI_PIN   GPIO_PIN_7
#define DAQ_CS_TC_PORT        GPIOA /* software chip select, active low */
#define DAQ_CS_TC_PIN         GPIO_PIN_4

/* ---- Bus B: load cell + pressure transducer ADC (ADS1235), nets PTLC_ADC_* --
   PB12 PTLC_ADC_CS, PB13 PTLC_ADC_SCK, PB14 PTLC_ADC_MISO, PB15 PTLC_ADC_MOSI.
   The driver uses commands only. Schematic (IC1): RESET and PWDN tied to +3V3, CLKIN to
   GND (internal oscillator), DRDY unconnected (the driver polls the STATUS byte).
   HARDWARE ISSUE: START (pin 9) is marked no-connect. SBAS824 section 9.1.3 says never
   float digital inputs, and to tie START to DGND for command control. A floating
   START can start or restart conversions at random. Until the board ties it low,
   expect occasional ADS1235 not-ready or bad readings. */
#define DAQ_SPI_LCPT_INSTANCE   SPI2
#define DAQ_SPI_LCPT_CLK_ENABLE() __HAL_RCC_SPI2_CLK_ENABLE()
#define DAQ_SPI_LCPT_AF         GPIO_AF5_SPI2
#define DAQ_SPI_LCPT_SCK_PORT   GPIOB
#define DAQ_SPI_LCPT_SCK_PIN    GPIO_PIN_13
#define DAQ_SPI_LCPT_MISO_PORT  GPIOB
#define DAQ_SPI_LCPT_MISO_PIN   GPIO_PIN_14
#define DAQ_SPI_LCPT_MOSI_PORT  GPIOB
#define DAQ_SPI_LCPT_MOSI_PIN   GPIO_PIN_15
#define DAQ_CS_LCPT_PORT        GPIOB /* software chip select, active low */
#define DAQ_CS_LCPT_PIN         GPIO_PIN_12

/* ---- Thermocouple ADC (ADS7066, IC2) ----------------------------------------
   Channels: AIN0..AIN7 = "Thermo 1".."Thermo 8", so tc_raw[i] is thermocouple i+1.
   Schematic: AVDD = +5 V, DVDD = +3V3, REF has a 1 uF capacitor to GNDA only, so it uses
   its internal 2.5 V reference. The input range is 0 V to VREF (2.5 V) (RANGE = 0);
   anything above 2.5 V reads as full scale. AVDD is 5 V, so the 0-5 V (2x VREF)
   range is possible if the thermocouple amp outputs can exceed 2.5 V.
   TODO(schematic): confirm the amp output range. */
#define DAQ_ADC_TC_INTERNAL_REF  1
#define DAQ_ADC_TC_VREF_V        2.5f

/* ---- Load cell / pressure transducer ADC (ADS1235, IC1) ---------------------
   Reference (schematic): REFP0 = LC_EXC+ and REFN0 = LC_EXC- through 100 ohm RC
   filters. The load cell excitation (+5 V / GNDA on J4) is the reference, so the
   reading is ratiometric: excitation drift cancels. The pressure transducer is powered
   from the same +5 V (J3), so a ratiometric PT output also tracks it.
   AVDD = +5 V (the part needs 4.75-5.25 V, SBAS824 section 10). VREF is the nominal
   excitation; the reference alarm (REFL_ALM) flags it if it is missing. */
#define DAQ_ADC_LCPT_REF     ADS1235_REF_REFP0_N0
#define DAQ_ADC_LCPT_VREF_V  5.0f

/* ADS1235 inputs (schematic, 2026-11-30):
     AIN0, AIN1  unused, tied to +5 V (AVDD) as SBAS824 section 9.1.3 recommends.
                 Never use them as GPIO or as the REFP1/REFN1 reference.
     AIN2        PT_IN  (J3 pin 3, pressure transducer signal)
     AIN3        PT_GND (J3 pin 2, GNDA)
     AIN4        LC_SIG+ (J4 pin 3) through 100 ohm, 1 nF differential filter
     AIN5        LC_SIG- (J4 pin 4) through 100 ohm
   Load cell: differential bridge output, about 2 mV/V, so ~10 mV full scale at 5 V
   excitation. Gain 128 gives +/-39 mV, and the ~2.5 V common mode is well inside the
   PGA range.
   Pressure transducer: 3-wire (+5 V, GND, signal). The signal is measured against
   ground, so the PGA must be bypassed: in PGA mode both inputs must stay 0.3 V above
   AVSS (section 8.3.2.1). Bypass gives the full 0-5 V range at gain 1. */
#define DAQ_LC_AINP   ADS1235_MUX_AIN4
#define DAQ_LC_AINN   ADS1235_MUX_AIN5
#define DAQ_LC_GAIN   ADS1235_GAIN_128
#define DAQ_PT_AINP   ADS1235_MUX_AIN2
#define DAQ_PT_AINN   ADS1235_MUX_AIN3
#define DAQ_PT_GAIN   ADS1235_GAIN_1_BYPASS

/* Must enable the clock of every port used above */
#define DAQ_BOARD_GPIO_CLK_ENABLE() \
  do {                              \
    __HAL_RCC_GPIOA_CLK_ENABLE();   \
    __HAL_RCC_GPIOB_CLK_ENABLE();   \
  } while (0)

/* ---- Status LEDs (schematic) ------------------------------------------------
   TODO(schematic): assumed active high (pin high = LED on); flip DAQ_LED_ON if the
   LEDs are wired to 3.3 V through the resistor instead. */
#define DAQ_LED_GREEN_PORT  GPIOB
#define DAQ_LED_GREEN_PIN   GPIO_PIN_1
#define DAQ_LED_RED_PORT    GPIOB
#define DAQ_LED_RED_PIN     GPIO_PIN_2
#define DAQ_LED_ON          GPIO_PIN_SET

/* ---- Start / stop buttons (schematic) ----------------------------------------
   PA9 starts a recording, PA10 stops it (issue #51). PA9 is EXTI9 (EXTI9_5_IRQn) and
   PA10 is EXTI10 (EXTI15_10_IRQn), so each button has its own interrupt line.
   TODO(schematic): assumed each button shorts its pin to GND (internal pull-up,
   falling edge). If the board has external pull-downs and buttons to 3.3 V, set
   DAQ_BUTTON_ACTIVE_LOW to 0. */
#define DAQ_BUTTON_START_PORT  GPIOA
#define DAQ_BUTTON_START_PIN   GPIO_PIN_9
#define DAQ_BUTTON_STOP_PORT   GPIOA
#define DAQ_BUTTON_STOP_PIN    GPIO_PIN_10
#define DAQ_BUTTON_ACTIVE_LOW  1

/* ---- Debug (schematic) ------------------------------------------------------
   PA13 SWDIO and PA14 SWCLK carry SWD for programming. They are SWD after reset;
   never reconfigure them, or the board can only be recovered by connect-under-reset. */

/* SD card (schematic, for the M4 side, issue #54): SDMMC1.
   PC7 SD_DET, PC8 SD_D0, PC9 SD_D1, PC10 SD_D2, PC11 SD_D3, PC12 SD_CLK, PD2 SD_CMD. */

#endif /* DAQ_BOARD_H */
