# daq4_firmware

STM32H745IIT6 (dual-core, LQFP176) DAQ firmware. Sensor work runs on the Cortex-M7. The Cortex-M4 project is unchanged so far.

The work is tracked in issue #49 (DAQ4 Firmware Implementation) and its sub-issues #50-#56. The CubeMX output was kept as generated. Added code lives in its own files and inside `USER CODE` blocks.

**Status: builds on both cores; nothing has run on hardware.**

## Board

| Part | Role |
| --- | --- |
| STM32H745IIT6 | Microcontroller |
| TI ADS7066 (SPI1) | Thermocouple ADC: 8 thermocouple amps, 16 bit |
| TI ADS1235 (SPI2) | Load cell + pressure transducer ADC: 24 bit, PGA |
| SD card (SDMMC1) | Logging (no firmware yet) |

Requirements (issue #49): 3.3 V logic, every channel sampled at 500 Hz.

## Files (`CM7/Core/`)

| Files | What it does |
| --- | --- |
| `Inc/daq_board.h` | Pin map and board wiring, from the schematic |
| `Src/spi_bus.c`, `Inc/spi_bus.h` | Two SPI buses, one ADC each, software chip selects. Mode and clock per device |
| `Src/ads7066.c`, `Inc/ads7066.h` | ADS7066 driver |
| `Src/daq_timing.c`, `Inc/daq_timing.h` | DWT cycle counter: µs delays and timing |

### ADS7066 driver

Written from the TI datasheet SBAS928C (September 2023).
- **Init:** a software reset, then a check that `SYSTEM_STATUS` reads `0x81`. That catches a missing part or a floating MISO line. Next it reads the `0xA5A5` test pattern, which checks the data path, and calibrates the offset. Every configuration write is read back to confirm it.
- **Reads:** 9 frames of 24 bits: the stale first result is discarded, and the next 8 are one conversion per channel. The driver checks each result's channel ID.
- **SPI:** mode 0 at 16 MHz, because 32 MHz would break the 16 ns SDO timing (`tD_CKDO`).
- **Range:** internal 2.5 V reference, 0-2.5 V input range. AVDD is 5 V, so the 0-5 V range is possible if the thermocouple amps can output more than 2.5 V (`TODO(schematic)`).

## Pin map

From the schematic (2026-11-30), set in `CM7/Core/Inc/daq_board.h`:

| Net | Pin | Peripheral |
| --- | --- | --- |
| T_ADC_CS / SCK / MISO / MOSI | PA4 / PA5 / PA6 / PA7 | SPI1 (AF5), CS driven as GPIO |
| PTLC_ADC_CS / SCK / MISO / MOSI | PB12 / PB13 / PB14 / PB15 | SPI2 (AF5), CS driven as GPIO |
| SWDIO / SWCLK | PA13 / PA14 | SWD programming; left at their reset function, never reconfigured |
| SD_DET | PC7 | GPIO input (M4, #54) |
| SD_D0 / D1 / D2 / D3 / CLK / CMD | PC8 / PC9 / PC10 / PC11 / PC12 / PD2 | SDMMC1 (M4, #54) |

Suggestion: set SYS → Debug to Serial Wire in `daq4_firmware.ioc` so CubeMX keeps PA13/PA14 reserved.

## Building

Needs `arm-none-eabi-gcc` (e.g. `brew install --cask gcc-arm-embedded`). Run `make` in `Makefile/CM7` and in `Makefile/CM4`.

## Changes to generated files

| File | Change | Why |
| --- | --- | --- |
| `CM7/Core/Inc/stm32h7xx_hal_conf.h` | Enabled `HAL_SPI_MODULE_ENABLED` | SPI types were not available |
| `Makefile/CM7/Makefile` | Added the new sources and the HAL SPI sources | They were not being built |
| `CM7/Core/Src/stm32h7xx_hal_msp.c` | `HAL_SPI_MspInit` for both buses (in `USER CODE BEGIN 0`), kernel clock CKPER (HSI, 64 MHz) | The default source is PLL1Q, but the PLLs are off |

## Not done yet

- ADS1235 driver and data collection (#51).
- Unit conversion (#52), inter-core communication (#53), SD card serialization (#54), logging (#55), POST (#56).
