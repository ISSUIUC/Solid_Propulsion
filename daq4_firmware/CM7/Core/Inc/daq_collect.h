/**
  * @file    daq_collect.h
  * @brief   Data collection on the M7 (issue #51): reads every sensor at DAQ_SAMPLE_RATE_HZ.
  *
  * Timing follows issue #49: a hardware timer interrupt only raises a flag, and the
  * main loop sleeps (WFI) until the flag is set, then reads the sensors.
  *
  * The timer ticks at 2 x DAQ_SAMPLE_RATE_HZ because the one ADS1235 is shared by the
  * load cell and the pressure transducer. On each tick the ADS1235 result for one input
  * is read and a conversion on the other input is started, so each input gets a full
  * tick (1 ms at 500 Hz) for its settled conversion (0.841 ms at 2400 SPS sinc1).
  * Every second tick the ADS7066 thermocouple channels are read and a complete sample
  * is made. In a sample the load cell value is one tick (1 ms) older than the
  * pressure and thermocouple values.
  *
  * Recording (issue #51): the start button (PA9) and stop button (PA10) raise
  * interrupts. Sampling runs all the time, but samples are handed out only while
  * recording, and seq restarts at 0 for each recording. Button changes take effect
  * between samples, so a recording never starts with half a sample.
  */
#ifndef DAQ_COLLECT_H
#define DAQ_COLLECT_H

#include <stdbool.h>
#include "stm32h7xx_hal.h"
#include "ads7066.h"

/* Per channel, every channel. Issue #49: 500 Hz. */
#define DAQ_SAMPLE_RATE_HZ 500U
_Static_assert(DAQ_SAMPLE_RATE_HZ >= 500U, "Requirement: at least 500 Hz per channel");

/* daq_raw_sample_t.valid bits: set when that value was read fresh for this sample */
#define DAQ_VALID_TC       0x01U /* all 8 thermocouple channels */
#define DAQ_VALID_LOADCELL 0x02U
#define DAQ_VALID_PRESSURE 0x04U
#define DAQ_VALID_ALL      (DAQ_VALID_TC | DAQ_VALID_LOADCELL | DAQ_VALID_PRESSURE)

/* Raw ADC codes, before unit conversion (that is issue #52, Data Processing) */
typedef struct
{
  uint32_t seq;                          /* sample number in this recording; time = seq / DAQ_SAMPLE_RATE_HZ */
  uint16_t tc_raw[ADS7066_NUM_CHANNELS]; /* thermocouple amp outputs, 0-65535 over 0-2.5 V */
  int32_t loadcell_raw;                  /* ADS1235 24-bit two's complement */
  int32_t pressure_raw;                  /* ADS1235 24-bit two's complement */
  uint8_t valid;                         /* DAQ_VALID_* bits; invalid values are 0 */
} daq_raw_sample_t;

/* Counters for bring-up and the future POST (issue #56). Watch them in the debugger. */
typedef struct
{
  uint32_t samples;           /* samples made, recording or not */
  uint32_t recordings;        /* recordings started since power-up */
  bool recording;
  uint32_t overruns;          /* ticks missed because the main loop ran long */
  uint32_t tc_errors;         /* failed ADS7066 reads */
  uint32_t loadcell_errors;   /* failed reads, not-ready results or PGA/ref alarms */
  uint32_t pressure_errors;
  uint32_t lcpt_start_errors; /* failed input switch or START command */
  uint32_t tick_us_max;       /* longest tick; must stay under the tick period */
  uint8_t lcpt_last_status;   /* last ADS1235 STATUS byte (ADS1235_STATUS_* bits) */
  HAL_StatusTypeDef tc_init;  /* an ADC that failed init is not read */
  HAL_StatusTypeDef lcpt_init;
} daq_collect_stats_t;

extern volatile daq_collect_stats_t daq_collect_stats;

/* Initializes the ADCs (unless the pin map is unconfirmed) and starts the tick timer.
   Call once after SystemClock_Config() and HAL_Init(). Takes about 30 ms. */
void daq_collect_init(void);

/* Sleeps until the next timer tick, unless one is already pending. */
void daq_collect_wait(void);

/* Handles a pending tick, if any. Returns true and fills *out when a complete sample
   is ready while recording (at DAQ_SAMPLE_RATE_HZ). */
bool daq_collect_poll(daq_raw_sample_t *out);

#endif /* DAQ_COLLECT_H */
