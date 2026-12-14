/**
  ******************************************************************************
  * @file    rtc.c
  * @brief   RTC sur LSI et wakeup timer de sortie de Standby.
  *          Les registres de la RTC sont proteges en ecriture : sequence de
  *          deverrouillage 0xCA puis 0x53 dans RTC_WPR, reverrouillage par
  *          une autre valeur.
  ******************************************************************************
  */

#include "rtc.h"
#include "systick.h"

/* Contenu attendu de RTC_PRER : PREDIV_A (bits 22..16), PREDIV_S (14..0) */
#define RTC_PRER_VALUE          (((uint32_t)RTC_PREDIV_A << 16) | RTC_PREDIV_S)

static void RTC_Unlock(void)
{
  RTC->WPR = 0xCAU;
  RTC->WPR = 0x53U;
}

static void RTC_Lock(void)
{
  RTC->WPR = 0xFFU;
}

/* Attente de WUTWF (wakeup timer modifiable), au plus 2 periodes de RTCCLK
 * (~62 us) apres WUTE = 0. Boucle bornee sans SysTick : elle sert aussi
 * juste avant le Standby, SysTick arrete.                                  */
static uint8_t RTC_WaitWutwf(void)
{
  uint32_t guard = 100000U;                 /* ~30 ms a 16 MHz */

  while ((RTC->ISR & RTC_ISR_WUTWF) == 0U)
  {
    if (guard == 0U)
    {
      return 0U;
    }
    guard--;
  }
  return 1U;
}

uint8_t RTC_Init(void)
{
  uint32_t start;

  /* 1. RTCCLK = LSI (RTCSEL = 10) puis RTC activee (RTCEN). RTCSEL ne peut
   *    plus etre change une fois ecrit, sauf apres un reset du domaine de
   *    sauvegarde (BDRST), qui n'efface pas la Backup SRAM. */
  if ((RCC->BDCR & RCC_BDCR_RTCSEL) != RCC_BDCR_RTCSEL_1)
  {
    if ((RCC->BDCR & RCC_BDCR_RTCSEL) != 0U)
    {
      RCC->BDCR |= RCC_BDCR_BDRST;          /* autre source deja choisie */
      RCC->BDCR &= ~RCC_BDCR_BDRST;
    }
    RCC->BDCR |= RCC_BDCR_RTCSEL_1;
  }
  RCC->BDCR |= RCC_BDCR_RTCEN;

  RTC_Unlock();

  /* 2. Mode initialisation : INIT = 1, puis attente de INITF */
  RTC->ISR |= RTC_ISR_INIT;
  start = Tick_Get();
  while ((RTC->ISR & RTC_ISR_INITF) == 0U)
  {
    if (Tick_Elapsed(start) > RTC_TIMEOUT_MS)
    {
      RTC_Lock();
      return 0U;
    }
  }

  /* 3. Prediviseurs, en deux ecritures separees (PREDIV_S puis PREDIV_A) :
   *    ck_spre = 32 kHz / ((127 + 1) x (249 + 1)) = 1 Hz (LSI imprecis) */
  RTC->PRER  = RTC_PREDIV_S;
  RTC->PRER |= (uint32_t)RTC_PREDIV_A << 16;
  RTC->CR   &= ~RTC_CR_FMT;                 /* format 24 h */

  /* 4. Sortie du mode initialisation : le calendrier demarre */
  RTC->ISR &= ~RTC_ISR_INIT;

  /* 5. Wakeup timer arrete, horloge ck_spre (WUCKSEL = 10x), WUTR = 29 :
   *    il sera arme juste avant chaque Standby (RTC_ArmWakeup) */
  RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
  if (RTC_WaitWutwf() == 0U)
  {
    RTC_Lock();
    return 0U;
  }
  RTC->WUTR = RTC_WUTR_VALUE;
  RTC->CR   = (RTC->CR & ~RTC_CR_WUCKSEL) | RTC_CR_WUCKSEL_2;

  RTC_Lock();
  return 1U;
}

uint8_t RTC_IsConfigured(void)
{
  uint32_t bdcr = RCC->BDCR;

  if ((bdcr & RCC_BDCR_RTCEN) == 0U)
  {
    return 0U;
  }
  if ((bdcr & RCC_BDCR_RTCSEL) != RCC_BDCR_RTCSEL_1)
  {
    return 0U;
  }
  return (RTC->PRER == RTC_PRER_VALUE) ? 1U : 0U;
}

void RTC_ArmWakeup(void)
{
  RTC_Unlock();

  /* 1. Arret du wakeup timer : il sera recharge, le Standby durera donc
   *    CYCLE_PERIOD_S a partir de maintenant */
  RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
  (void)RTC_WaitWutwf();

  /* 2. Periode : (WUTR + 1) x 1 s = 30 s, horloge ck_spre */
  RTC->WUTR = RTC_WUTR_VALUE;
  RTC->CR   = (RTC->CR & ~RTC_CR_WUCKSEL) | RTC_CR_WUCKSEL_2;

  /* 3. WUTF efface : drapeau rc_w0, on ecrit 0 sur WUTF et 1 sur les autres
   *    drapeaux (sans effet) ; INIT reste a 0 */
  RTC->ISR = ~(RTC_ISR_WUTF | RTC_ISR_INIT);

  /* 4. Reveil arme : WUTIE (evenement de sortie de Standby) et WUTE */
  RTC->CR |= RTC_CR_WUTIE | RTC_CR_WUTE;

  RTC_Lock();
}
