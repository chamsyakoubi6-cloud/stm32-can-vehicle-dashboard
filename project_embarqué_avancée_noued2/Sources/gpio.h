/**
  ******************************************************************************
  * @file    gpio.h
  * @brief   Configuration d'une broche en fonction alternative (CAN, I2C,
  *          USART). L'horloge du port doit deja etre activee.
  ******************************************************************************
  */

#ifndef GPIO_H
#define GPIO_H

#include "config.h"

/* Type de sortie (registre OTYPER) */
#define GPIO_PUSH_PULL          0U
#define GPIO_OPEN_DRAIN         1U

/* Resistance de tirage (registre PUPDR) */
#define GPIO_NO_PULL            0U
#define GPIO_PULL_UP            1U
#define GPIO_PULL_DOWN          2U

/* Broche 'pin' (0..15) du port en fonction alternative 'af' (0..15),
 * vitesse moyenne, type de sortie et tirage choisis.                       */
void GPIO_ConfigAF(GPIO_TypeDef *port, uint32_t pin, uint32_t af,
                   uint32_t out_type, uint32_t pull);

#endif /* GPIO_H */
