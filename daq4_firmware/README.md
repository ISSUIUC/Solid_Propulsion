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

- Sensor drivers and data collection (#51).
- Unit conversion (#52), inter-core communication (#53), SD card serialization (#54), logging (#55), POST (#56).
