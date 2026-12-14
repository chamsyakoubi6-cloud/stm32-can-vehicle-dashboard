/**
  ******************************************************************************
  * @file    rtc.h
  * @brief   RTC cadencee par le LSI (pas de quartz LSE sur la Discovery) et
  *          wakeup timer de sortie de Standby (CYCLE_PERIOD_S = 30 s).
  *          Power_Init() doit avoir active le LSI et l'acces au domaine de
  *          sauvegarde (DBP).
  ******************************************************************************
  */

#ifndef RTC_H
#define RTC_H

#include "config.h"

/* Demarrage a froid : RTCCLK = LSI, RTC activee, prediviseurs 127 / 249
 * (ck_spre ~ 1 Hz), wakeup timer arrete sur ck_spre avec WUTR = 29.
 * Renvoie 1 en cas de succes.                                              */
uint8_t RTC_Init(void);

/* 1 si la RTC tourne deja sur le LSI avec nos prediviseurs (cas normal a la
 * sortie de Standby : le domaine de sauvegarde n'est pas remis a zero).    */
uint8_t RTC_IsConfigured(void);

/* Avant le Standby : recharge du wakeup timer (30 s a partir de maintenant),
 * effacement de WUTF, puis WUTIE et WUTE. N'utilise pas le SysTick.        */
void RTC_ArmWakeup(void);

#endif /* RTC_H */
