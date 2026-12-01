# daq4_firmware

STM32H745IIT6 (dual-core, LQFP176) DAQ firmware. Data collection runs on the Cortex-M7. The Cortex-M4 project is unchanged so far.

The work is tracked in issue #49 (DAQ4 Firmware Implementation) and its sub-issues #50-#56. This project covers part of #51 (Data Collection). The CubeMX output was kept as generated. The driver code lives in its own files and inside `USER CODE` blocks.

**Status: builds on both cores; nothing has run on hardware.** The SPI pins come from the schematic. The ADS1235 inputs and gains are still placeholders (see [Pin map](#pin-map)).

## Board

| Part | Role |
| --- | --- |
| STM32H745IIT6 | Microcontroller |
| 8 thermocouple amplifiers | Feed the thermocouple ADC |
| TI ADS7066 (SPI1) | Thermocouple ADC: AIN0-AIN7 = Thermo 1-8, 16 bit, AVDD 5 V, internal 2.5 V reference (input range 0-2.5 V) |
| TI ADS1235 (SPI2) | Load cell + pressure transducer ADC: 24 bit, PGA (gain 1/64/128), multiplexed between the two sensors |
| SD card | Logging (no firmware yet) |

Requirements (issue #49): 3.3 V logic, every channel sampled at 500 Hz.

The ADS1235 runs from the board's 5 V analog supply (AVDD, needs 4.75-5.25 V); its logic supply (DVDD) is 3.3 V. RESET and PWDN are tied to 3.3 V and CLKIN to ground, because the firmware controls it by SPI commands only.

> **Hardware issue:** the ADS1235 START pin (pin 9) is marked no-connect in the schematic. The datasheet (SBAS824 section 9.1.3) says never to float digital inputs, and to tie START to DGND for command control. A floating START can start conversions at random, which would show up as not-ready errors or bad readings. It should be tied to GND.

## Data collection (issue #51)

As issue #49 describes, a timer interrupt (TIM6) only raises a flag, and the main loop sleeps in `WFI` until the flag is set.

The timer runs at 1 kHz, twice the sample rate, because one ADS1235 serves two sensors. On each tick the firmware reads the ADS1235 result for one input, then switches to the other input and starts a conversion. Each conversion has the full 1 ms tick to settle. At 2400 SPS with the sinc1 filter it takes 0.841 ms (SBAS824 Table 6), and a build-time check enforces this. On every second tick it also reads all 8 ADS7066 channels and hands out one complete `daq_raw_sample_t`. So all channels are sampled at 500 Hz. Within a sample, the load cell value is 1 ms older than the others.

```c
typedef struct {
  uint32_t seq;           // sample number, 500 per second
  uint16_t tc_raw[8];     // ADS7066 codes
  int32_t loadcell_raw;   // ADS1235 codes
  int32_t pressure_raw;
  uint8_t valid;          // DAQ_VALID_TC / _LOADCELL / _PRESSURE: set when read fresh this sample
} daq_raw_sample_t;
```

**Recording:** the start button (PA9) and the stop button (PA10) each raise an interrupt that only sets a request flag, with a 50 ms debounce. Sampling runs all the time, so the ADS1235 alternation stays in step. Samples are handed out only while recording, and `seq` restarts at 0 for each recording. Requests take effect between samples, and stop wins if both were pressed.

`main.c` keeps the latest sample in `daq_latest_sample`. Data processing (#52) and inter-core communication (#53) will take samples from there. The counters in `daq_collect_stats` are for bring-up and the future power-on self-test (#56): samples, overruns, read errors per sensor, the ADS1235 STATUS byte, the longest tick in µs, and each ADC's init result.

## Files (`CM7/Core/`)

| Files | What it does |
| --- | --- |
| `Inc/daq_board.h` | Pin map, SPI instances, ADC references, ADS1235 inputs and gains. SPI pins from the schematic; ADS1235 inputs and gains are placeholders (`TODO(schematic)`) |
| `Src/daq_collect.c`, `Inc/daq_collect.h` | Timer tick, sensor read schedule, sample assembly, counters |
| `Src/ads1235.c`, `Inc/ads1235.h` | ADS1235 driver |
| `Src/ads7066.c`, `Inc/ads7066.h` | ADS7066 driver |
| `Src/daq_led.c`, `Inc/daq_led.h` | Status LEDs: green steady when idle, blinking at 1 Hz while recording; red is on if an ADC failed init |
| `Src/spi_bus.c`, `Inc/spi_bus.h` | Two SPI buses, one ADC each, software chip selects. Mode and clock per device |
| `Src/daq_timing.c`, `Inc/daq_timing.h` | DWT cycle counter: µs delays and tick timing |

### ADS1235 driver

Written from the TI datasheet SBAS824 (October 2018); the comments cite its sections.
- **SPI:** mode 1 at 8 MHz. Its minimum SCLK period is 97 ns, so 16 MHz is too fast. CRC is off. Every command checks that the ADC echoes the command byte, which catches a missing part or a framing error.
- **Init:** RESET command, then a check that the ID register reads device ID `0xC` and that the STATUS RESET flag is set, which it then clears. It sets pulse (one-shot) conversion, 2400 SPS, sinc1, a 50 µs start delay for PGA settling, and the STATUS byte on every result. Every write is read back to confirm it.
- **Reads:** `ads1235_start()` writes the gain and input mux only when they change, then sends START. `ads1235_read()` returns `HAL_BUSY` if the STATUS DRDY bit says there is no new data, and `HAL_ERROR` on a PGA or reference alarm, so stale or saturated data are never reported as good.
- **Reference:** REFP0/REFN0, wired to the load cell excitation (LC_EXC+/-), so readings are ratiometric.
- **PGA bypass:** `ADS1235_GAIN_1_BYPASS` for signals measured against ground. In PGA mode both inputs must stay 0.3 V inside the supplies.

### ADS7066 driver

Written from the TI datasheet SBAS928C (September 2023).
- **Init:** a software reset, then a check that `SYSTEM_STATUS` reads `0x81`. That catches a missing part or a floating MISO line. Next it reads the `0xA5A5` test pattern, which checks the data path, and calibrates the offset. Every configuration write is read back to confirm it.
- **Reads:** 9 frames of 24 bits: the stale first result is discarded, and the next 8 are one conversion per channel. The driver checks each result's channel ID.
- **SPI:** mode 0 at 16 MHz, because 32 MHz would break the 16 ns SDO timing (`tD_CKDO`).

## Pin map

From the schematic (2026-11-30), set in `CM7/Core/Inc/daq_board.h`:

| Net | Pin | Peripheral |
| --- | --- | --- |
| T_ADC_CS / SCK / MISO / MOSI | PA4 / PA5 / PA6 / PA7 | SPI1 (AF5), CS driven as GPIO |
| PTLC_ADC_CS / SCK / MISO / MOSI | PB12 / PB13 / PB14 / PB15 | SPI2 (AF5), CS driven as GPIO |
| LED green / red | PB1 / PB2 | GPIO output (assumed active high, `TODO(schematic)`) |
| SWDIO / SWCLK | PA13 / PA14 | SWD programming; left at their reset function, never reconfigured |
| SD_DET | PC7 | GPIO input (M4, #54) |
| SD_D0 / D1 / D2 / D3 / CLK | PC8 / PC9 / PC10 / PC11 / PC12 | SDMMC1 (M4, #54) |
| SD_CMD | PD2 | SDMMC1 (M4, #54) |
| Start / stop button | PA9 / PA10 | EXTI9 / EXTI10 interrupts, internal pull-up, falling edge (assumes the button shorts to GND, `TODO(schematic)`) |

ADS1235 inputs (schematic):

| Input | Net | Firmware |
| --- | --- | --- |
| AIN0, AIN1 | +5 V (unused, tied to AVDD as the datasheet recommends) | never used |
| AIN2 / AIN3 | PT_IN / PT_GND (J3: +5 V, GND, signal) | pressure: AIN2 vs AIN3, PGA bypassed (signal is ground-referenced), 0-5 V |
| AIN4 / AIN5 | LC_SIG+ / LC_SIG- (J4) | load cell: differential, gain 128 (+/-39 mV) |
| REFP0 / REFN0 | LC_EXC+ / LC_EXC- | reference for both |

`DAQ_BOARD_PINS_CONFIRMED` (now 1) is a safety switch. At 0 the firmware still builds, but it never touches the SPI pins, and every sample is marked invalid.

## Building

Needs `arm-none-eabi-gcc` (e.g. `brew install --cask gcc-arm-embedded`). Run `make` in `Makefile/CM7` and in `Makefile/CM4`.

## Changes to generated files

| File | Change | Why |
| --- | --- | --- |
| `CM7/Core/Inc/stm32h7xx_hal_conf.h` | Enabled `HAL_SPI_MODULE_ENABLED` | SPI types were not available |
| `Makefile/CM7/Makefile` | Added the driver sources and the HAL SPI sources | They were not being built |
| `CM7/Core/Src/stm32h7xx_hal_msp.c` | `HAL_SPI_MspInit` for both buses (in `USER CODE BEGIN 0`), kernel clock CKPER (HSI, 64 MHz) | The default source is PLL1Q, but the PLLs are off |
| `CM7/Core/Src/main.c` | LED and collection init, and the sleep/poll loop, inside `USER CODE` blocks | |

TIM6 is set up through its registers in `daq_collect.c`, not through CubeMX. HAL TIM is not enabled in the generated config, and this way the `.ioc` file is left as it is.

## Not done yet

- Unit conversion (#52): needs the amplifier gains and sensor calibrations. `ads7066_to_volts()` and `ads1235_to_volts()` give volts.
- Inter-core communication (#53), SD card serialization (#54), logging (#55), POST (#56).
- Not tried yet: ADS1235 CRC mode, and DMA for the SPI reads.
