/**
  * @file    daq_led.c
  * @brief   Green and red status LEDs.
  */
#include "daq_led.h"
#include "daq_board.h"

#define DAQ_LED_OFF ((DAQ_LED_ON == GPIO_PIN_SET) ? GPIO_PIN_RESET : GPIO_PIN_SET)

typedef struct
{
  GPIO_TypeDef *port;
  uint16_t pin;
} daq_led_cfg_t;

static const daq_led_cfg_t led_cfg[DAQ_LED_COUNT] = {
  [DAQ_LED_GREEN] = {DAQ_LED_GREEN_PORT, DAQ_LED_GREEN_PIN},
  [DAQ_LED_RED] = {DAQ_LED_RED_PORT, DAQ_LED_RED_PIN},
};

void daq_led_init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  DAQ_BOARD_GPIO_CLK_ENABLE();
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  for (int i = 0; i < DAQ_LED_COUNT; i++)
  {
    /* Set the off level before the pin becomes an output, so the LED never flashes */
    HAL_GPIO_WritePin(led_cfg[i].port, led_cfg[i].pin, DAQ_LED_OFF);
    GPIO_InitStruct.Pin = led_cfg[i].pin;
    HAL_GPIO_Init(led_cfg[i].port, &GPIO_InitStruct);
  }
}

void daq_led_set(daq_led_t led, bool on)
{
  if ((unsigned)led < DAQ_LED_COUNT)
  {
    HAL_GPIO_WritePin(led_cfg[led].port, led_cfg[led].pin, on ? DAQ_LED_ON : DAQ_LED_OFF);
  }
}

void daq_led_toggle(daq_led_t led)
{
  if ((unsigned)led < DAQ_LED_COUNT)
  {
    HAL_GPIO_TogglePin(led_cfg[led].port, led_cfg[led].pin);
  }
}
