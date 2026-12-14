/**
  ******************************************************************************
  * @file    clock.h
  * @brief   Configuration de l'horloge systeme : HSI 16 MHz, sans PLL.
  ******************************************************************************
  */

#ifndef CLOCK_H
#define CLOCK_H

#include "config.h"

/* SYSCLK = HSI 16 MHz, AHB/APB1/APB2 = /1, Flash 0 wait state,
 * PLL et HSE arretes. Met a jour SystemCoreClock (CMSIS).                   */
void Clock_Init(void);

#endif /* CLOCK_H */
