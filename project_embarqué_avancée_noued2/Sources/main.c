/**
  ******************************************************************************
  * @file    main.c
  * @brief   Noeud 2 (STM32F407VG) - Supervision en ligne d'un tableau de
  *          bord de vehicule : temperature du DS1621 (I2C1) renvoyee au
  *          noeud central sur commande CAN, avec mise en sommeil entre deux
  *          cycles.
  ******************************************************************************
  */

#include "clock.h"
#include "systick.h"
#include "node2.h"

int main(void)
{
  Clock_Init();     /* SYSCLK = HSI 16 MHz, sans PLL, Flash 0 wait state */
  SysTick_Init();   /* base de temps 1 ms (delais et timeouts)           */
  Node2_Run();      /* programme du noeud 2 : ne revient jamais          */
}
