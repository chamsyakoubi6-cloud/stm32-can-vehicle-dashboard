/**
  ******************************************************************************
  * @file    power.h
  * @brief   Alimentation : acces au domaine de sauvegarde et LSI apres chaque
  *          reset, detection de la sortie de Standby (SBF), entree en
  *          Standby avec reveil par le wakeup timer de la RTC.
  ******************************************************************************
  */

#ifndef POWER_H
#define POWER_H

#include "config.h"

/* A chaque reset (demarrage a froid ou sortie de Standby) : horloge PWR,
 * DBP (ecriture du domaine de sauvegarde), LSI (horloge de la RTC, arrete
 * par le reset). Renvoie 1 si le LSI est pret.                             */
uint8_t Power_Init(void);

/* 1 si le reset vient d'une sortie de Standby (SBF de PWR_CSR, efface
 * ensuite par CSBF), 0 pour un demarrage a froid.                          */
uint8_t Power_WokeFromStandby(void);

/* Entree en Standby pour CYCLE_PERIOD_S : interruptions coupees, wakeup
 * timer arme (WUTE, WUTIE), WUTF puis WUF effaces, PDDS, SLEEPDEEP et WFI.
 * Ne revient pas : la sortie de Standby est un reset.                      */
__NO_RETURN void Power_EnterStandby(void);

#endif /* POWER_H */
