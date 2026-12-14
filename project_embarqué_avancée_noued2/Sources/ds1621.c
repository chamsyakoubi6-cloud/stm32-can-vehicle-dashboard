/**
  ******************************************************************************
  * @file    ds1621.c
  * @brief   Thermometre numerique DS1621 sur I2C1.
  *
  *          Lecture (temperature, configuration) : START, adresse + W,
  *          commande, START repete, adresse + R, octet(s), STOP
  *          (I2C1_WriteRead). Ecriture : START, adresse + W, commande,
  *          donnee eventuelle, STOP (I2C1_Write).
  ******************************************************************************
  */

#include "ds1621.h"
#include "i2c.h"

int DS1621_ReadConfig(uint8_t *cfg)
{
  static const uint8_t cmd = DS1621_CMD_ACCESS_CFG;

  return I2C1_WriteRead(DS1621_ADDR, &cmd, 1U, cfg, 1U);
}

int DS1621_WriteConfig(uint8_t cfg)
{
  uint8_t buf[2];

  buf[0] = DS1621_CMD_ACCESS_CFG;
  buf[1] = cfg;
  return I2C1_Write(DS1621_ADDR, buf, 2U);
}

int DS1621_StartConvert(void)
{
  static const uint8_t cmd = DS1621_CMD_START_CONV;

  return I2C1_Write(DS1621_ADDR, &cmd, 1U);
}

int DS1621_ReadTemperature(uint8_t raw[2])
{
  static const uint8_t cmd = DS1621_CMD_READ_TEMP;

  return I2C1_WriteRead(DS1621_ADDR, &cmd, 1U, raw, 2U);
}

int16_t DS1621_ToHalfDegrees(const uint8_t raw[2])
{
  int16_t integer = (int16_t)raw[0];

  if (integer > 127)
  {
    integer = (int16_t)(integer - 256);     /* partie entiere en complement a 2 */
  }
  return (int16_t)((integer * 2) + (((raw[1] & 0x80U) != 0U) ? 1 : 0));
}

uint8_t DS1621_IsPlausible(const uint8_t raw[2])
{
  int16_t half_deg;

  if ((raw[1] & 0x7FU) != 0U)
  {
    return 0U;                              /* resolution 0,5 C : 7 bits faibles a 0 */
  }
  half_deg = DS1621_ToHalfDegrees(raw);
  return ((half_deg >= DS1621_TEMP_MIN_HALF) && (half_deg <= DS1621_TEMP_MAX_HALF)) ? 1U : 0U;
}
