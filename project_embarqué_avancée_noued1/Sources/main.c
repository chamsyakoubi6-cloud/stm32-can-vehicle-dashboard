/**
  ******************************************************************************
  * @file    main.c
  * @brief   Noeud 1 (STM32F407VG) - Supervision en ligne d'un tableau de
  *          bord de vehicule : mesure de V1, V2, V3 (ADC1) et reponse aux
  *          commandes CAN du noeud central, avec mise en sommeil entre deux
  *          cycles.
  ******************************************************************************
  */

#include "clock.h"
#include "systick.h"
#include "node1.h"

int main(void)
{
  Clock_Init();     /* SYSCLK = HSI 16 MHz, sans PLL, Flash 0 wait state */
  SysTick_Init();   /* base de temps 1 ms (delais et timeouts)           */
  Node1_Run();      /* programme du noeud 1 : ne revient jamais          */
}
