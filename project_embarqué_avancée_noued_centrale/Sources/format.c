/**
  ******************************************************************************
  * @file    format.c
  * @brief   Conversion des valeurs en texte, sans sprintf ni float.
  ******************************************************************************
  */

#include "format.h"

uint32_t Fmt_Copy(char *dst, const char *src)
{
  uint32_t n = 0U;

  while (src[n] != '\0')
  {
    dst[n] = src[n];
    n++;
  }
  dst[n] = '\0';
  return n;
}

uint32_t Fmt_Uint(char *dst, uint32_t value)
{
  char     tmp[10];                         /* 4 294 967 295 : 10 chiffres au plus */
  uint32_t i = 0U;
  uint32_t n = 0U;

  /* Chiffres obtenus du poids faible au poids fort, puis remis dans l'ordre */
  do
  {
    tmp[i] = (char)('0' + (value % 10U));
    value /= 10U;
    i++;
  } while (value != 0U);

  while (i > 0U)
  {
    i--;
    dst[n] = tmp[i];
    n++;
  }
  dst[n] = '\0';
  return n;
}

uint32_t Fmt_Millivolts(char *dst, uint16_t mv)
{
  return Fmt_Uint(dst, mv);
}

uint32_t Fmt_Volts(char *dst, uint16_t mv)
{
  uint32_t n = Fmt_Uint(dst, (uint32_t)mv / 1000U);
  uint32_t frac = (uint32_t)mv % 1000U;

  dst[n++] = '.';
  dst[n++] = (char)('0' + (frac / 100U));          /* 3 decimales, zeros compris */
  dst[n++] = (char)('0' + ((frac / 10U) % 10U));
  dst[n++] = (char)('0' + (frac % 10U));
  dst[n] = '\0';
  return n;
}

uint32_t Fmt_VoltageField(char *dst, uint16_t mv, uint8_t valid)
{
  char     digits[6];
  uint32_t len;
  uint32_t i;

  if (valid == 0U)
  {
    return Fmt_Copy(dst, "--  ");
  }
  if (mv > 9999U)
  {
    return Fmt_Copy(dst, "++++");             /* depasse le champ de 4 chiffres */
  }

  len = Fmt_Uint(digits, mv);
  for (i = 0U; i < (4U - len); i++)
  {
    dst[i] = ' ';                            /* cadrage a droite */
  }
  (void)Fmt_Copy(&dst[i], digits);
  return 4U;
}

uint32_t Fmt_Temperature(char *dst, int16_t half_deg, uint8_t plus_sign, uint8_t min_digits)
{
  uint32_t n = 0U;
  uint32_t magnitude;                       /* valeur absolue en demi-degres */
  uint32_t integer;
  uint32_t digits;
  uint32_t tmp;

  if (half_deg < 0)
  {
    dst[n++] = '-';
    magnitude = (uint32_t)(-(int32_t)half_deg);
  }
  else
  {
    if (plus_sign != 0U)
    {
      dst[n++] = '+';
    }
    magnitude = (uint32_t)half_deg;
  }

  integer = magnitude / 2U;

  /* Zeros de tete jusqu'a 'min_digits' chiffres */
  digits = 1U;
  for (tmp = integer; tmp >= 10U; tmp /= 10U)
  {
    digits++;
  }
  while (digits < min_digits)
  {
    dst[n++] = '0';
    digits++;
  }

  n += Fmt_Uint(&dst[n], integer);
  dst[n++] = '.';
  dst[n++] = ((magnitude % 2U) != 0U) ? '5' : '0';  /* demi-degre */
  dst[n] = '\0';
  return n;
}
