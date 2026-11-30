/**
  * @file    ads1235.h
  * @brief   TI ADS1235 24-bit, 7.2 kSPS delta-sigma ADC driver (load cell + pressure transducer).
  *
  * Written from the TI datasheet SBAS824 (October 2018).
  * The ADC runs in pulse (one-shot) mode: the caller selects an input and starts one
  * conversion, then reads it back after the conversion latency. This lets one ADC
  * multiplex the load cell and the pressure transducer with fully settled data
  * (section 8.4.1.3). The STATUS byte comes with every result; CRC is off.
  *
  * Board requirements (not set by firmware):
  *   - AVDD = 5 V (4.75-5.25 V) analog supply; DVDD = 3.3 V sets the logic level.
  *   - START pin tied low and RESET pin tied high (conversions start by command).
  *   - CLKIN tied to DGND (internal 7.3728 MHz oscillator).
  */
#ifndef ADS1235_H
#define ADS1235_H

#include <stdbool.h>
#include "spi_bus.h"

#define ADS1235_FULL_SCALE 8388608.0f /* 2^23, Table 13 */

/* Input multiplexer codes, INPMUX register, Table 41 */
typedef enum
{
  ADS1235_MUX_AIN0 = 0x3U,
  ADS1235_MUX_AIN1 = 0x4U,
  ADS1235_MUX_AIN2 = 0x5U,
  ADS1235_MUX_AIN3 = 0x6U,
  ADS1235_MUX_AIN4 = 0x7U,
  ADS1235_MUX_AIN5 = 0x8U,
  ADS1235_MUX_TEMP = 0xBU, /* internal temperature sensor */
  ADS1235_MUX_OPEN = 0xEU,
  ADS1235_MUX_VCOM = 0xFU, /* reset default; P = N = VCOM reads ~0 */
} ads1235_mux_t;

/* PGA register values, Table 40. In PGA mode both inputs must stay 0.3 V inside the
   supplies (section 8.3.2.1), so a signal measured against ground needs bypass mode,
   which extends the input range to the supply rails at gain 1 (section 8.3.2.2). */
typedef enum
{
  ADS1235_GAIN_1_BYPASS = 0x80U, /* BYPASS = 1: inputs may reach AVSS/AVDD, gain 1 */
  ADS1235_GAIN_1   = 0x0U, /* +/-VREF        (+/-5 V with VREF = 5 V) */
  ADS1235_GAIN_64  = 0x6U, /* +/-VREF / 64   (+/-78 mV) */
  ADS1235_GAIN_128 = 0x7U, /* +/-VREF / 128  (+/-39 mV) */
} ads1235_gain_t;

/* Data rate codes, MODE0 DR[3:0], Table 30 */
typedef enum
{
  ADS1235_DR_1200SPS = 0x9U,
  ADS1235_DR_2400SPS = 0xAU,
  ADS1235_DR_4800SPS = 0xBU,
  ADS1235_DR_7200SPS = 0xCU,
} ads1235_data_rate_t;

/* Digital filter codes, MODE0 FILTER[2:0], Table 30 */
typedef enum
{
  ADS1235_FILTER_SINC1 = 0x0U,
  ADS1235_FILTER_SINC2 = 0x1U,
  ADS1235_FILTER_SINC3 = 0x2U,
  ADS1235_FILTER_SINC4 = 0x3U,
} ads1235_filter_t;

/* Reference selection, REF register, Table 34 */
#define ADS1235_REF_AVDD_AVSS 0x05U /* ratiometric: bridges excited from AVDD (reset default) */
#define ADS1235_REF_REFP0_N0  0x0AU /* external reference on REFP0/REFN0 */

/* STATUS byte bits, Table 29 */
#define ADS1235_STATUS_LOCK     0x80U
#define ADS1235_STATUS_CRCERR   0x40U
#define ADS1235_STATUS_PGAL_ALM 0x20U
#define ADS1235_STATUS_PGAH_ALM 0x10U
#define ADS1235_STATUS_REFL_ALM 0x08U
#define ADS1235_STATUS_DRDY     0x04U
#define ADS1235_STATUS_CLOCK    0x02U
#define ADS1235_STATUS_RESET    0x01U
#define ADS1235_STATUS_ALARMS   (ADS1235_STATUS_PGAL_ALM | ADS1235_STATUS_PGAH_ALM | ADS1235_STATUS_REFL_ALM)

typedef struct
{
  ads1235_data_rate_t data_rate;
  ads1235_filter_t filter;
  uint8_t ref; /* ADS1235_REF_* */
} ads1235_config_t;

typedef struct
{
  ads1235_mux_t pos;
  ads1235_mux_t neg;
  ads1235_gain_t gain;
} ads1235_input_t;

/* Resets the ADC, checks its ID, and sets pulse-conversion mode with the STATUS byte on.
   Takes about 10 ms. */
HAL_StatusTypeDef ads1235_init(spi_bus_dev_t dev, const ads1235_config_t *cfg);

/* Selects the input (writing only registers that change) and starts one conversion.
   The result is ready after the conversion latency (Table 6), for example 0.841 ms at
   2400 SPS sinc1. */
HAL_StatusTypeDef ads1235_start(spi_bus_dev_t dev, const ads1235_input_t *in);

/* Reads the last conversion.
   HAL_OK:    new data, no alarm. *code is valid.
   HAL_BUSY:  no new data since the last read (conversion not finished). *code unchanged.
   HAL_ERROR: SPI or framing failure, or a PGA/reference alarm (data saturated or invalid).
   *status always gets the STATUS byte when the SPI transfer worked (0 otherwise). */
HAL_StatusTypeDef ads1235_read(spi_bus_dev_t dev, int32_t *code, uint8_t *status);

HAL_StatusTypeDef ads1235_read_reg(spi_bus_dev_t dev, uint8_t addr, uint8_t *value);
HAL_StatusTypeDef ads1235_write_reg(spi_bus_dev_t dev, uint8_t addr, uint8_t value);

/* Differential input voltage for a code (Table 13). Uncalibrated. */
static inline float ads1235_to_volts(int32_t code, float vref, ads1235_gain_t gain)
{
  static const float gain_value[8] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 64.0f, 128.0f};
  return (float)code * vref / (gain_value[gain & 0x7U] * ADS1235_FULL_SCALE);
}

#endif /* ADS1235_H */
