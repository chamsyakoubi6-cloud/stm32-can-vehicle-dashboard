/**
  ******************************************************************************
  * @file    gpio.c
  * @brief   Configuration d'une broche en fonction alternative (CAN, I2C,
  *          USART). L'horloge du port doit deja etre activee.
  ******************************************************************************
  */

#include "gpio.h"

void GPIO_ConfigAF(GPIO_TypeDef *port, uint32_t pin, uint32_t af,
                   uint32_t out_type, uint32_t pull)
{
  uint32_t afr_index = pin >> 3;             /* AFR[0] : broches 0..7, AFR[1] : 8..15 */
  uint32_t afr_pos   = (pin & 7U) * 4U;      /* 4 bits par broche                     */

  /* Numero de fonction alternative choisi avant le passage en mode AF */
  port->AFR[afr_index] = (port->AFR[afr_index] & ~(0xFUL << afr_pos)) | (af << afr_pos);

  port->OTYPER  = (port->OTYPER & ~(1UL << pin)) | (out_type << pin);
  port->OSPEEDR = (port->OSPEEDR & ~(3UL << (2U * pin))) | (1UL << (2U * pin));  /* 01 : vitesse moyenne */
  port->PUPDR   = (port->PUPDR & ~(3UL << (2U * pin))) | (pull << (2U * pin));
  port->MODER   = (port->MODER & ~(3UL << (2U * pin))) | (2UL << (2U * pin));    /* 10 : fonction alternative */
}
