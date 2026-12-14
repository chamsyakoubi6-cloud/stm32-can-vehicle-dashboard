/**
  ******************************************************************************
  * @file    main.c
  * @brief   Noeud central (STM32F407VG) - Supervision en ligne d'un tableau
  *          de bord de vehicule.
  *
  *          Interroge les noeuds 1 (V1, V2, V3) et 2 (temperature) par CAN,
  *          sauvegarde les valeurs en Backup SRAM, les affiche sur le LCD
  *          et les publie en MQTT via l'ESP32, puis passe 30 s en Standby.
  *          La sortie de Standby est un reset : le programme repart ici.
  ******************************************************************************
  */

#include "clock.h"
#include "systick.h"
#include "app.h"

int main(void)
{
  Clock_Init();     /* SYSCLK = HSI 16 MHz, sans PLL, Flash 0 wait state */
  SysTick_Init();   /* base de temps 1 ms (delais et timeouts)           */
  App_Run();        /* cycle du noeud central : ne revient jamais        */
}
