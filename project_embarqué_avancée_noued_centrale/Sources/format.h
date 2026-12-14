/**
  ******************************************************************************
  * @file    format.h
  * @brief   Conversion des valeurs en texte, sans sprintf ni float :
  *          entiers, tensions en mV et temperatures en demi-degres.
  *          Toutes les fonctions terminent le texte par '\0' et renvoient
  *          le nombre de caracteres ecrits (sans le '\0').
  ******************************************************************************
  */

#ifndef FORMAT_H
#define FORMAT_H

#include <stdint.h>

/* Copie de 'src' dans 'dst'. */
uint32_t Fmt_Copy(char *dst, const char *src);

/* Entier non signe en decimal, sans zero de tete : 0 -> "0", 3300 -> "3300". */
uint32_t Fmt_Uint(char *dst, uint32_t value);

/* Tension en mV : "3300" */
uint32_t Fmt_Millivolts(char *dst, uint16_t mv);

/* Tension en volts avec 3 decimales : 3300 -> "3.300", 45 -> "0.045" */
uint32_t Fmt_Volts(char *dst, uint16_t mv);

/* Champ de 4 caracteres pour le LCD, cadre a droite : "3300", " 450" ;
 * "--  " si la valeur est invalide, "++++" au-dela de 9999 mV.             */
uint32_t Fmt_VoltageField(char *dst, uint16_t mv, uint8_t valid);

/* Temperature en demi-degres -> "[signe]entier.decimale" :
 *   plus_sign  : 1 pour ecrire '+' devant une valeur positive ou nulle
 *   min_digits : nombre minimal de chiffres de la partie entiere
 * Exemples : (51, 1, 2) -> "+25.5" ; (10, 1, 2) -> "+05.0" ;
 *            (-1, 0, 1) -> "-0.5" ; (250, 1, 2) -> "+125.0"               */
uint32_t Fmt_Temperature(char *dst, int16_t half_deg, uint8_t plus_sign, uint8_t min_digits);

#endif /* FORMAT_H */
