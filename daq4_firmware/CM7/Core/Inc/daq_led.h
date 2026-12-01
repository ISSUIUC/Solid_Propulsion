/**
  * @file    daq_led.h
  * @brief   Green and red status LEDs (bring-up item in issue #49).
  *
  * Meaning, set by main.c:
  *   green steady            running, not recording
  *   green blinking at 1 Hz  recording (start button PA9, stop button PA10)
  *   red on                  an ADC failed init (see daq_collect_stats)
  */
#ifndef DAQ_LED_H
#define DAQ_LED_H

#include <stdbool.h>

typedef enum
{
  DAQ_LED_GREEN = 0,
  DAQ_LED_RED,
  DAQ_LED_COUNT
} daq_led_t;

/* Configures both LED pins as outputs, LEDs off. */
void daq_led_init(void);
void daq_led_set(daq_led_t led, bool on);
void daq_led_toggle(daq_led_t led);

#endif /* DAQ_LED_H */
