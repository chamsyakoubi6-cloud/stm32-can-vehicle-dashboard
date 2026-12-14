/**
  ******************************************************************************
  * @file    i2c.h
  * @brief   I2C1 maitre, par scrutation avec timeouts (PB8 = SCL,
  *          PB7 = SDA, mode standard 100 kHz, sans tirage interne).
  *          Fichier commun au noeud central (LCD) et au noeud 2 (DS1621).
  ******************************************************************************
  */

#ifndef I2C_H
#define I2C_H

#include "config.h"

/* Codes de retour */
#define I2C_OK                  0
#define I2C_ERR_NACK            1   /* adresse ou octet non acquitte   */
#define I2C_ERR_TIMEOUT         2   /* evenement attendu non obtenu    */
#define I2C_ERR_BUSY            3   /* bus occupe (BUSY reste a 1)     */
#define I2C_ERR_PARAM           4   /* longueur non prise en charge    */

/* Horloges, deblocage eventuel du bus, broches PB8/PB7 en AF4 open-drain,
 * I2C1 a 100 kHz (FREQ = 16, CCR = 80, TRISE = 17).                       */
void I2C1_Init(void);

/* Ecriture de 'len' octets vers l'esclave d'adresse 7 bits 'addr'
 * (START, adresse + W, donnees, STOP). len = 0 : adresse seule.            */
int I2C1_Write(uint8_t addr, const uint8_t *data, uint32_t len);

/* 1 si un esclave acquitte l'adresse 7 bits 'addr', 0 sinon.               */
uint8_t I2C1_Probe(uint8_t addr);

/* Ecriture puis lecture avec START repete (ex. commande du DS1621 puis
 * lecture du resultat) : START, adresse + W, 'wlen' octets (wlen >= 1),
 * START repete, adresse + R, 'rlen' octets lus (1 ou 2), STOP.
 * Renvoie I2C_ERR_PARAM si wlen = 0 ou si rlen n'est pas 1 ou 2.           */
int I2C1_WriteRead(uint8_t addr, const uint8_t *wdata, uint32_t wlen,
                   uint8_t *rdata, uint32_t rlen);

#endif /* I2C_H */
