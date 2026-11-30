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
 * Still TODO(schematic): which sensor is on each ADS1235 input (see below).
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
   The driver uses commands only, so the ADS1235 START pin must be tied low, RESET
   tied high and CLKIN to DGND. DRDY is not used (the driver polls the STATUS byte). */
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

/* ---- Thermocouple ADC reference ---------------------------------------------
   Decided 2026-11-05: the ADS7066 uses its internal 2.5 V reference. The input range
   is 0 V to VREF (2.5 V) (RANGE = 0). The 2x VREF range (5 V) is not usable with a
   3.3 V supply, because an input must stay below AVDD + 0.3 V. Anything above 2.5 V
   reads as full scale. The REF pin needs only a 1-10 uF capacitor to GND
   (SBAS928C section 7.3.2.2), with no external reference connected. */
#define DAQ_ADC_TC_INTERNAL_REF  1
#define DAQ_ADC_TC_VREF_V        2.5f

/* ---- Load cell / pressure transducer ADC (ADS1235) --------------------------
   The ADS1235 has no internal reference. The default is ratiometric (REF = AVDD-AVSS):
   correct when the load cell bridge is excited from the same 5 V AVDD, since supply
   drift then cancels. AVDD is 5 V (confirmed 2026-11-30; the part needs 4.75-5.25 V,
   SBAS824 section 10). */
#define DAQ_ADC_LCPT_REF     ADS1235_REF_AVDD_AVSS
#define DAQ_ADC_LCPT_VREF_V  5.0f

/* ADS1235 inputs. From the schematic (2026-11-30): AIN0 and AIN1 are tied to +5 V
   (sensor excitation/supply), AIN2 is a sensor signal, AIN3 is ground. AIN0/AIN1
   must therefore never be used as GPIO or as the REFP1/REFN1 reference.
   A signal on AIN2 measured against AIN3 (ground) needs ADS1235_GAIN_1_BYPASS: in
   PGA mode the inputs must stay 0.3 V above ground.
   TODO(schematic): which sensor is on AIN2, and where the other sensor is wired.
   The values below are placeholders until then. */
#define DAQ_LC_AINP   ADS1235_MUX_AIN2
#define DAQ_LC_AINN   ADS1235_MUX_AIN3
#define DAQ_LC_GAIN   ADS1235_GAIN_128
#define DAQ_PT_AINP   ADS1235_MUX_AIN4
#define DAQ_PT_AINN   ADS1235_MUX_AIN5
#define DAQ_PT_GAIN   ADS1235_GAIN_1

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
