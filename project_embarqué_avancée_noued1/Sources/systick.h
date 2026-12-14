/**
  ******************************************************************************
  * @file    systick.h
  * @brief   Base de temps 1 ms (SysTick) : compteur de millisecondes,
  *          delais bloquants et mesure des timeouts.
  ******************************************************************************
  */

#ifndef SYSTICK_H
#define SYSTICK_H

#include "config.h"

/* SysTick sur HCLK (16 MHz), rechargement SYSTICK_RELOAD (15999) :
 * une interruption SysTick_Handler toutes les 1 ms.                        */
void SysTick_Init(void);

/* Arret du SysTick et effacement d'une interruption en attente
 * (avant l'entree en Standby).                                             */
void SysTick_Stop(void);

/* Nombre de millisecondes ecoulees depuis SysTick_Init().                  */
uint32_t Tick_Get(void);

/* Millisecondes ecoulees depuis l'instant 'start' (valeur de Tick_Get()).
 * Resultat correct meme quand le compteur 32 bits deborde (49 jours).     */
uint32_t Tick_Elapsed(uint32_t start);

/* Attente active d'au moins 'ms' millisecondes.                            */
void Delay_ms(uint32_t ms);

#endif /* SYSTICK_H */
