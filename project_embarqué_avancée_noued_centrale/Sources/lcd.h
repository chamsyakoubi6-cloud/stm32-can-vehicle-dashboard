/**
  ******************************************************************************
  * @file    lcd.h
  * @brief   Afficheur LCD 16x2 (HD44780) en mode 4 bits via un PCF8574 sur
  *          I2C1. Brochage du PCF8574 et adresses dans config.h.
  ******************************************************************************
  */

#ifndef LCD_H
#define LCD_H

#include "config.h"

#define LCD_COLUMNS             16U

/* Codes de retour */
#define LCD_OK                  0
#define LCD_ERR_ABSENT          1   /* aucun PCF8574 ne repond (0x27 / 0x3F) */
#define LCD_ERR_I2C             2   /* echec d'un transfert I2C              */

/* Appele apres chaque reset, sortie de Standby comprise : recherche du
 * PCF8574 (0x27 puis 0x3F), puis sequence d'initialisation complete du
 * HD44780 en mode 4 bits (2 lignes, curseur invisible). La sequence
 * 3 x 0x3 puis 0x2 resynchronise le HD44780 quel que soit son etat (mode
 * 8 bits a la mise sous tension, ou mode 4 bits deja configure).
 * I2C1_Init() doit avoir ete appele.                                       */
int LCD_Init(void);

/* Ecrit une ligne complete (line = 0 ou 1) : le texte est tronque ou
 * complete par des espaces jusqu'a 16 caracteres.                          */
int LCD_WriteLine(uint8_t line, const char *text);

/* Efface l'afficheur (commande 0x01, 2 ms).                                */
int LCD_Clear(void);

/* Adresse 7 bits du PCF8574 detecte (0 si absent).                         */
uint8_t LCD_Address(void);

#endif /* LCD_H */
