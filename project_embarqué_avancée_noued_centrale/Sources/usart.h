/**
  ******************************************************************************
  * @file    usart.h
  * @brief   USART2 vers l'ESP32 : 115200 bauds 8N1 (PA2 = TX, PA3 = RX).
  *          Emission par scrutation, reception par interruption dans un
  *          tampon circulaire.
  ******************************************************************************
  */

#ifndef USART_H
#define USART_H

#include "config.h"

/* Horloges, broches PA2/PA3 en AF7, 115200 bauds 8N1, interruption RXNE. */
void USART2_Init(void);

/* Emission d'un octet / d'une chaine terminee par '\0' (bloquant).        */
void USART2_SendByte(uint8_t c);
void USART2_SendString(const char *s);

/* Lecture d'un octet recu : renvoie 1 si un octet a ete copie dans 'c',
 * 0 si le tampon est vide.                                                 */
uint8_t USART2_ReadByte(uint8_t *c);

/* Oubli des octets recus non lus.                                          */
void USART2_FlushRx(void);

/* Octets perdus (tampon plein ou debordement materiel ORE).                */
uint32_t USART2_LostBytes(void);

#endif /* USART_H */
