/**
  * @file    daq_collect.c
  * @brief   Data collection on the M7 (issue #51). See daq_collect.h for the timing scheme.
  */
#include "daq_collect.h"
#include "ads1235.h"
#include "daq_board.h"
#include "daq_timing.h"
#include "spi_bus.h"

#define DAQ_TICK_HZ (2U * DAQ_SAMPLE_RATE_HZ) /* the ADS1235 alternates two inputs */
#define DAQ_TICK_US (1000000U / DAQ_TICK_HZ)

/* ADS1235 setup: 2400 SPS sinc1 settles in 0.841 ms including the 50 us start delay
   (SBAS824 Table 6), and has the lowest noise of the settings that fit in one tick
   (Table 1: 0.25 uVrms at gain 128, vs 0.30 for 4800 SPS sinc2). */
#define DAQ_LCPT_DATA_RATE    ADS1235_DR_2400SPS
#define DAQ_LCPT_FILTER       ADS1235_FILTER_SINC1
#define DAQ_LCPT_LATENCY_US   841U
#define DAQ_LCPT_MARGIN_US    100U /* SPI time on the tick plus interrupt latency */
_Static_assert(DAQ_LCPT_LATENCY_US + DAQ_LCPT_MARGIN_US <= DAQ_TICK_US,
               "ADS1235 conversion does not settle within one tick: lower the rate or speed up the filter");

/* ADC power-up before the first command: ADS7066 tPU 5 ms (SBAS928C), ADS1235
   2^16 / fCLK = 8.9 ms (SBAS824 section 8.4.6.1) */
#define DAQ_ADC_POWER_UP_MS 10U

#define DAQ_TICK_IRQ_PRIORITY   5U /* above SysTick (15) */
#define DAQ_BUTTON_IRQ_PRIORITY 6U /* the tick timer comes first */
#define DAQ_BUTTON_DEBOUNCE_MS  50U /* ignore bounces for this long after an accepted press */

typedef enum
{
  DAQ_LCPT_LOADCELL = 0,
  DAQ_LCPT_PRESSURE = 1,
} daq_lcpt_input_t;

static const ads1235_input_t lcpt_inputs[2] = {
  [DAQ_LCPT_LOADCELL] = {DAQ_LC_AINP, DAQ_LC_AINN, DAQ_LC_GAIN},
  [DAQ_LCPT_PRESSURE] = {DAQ_PT_AINP, DAQ_PT_AINN, DAQ_PT_GAIN},
};

volatile daq_collect_stats_t daq_collect_stats;

static volatile uint32_t ticks_pending; /* set by the timer interrupt, cleared by poll */

static daq_lcpt_input_t lcpt_converting; /* input whose conversion was started last tick */
static bool lcpt_started;                /* false: nothing to read this tick */
static daq_raw_sample_t building;        /* sample being filled across two ticks */
static uint32_t record_seq;              /* next seq in the current recording */

/* Set by the button interrupts, applied between samples by daq_collect_tick() */
static volatile bool start_requested;
static volatile bool stop_requested;
static uint32_t start_last_ms;
static uint32_t stop_last_ms;

/* Timer interrupt: only counts the tick (issue #49). TIM6 is a basic timer with no pins. */
void TIM6_DAC_IRQHandler(void)
{
  if ((TIM6->SR & TIM_SR_UIF) != 0U)
  {
    TIM6->SR = ~TIM_SR_UIF;
    ticks_pending = ticks_pending + 1U;
  }
}

/* Button presses only raise a request flag (like the tick), with a simple time debounce */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  const uint32_t now = HAL_GetTick();

  if ((GPIO_Pin == DAQ_BUTTON_START_PIN) && ((now - start_last_ms) >= DAQ_BUTTON_DEBOUNCE_MS))
  {
    start_last_ms = now;
    start_requested = true;
  }
  else if ((GPIO_Pin == DAQ_BUTTON_STOP_PIN) && ((now - stop_last_ms) >= DAQ_BUTTON_DEBOUNCE_MS))
  {
    stop_last_ms = now;
    stop_requested = true;
  }
}

/* PA9 = EXTI9, PA10 = EXTI10. HAL clears the pending bit and calls the callback. */
void EXTI9_5_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(DAQ_BUTTON_START_PIN);
}

void EXTI15_10_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(DAQ_BUTTON_STOP_PIN);
}

static void daq_buttons_init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  DAQ_BOARD_GPIO_CLK_ENABLE();
  GPIO_InitStruct.Mode = DAQ_BUTTON_ACTIVE_LOW ? GPIO_MODE_IT_FALLING : GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = DAQ_BUTTON_ACTIVE_LOW ? GPIO_PULLUP : GPIO_PULLDOWN;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Pin = DAQ_BUTTON_START_PIN;
  HAL_GPIO_Init(DAQ_BUTTON_START_PORT, &GPIO_InitStruct);
  GPIO_InitStruct.Pin = DAQ_BUTTON_STOP_PIN;
  HAL_GPIO_Init(DAQ_BUTTON_STOP_PORT, &GPIO_InitStruct);

  HAL_NVIC_SetPriority(EXTI9_5_IRQn, DAQ_BUTTON_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, DAQ_BUTTON_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* Applies button requests. Stop wins if both were pressed since the last sample. */
static void daq_apply_button_requests(void)
{
  bool start;
  bool stop;

  __disable_irq();
  start = start_requested;
  stop = stop_requested;
  start_requested = false;
  stop_requested = false;
  __enable_irq();

  if (stop)
  {
    daq_collect_stats.recording = false;
  }
  else if (start && !daq_collect_stats.recording)
  {
    daq_collect_stats.recording = true;
    daq_collect_stats.recordings = daq_collect_stats.recordings + 1U;
    record_seq = 0U;
  }
}

/* Register-level TIM6 setup: HAL TIM is not enabled in the CubeMX config, and this keeps
   the generated files untouched. */
static void daq_tick_timer_start(void)
{
  uint32_t tim_clk = HAL_RCC_GetPCLK1Freq();

  /* RM0399 RCC: APB1 timers run at 2x PCLK1 when the APB1 prescaler is not 1 (TIMPRE = 0) */
  if ((RCC->D2CFGR & RCC_D2CFGR_D2PPRE1) != RCC_D2CFGR_D2PPRE1_DIV1)
  {
    tim_clk *= 2U;
  }

  __HAL_RCC_TIM6_CLK_ENABLE();
  TIM6->CR1 = 0U;
  TIM6->PSC = (tim_clk / 1000000U) - 1U; /* 1 MHz count */
  TIM6->ARR = DAQ_TICK_US - 1U;
  TIM6->EGR = TIM_EGR_UG; /* load PSC now */
  TIM6->SR = 0U;          /* UG also set the update flag */
  TIM6->DIER = TIM_DIER_UIE;
  HAL_NVIC_SetPriority(TIM6_DAC_IRQn, DAQ_TICK_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
  TIM6->CR1 = TIM_CR1_CEN;
}

void daq_collect_init(void)
{
  daq_timing_init();
  daq_collect_stats.tc_init = HAL_ERROR;
  daq_collect_stats.lcpt_init = HAL_ERROR;

#if DAQ_BOARD_PINS_CONFIRMED
  if (spi_bus_init() == HAL_OK)
  {
    const ads7066_config_t tc_cfg = {.internal_ref = DAQ_ADC_TC_INTERNAL_REF};
    const ads1235_config_t lcpt_cfg = {
      .data_rate = DAQ_LCPT_DATA_RATE,
      .filter = DAQ_LCPT_FILTER,
      .ref = DAQ_ADC_LCPT_REF,
    };

    HAL_Delay(DAQ_ADC_POWER_UP_MS);
    daq_collect_stats.tc_init = ads7066_init(SPI_BUS_DEV_TC_ADC, &tc_cfg);
    daq_collect_stats.lcpt_init = ads1235_init(SPI_BUS_DEV_LCPT_ADC, &lcpt_cfg);
  }
#endif

  /* The first tick starts the load cell conversion; there is nothing to read yet */
  lcpt_converting = DAQ_LCPT_PRESSURE;
  lcpt_started = false;

  /* Keep the debugger attached while the core sleeps in WFI */
  DBGMCU->CR |= DBGMCU_CR_DBG_SLEEPD1;
  daq_buttons_init();
  daq_tick_timer_start();
}

void daq_collect_wait(void)
{
  /* With interrupts masked, a tick that lands between the check and WFI still wakes
     WFI, so a tick is never slept through. */
  __disable_irq();
  if (ticks_pending == 0U)
  {
    __WFI();
  }
  __enable_irq();
}

static void daq_lcpt_read(daq_lcpt_input_t input)
{
  int32_t code = 0;
  uint8_t status_byte = 0U;
  HAL_StatusTypeDef status = ads1235_read(SPI_BUS_DEV_LCPT_ADC, &code, &status_byte);

  daq_collect_stats.lcpt_last_status = status_byte;
  if (status != HAL_OK)
  {
    if (input == DAQ_LCPT_LOADCELL)
    {
      daq_collect_stats.loadcell_errors = daq_collect_stats.loadcell_errors + 1U;
    }
    else
    {
      daq_collect_stats.pressure_errors = daq_collect_stats.pressure_errors + 1U;
    }
    return;
  }
  if (input == DAQ_LCPT_LOADCELL)
  {
    building.loadcell_raw = code;
    building.valid |= DAQ_VALID_LOADCELL;
  }
  else
  {
    building.pressure_raw = code;
    building.valid |= DAQ_VALID_PRESSURE;
  }
}

static void daq_tc_read(void)
{
  uint16_t raw[ADS7066_NUM_CHANNELS];

  if (ads7066_read_all(SPI_BUS_DEV_TC_ADC, raw) != HAL_OK)
  {
    daq_collect_stats.tc_errors = daq_collect_stats.tc_errors + 1U;
    return;
  }
  for (uint32_t ch = 0U; ch < ADS7066_NUM_CHANNELS; ch++)
  {
    building.tc_raw[ch] = raw[ch];
  }
  building.valid |= DAQ_VALID_TC;
}

/* One timer tick. Returns true when a sample is complete (every second tick) and recording. */
static bool daq_collect_tick(daq_raw_sample_t *out)
{
  const uint32_t start = daq_timing_cycles();
  const daq_lcpt_input_t finished = lcpt_converting;
  const daq_lcpt_input_t next = (finished == DAQ_LCPT_LOADCELL) ? DAQ_LCPT_PRESSURE : DAQ_LCPT_LOADCELL;
  bool complete = false;
  uint32_t elapsed_us;

  if (daq_collect_stats.lcpt_init == HAL_OK)
  {
    if (lcpt_started)
    {
      daq_lcpt_read(finished);
    }
    lcpt_started = (ads1235_start(SPI_BUS_DEV_LCPT_ADC, &lcpt_inputs[next]) == HAL_OK);
    if (!lcpt_started)
    {
      daq_collect_stats.lcpt_start_errors = daq_collect_stats.lcpt_start_errors + 1U;
    }
  }
  lcpt_converting = next;

  /* The pressure conversion just finished: the load cell value came one tick ago */
  if (finished == DAQ_LCPT_PRESSURE)
  {
    if (daq_collect_stats.tc_init == HAL_OK)
    {
      daq_tc_read();
    }
    daq_collect_stats.samples = daq_collect_stats.samples + 1U;
    daq_apply_button_requests();
    if (daq_collect_stats.recording)
    {
      building.seq = record_seq;
      record_seq++;
      *out = building;
      complete = true;
    }
    building = (daq_raw_sample_t){0};
  }

  elapsed_us = (daq_timing_cycles() - start) / (SystemCoreClock / 1000000U);
  if (elapsed_us > daq_collect_stats.tick_us_max)
  {
    daq_collect_stats.tick_us_max = elapsed_us;
  }
  return complete;
}

bool daq_collect_poll(daq_raw_sample_t *out)
{
  uint32_t pending;

  __disable_irq();
  pending = ticks_pending;
  ticks_pending = 0U;
  __enable_irq();

  if (pending == 0U)
  {
    return false;
  }
  if (pending > 1U)
  {
    /* Ran late: handle one tick and count the rest instead of bursting to catch up.
       An ADS1235 result that was already read stays "not new", so it is not reused. */
    daq_collect_stats.overruns = daq_collect_stats.overruns + (pending - 1U);
  }
  return daq_collect_tick(out);
}
