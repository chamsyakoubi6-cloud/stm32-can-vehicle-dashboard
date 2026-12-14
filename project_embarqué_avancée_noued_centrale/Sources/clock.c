/**
  ******************************************************************************
  * @file    clock.c
  * @brief   Configuration de l'horloge systeme : HSI 16 MHz, sans PLL.
  *
  *          Apres un reset (y compris la sortie de Standby), le STM32F407
  *          demarre deja sur le HSI 16 MHz et SystemInit() (fichier
  *          system_stm32f4xx.c du projet) ne touche pas au RCC : il active
  *          seulement le FPU. Clock_Init() impose donc explicitement l'etat
  *          voulu, ce qui documente le choix et protege contre une
  *          configuration laissee par un autre programme.
  ******************************************************************************
  */

#include "clock.h"

void Clock_Init(void)
{
  /* 1. HSI allume et stable */
  RCC->CR |= RCC_CR_HSION;
  while ((RCC->CR & RCC_CR_HSIRDY) == 0U)
  {
  }

  /* 2. Prediviseurs AHB = /1, APB1 = /1, APB2 = /1
   *    -> HCLK = PCLK1 = PCLK2 = 16 MHz (APB1 max 42 MHz, APB2 max 84 MHz) */
  RCC->CFGR &= ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2);

  /* 3. SYSCLK = HSI (SW = 00), puis attente de la confirmation (SWS = 00) */
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_HSI;
  while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI)
  {
  }

  /* 4. PLL, HSE et CSS inutiles : arretes. Le PLL ne peut etre arrete
   *    qu'une fois qu'il ne fournit plus SYSCLK (etape 3). */
  RCC->CR &= ~(RCC_CR_PLLON | RCC_CR_CSSON | RCC_CR_HSEON);

  /* 5. Flash : 0 wait state, suffisant jusqu'a 30 MHz pour VDD = 2,7..3,6 V.
   *    La latence est reduite apres le passage sur HSI (ordre impose). */
  FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY) | FLASH_ACR_LATENCY_0WS;

  /* 6. Variable CMSIS SystemCoreClock = 16 000 000 */
  SystemCoreClockUpdate();
}
