/**
  ******************************************************************************
  * @file    ds1621.h
  * @brief   Thermometre numerique DS1621 sur I2C1 (adresse DS1621_ADDR).
  *          Commandes, bits et durees : datasheet du DS1621.
  ******************************************************************************
  */

#ifndef DS1621_H
#define DS1621_H

#include "config.h"

/* Commandes (datasheet, tableau 3) */
#define DS1621_CMD_READ_TEMP    0xAAU   /* derniere conversion : 2 octets        */
#define DS1621_CMD_ACCESS_CFG   0xACU   /* registre de configuration : 1 octet   */
#define DS1621_CMD_START_CONV   0xEEU   /* demarrage des conversions             */
#define DS1621_CMD_STOP_CONV    0x22U   /* arret des conversions (non utilise)   */

/* Registre de configuration : DONE THF TLF NVB 1 0 POL 1SHOT */
#define DS1621_CFG_DONE         0x80U   /* conversion terminee (lecture seule)   */
#define DS1621_CFG_THF          0x40U   /* temperature >= TH atteinte            */
#define DS1621_CFG_TLF          0x20U   /* temperature <= TL atteinte            */
#define DS1621_CFG_NVB          0x10U   /* ecriture EEPROM en cours              */
#define DS1621_CFG_POL          0x02U   /* polarite de TOUT (EEPROM)             */
#define DS1621_CFG_1SHOT        0x01U   /* 1 : une conversion, 0 : continu (EEPROM) */

/* Acces au DS1621 ; renvoient I2C_OK ou un code d'erreur I2C. */
int DS1621_ReadConfig(uint8_t *cfg);            /* ACh, lecture d'un octet  */
int DS1621_WriteConfig(uint8_t cfg);            /* ACh + octet              */
int DS1621_StartConvert(void);                  /* EEh                      */
int DS1621_ReadTemperature(uint8_t raw[2]);     /* AAh, lecture de 2 octets */

/* Temperature en demi-degres : octet 0 = partie entiere signee, octet 1 =
 * 0x80 si +0,5 C (format du DS1621 et du protocole CAN).                   */
int16_t DS1621_ToHalfDegrees(const uint8_t raw[2]);

/* 1 si la valeur lue est coherente : 7 bits de poids faible du 2e octet a
 * 0, et temperature entre -55 et +125 C.                                    */
uint8_t DS1621_IsPlausible(const uint8_t raw[2]);

#endif /* DS1621_H */
