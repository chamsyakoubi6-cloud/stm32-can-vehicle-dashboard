/**
  ******************************************************************************
  * @file    systick.c
  * @brief   Base de temps 1 ms (SysTick) : compteur de millisecondes,
  *          delais bloquants et mesure des timeouts.
  ******************************************************************************
  */

#include "systick.h"

/* Compteur de millisecondes, incremente par SysTick_Handler */
static volatile uint32_t s_ticks_ms = 0U;

void SysTick_Init(void)
{
  SysTick->CTRL = 0U;                        /* compteur arrete pendant la configuration */
  SysTick->LOAD = SYSTICK_RELOAD;            /* 15999 : 16 000 cycles = 1 ms a 16 MHz    */
  SysTick->VAL  = 0U;                        /* remise a zero du compteur courant        */
  NVIC_SetPriority(SysTick_IRQn, PRIO_SYSTICK);
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk /* horloge = HCLK (16 MHz)                  */
                | SysTick_CTRL_TICKINT_Msk   /* interruption a chaque passage a 0        */
                | SysTick_CTRL_ENABLE_Msk;   /* demarrage du compteur                    */
}

void SysTick_Stop(void)
{
  SysTick->CTRL = 0U;                        /* compteur et interruption arretes          */
  SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;        /* efface une interruption SysTick en attente */
}

/* Handler du fichier startup_stm32f407xx.s */
void SysTick_Handler(void)
{
  s_ticks_ms++;
}

uint32_t Tick_Get(void)
{
  return s_ticks_ms;
}

uint32_t Tick_Elapsed(uint32_t start)
{
  /* Soustraction non signee : juste meme apres le debordement du compteur */
  return s_ticks_ms - start;
}

void Delay_ms(uint32_t ms)
{
  uint32_t start = s_ticks_ms;

  /* '<=' : on attend un tick de plus, car le premier tick peut arriver
   * juste apres l'appel. Duree reelle comprise entre ms et ms + 1.       */
  while ((s_ticks_ms - start) <= ms)
  {
  }
}
