/**
  * @file    ads1235.c
  * @brief   TI ADS1235 24-bit, 7.2 kSPS delta-sigma ADC driver.
  *
  * Commands, register map and timing are from the TI datasheet SBAS824 (October 2018).
  * Section and table numbers below refer to it. CRC mode is off, so every command is
  * two bytes; the ADC echoes byte 1 back as the second byte it sends (Table 14 to 26).
  * The echo is checked on every command as a framing check.
  */
#include "ads1235.h"

/* Commands, Table 14 */
#define CMD_NOP    0x00U
#define CMD_RESET  0x06U
#define CMD_START  0x08U
#define CMD_STOP   0x0AU
#define CMD_RDATA  0x12U
#define CMD_RREG   0x20U /* + 5-bit address */
#define CMD_WREG   0x40U /* + 5-bit address */

/* Registers, Table 27 */
#define REG_ID      0x00U
#define REG_STATUS  0x01U
#define REG_MODE0   0x02U
#define REG_MODE1   0x03U
#define REG_MODE3   0x05U
#define REG_REF     0x06U
#define REG_PGA     0x10U
#define REG_INPMUX  0x11U

#define ID_DEV_ID         0xC0U /* DEV_ID[3:0] = 1100b, Table 28 */
#define ID_DEV_ID_MASK    0xF0U

/* MODE1, Table 31: normal (no chop), pulse conversion, 50 us start delay (default).
   The delay lets the PGA settle after the input mux changes. */
#define MODE1_CONVRT_PULSE 0x10U
#define MODE1_DELAY_50US   0x01U
#define MODE1_VALUE        (MODE1_CONVRT_PULSE | MODE1_DELAY_50US)

#define MODE3_STATENB      0x40U /* STATUS byte with each RDATA, Table 33 */

/* After the RESET command the conversion logic restarts within 512 / fCLK (69 us,
   section 6.7). Power-on needs 2^16 / fCLK (8.9 ms) before the first command; the
   caller covers that. 10 ms covers both with margin. */
#define T_RESET_MS 10U

#define RDATA_BYTES 6U /* 12h, arbitrary, STATUS, MSB, MID, LSB (Table 19) */

/* Last input selected per device, so ads1235_start() writes only what changed */
static uint8_t cached_pga[SPI_BUS_DEV_COUNT];
static uint8_t cached_inpmux[SPI_BUS_DEV_COUNT];

static HAL_StatusTypeDef command(spi_bus_dev_t dev, uint8_t b0, uint8_t b1, uint8_t *third)
{
  uint8_t tx[3] = {b0, b1, 0x00U};
  uint8_t rx[3] = {0};
  const uint16_t len = (third != NULL) ? 3U : 2U;
  HAL_StatusTypeDef status;

  status = spi_bus_transfer(dev, tx, rx, len);
  if (status != HAL_OK)
  {
    return status;
  }
  if (rx[1] != b0)
  {
    return HAL_ERROR; /* no echo: ADC missing, unpowered, or out of frame */
  }
  if (third != NULL)
  {
    *third = rx[2];
  }
  return HAL_OK;
}

HAL_StatusTypeDef ads1235_read_reg(spi_bus_dev_t dev, uint8_t addr, uint8_t *value)
{
  return command(dev, (uint8_t)(CMD_RREG | (addr & 0x1FU)), 0x00U, value); /* Table 23 */
}

HAL_StatusTypeDef ads1235_write_reg(spi_bus_dev_t dev, uint8_t addr, uint8_t value)
{
  return command(dev, (uint8_t)(CMD_WREG | (addr & 0x1FU)), value, NULL); /* Table 24 */
}

static HAL_StatusTypeDef write_verify(spi_bus_dev_t dev, uint8_t addr, uint8_t value)
{
  uint8_t readback = 0U;
  HAL_StatusTypeDef status = ads1235_write_reg(dev, addr, value);

  if (status == HAL_OK)
  {
    status = ads1235_read_reg(dev, addr, &readback);
  }
  if ((status == HAL_OK) && (readback != value))
  {
    status = HAL_ERROR;
  }
  return status;
}

HAL_StatusTypeDef ads1235_init(spi_bus_dev_t dev, const ads1235_config_t *cfg)
{
  uint8_t id = 0U;
  uint8_t stat = 0U;
  HAL_StatusTypeDef status;

  if (((unsigned)dev >= SPI_BUS_DEV_COUNT) || (cfg == NULL))
  {
    return HAL_ERROR;
  }

  /* Section 8.4.6.3: CS high first (spi_bus does that between transfers), then RESET */
  status = command(dev, CMD_RESET, 0x00U, NULL);
  if (status != HAL_OK)
  {
    return status;
  }
  HAL_Delay(T_RESET_MS);

  status = ads1235_read_reg(dev, REG_ID, &id);
  if ((status != HAL_OK) || ((id & ID_DEV_ID_MASK) != ID_DEV_ID))
  {
    return HAL_ERROR;
  }

  /* RESET flag must be set after a reset; clear it so a later unexpected reset shows */
  status = ads1235_read_reg(dev, REG_STATUS, &stat);
  if ((status != HAL_OK) || ((stat & ADS1235_STATUS_RESET) == 0U))
  {
    return HAL_ERROR;
  }
  status = ads1235_write_reg(dev, REG_STATUS, 0x00U);
  if (status != HAL_OK)
  {
    return status;
  }

  /* MODE0: bit 7 reserved 0, DR[6:3], FILTER[2:0] */
  status = write_verify(dev, REG_MODE0, (uint8_t)(((cfg->data_rate & 0xFU) << 3) | (cfg->filter & 0x7U)));
  if (status == HAL_OK)
  {
    status = write_verify(dev, REG_MODE1, MODE1_VALUE);
  }
  if (status == HAL_OK)
  {
    status = write_verify(dev, REG_MODE3, MODE3_STATENB);
  }
  if (status == HAL_OK)
  {
    status = write_verify(dev, REG_REF, cfg->ref);
  }
  if (status == HAL_OK)
  {
    status = ads1235_read_reg(dev, REG_PGA, &cached_pga[dev]);
  }
  if (status == HAL_OK)
  {
    status = ads1235_read_reg(dev, REG_INPMUX, &cached_inpmux[dev]);
  }
  return status;
}

HAL_StatusTypeDef ads1235_start(spi_bus_dev_t dev, const ads1235_input_t *in)
{
  uint8_t pga;
  uint8_t inpmux;
  HAL_StatusTypeDef status = HAL_OK;

  if (((unsigned)dev >= SPI_BUS_DEV_COUNT) || (in == NULL))
  {
    return HAL_ERROR;
  }
  pga = (uint8_t)(in->gain & 0x87U); /* BYPASS bit 7, GAIN[2:0]; bits 6:3 reserved 0 */
  inpmux = (uint8_t)(((in->pos & 0xFU) << 4) | (in->neg & 0xFU));

  if (pga != cached_pga[dev])
  {
    status = ads1235_write_reg(dev, REG_PGA, pga);
    cached_pga[dev] = (status == HAL_OK) ? pga : 0xFFU; /* unknown on failure: rewrite next time */
  }
  if ((status == HAL_OK) && (inpmux != cached_inpmux[dev]))
  {
    status = ads1235_write_reg(dev, REG_INPMUX, inpmux);
    cached_inpmux[dev] = (status == HAL_OK) ? inpmux : 0x00U; /* 0x00 is reserved, never requested */
  }
  if (status == HAL_OK)
  {
    status = command(dev, CMD_START, 0x00U, NULL);
  }
  return status;
}

HAL_StatusTypeDef ads1235_read(spi_bus_dev_t dev, int32_t *code, uint8_t *status_byte)
{
  uint8_t tx[RDATA_BYTES] = {CMD_RDATA, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U};
  uint8_t rx[RDATA_BYTES] = {0};
  uint32_t raw;
  HAL_StatusTypeDef status;

  if (status_byte != NULL)
  {
    *status_byte = 0U;
  }
  if (((unsigned)dev >= SPI_BUS_DEV_COUNT) || (code == NULL))
  {
    return HAL_ERROR;
  }

  status = spi_bus_transfer(dev, tx, rx, RDATA_BYTES);
  if (status != HAL_OK)
  {
    return status;
  }
  if (rx[1] != CMD_RDATA)
  {
    return HAL_ERROR;
  }
  if (status_byte != NULL)
  {
    *status_byte = rx[2];
  }
  /* DRDY bit: 1 = data new since the previous read (section 8.5.2.3) */
  if ((rx[2] & ADS1235_STATUS_DRDY) == 0U)
  {
    return HAL_BUSY;
  }
  if ((rx[2] & ADS1235_STATUS_ALARMS) != 0U)
  {
    return HAL_ERROR; /* PGA output out of linear range or reference missing */
  }

  /* 24-bit two's complement, MSB first (section 8.5.3.2); sign-extend */
  raw = ((uint32_t)rx[3] << 16) | ((uint32_t)rx[4] << 8) | (uint32_t)rx[5];
  *code = (int32_t)(raw << 8) >> 8;
  return HAL_OK;
}
