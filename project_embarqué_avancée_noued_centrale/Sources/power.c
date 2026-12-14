/**
  ******************************************************************************
  * @file    power.c
  * @brief   Alimentation : domaine de sauvegarde, LSI, Standby.
  *
  *          En Standby, le regulateur 1,2 V est coupe : RAM, registres et
  *          peripheriques sont perdus. Seuls restent le domaine de
  *          sauvegarde (RTC, Backup SRAM avec son regulateur), le LSI et
  *          les drapeaux de PWR_CSR. Les broches passent en haute
  *          impedance : le MCP2551 maintient le bus recessif (pull-up
  *          interne sur TXD). PB7/PB8 (I2C) sont tirees a 1 par les
  *          pull-ups du module LCD : le bus reste au repos et le PCF8574
  *          garde ses sorties. Le LCD est quand meme reinitialise et
  *          reecrit a chaque reveil (app.c).
  ******************************************************************************
  */

#include "power.h"
#include "rtc.h"
#include "systick.h"

uint8_t Power_Init(void)
{
  uint32_t start;

  /* 1. Horloge de l'interface PWR (APB1) */
  RCC->APB1ENR |= RCC_APB1ENR_PWREN;
  (void)RCC->APB1ENR;                       /* delai apres activation d'horloge (errata) */

  /* 2. DBP : ecriture autorisee dans le domaine de sauvegarde (RCC_BDCR,
   *    RTC, Backup SRAM) ; la protection revient a chaque reset */
  PWR->CR |= PWR_CR_DBP;

  /* 3. LSI : RCC_CSR est remis a zero par le reset de sortie de Standby,
   *    le LSI (horloge de la RTC) doit donc etre relance a chaque fois */
  RCC->CSR |= RCC_CSR_LSION;
  start = Tick_Get();
  while ((RCC->CSR & RCC_CSR_LSIRDY) == 0U)
  {
    if (Tick_Elapsed(start) > RTC_TIMEOUT_MS)
    {
      return 0U;
    }
  }

#if (DEBUG_STANDBY != 0)
  /* 4. Debogage avec Standby : le coeur reste alimente et la sonde reste
   *    connectee ; la sortie de Standby reste un reset */
  DBGMCU->CR |= DBGMCU_CR_DBG_STANDBY;
#endif

  return 1U;
}

uint8_t Power_WokeFromStandby(void)
{
  if ((PWR->CSR & PWR_CSR_SBF) != 0U)
  {
    PWR->CR |= PWR_CR_CSBF;                 /* efface SBF (lu a 0) */
    return 1U;
  }
  return 0U;
}

void Power_EnterStandby(void)
{
  uint32_t i;

  /* 1. Aucune interruption en attente ne doit empecher l'entree en Standby :
   *    SysTick arrete, interruptions des peripheriques desactivees et
   *    effacees dans le NVIC */
  SysTick_Stop();
  for (i = 0U; i < 8U; i++)
  {
    NVIC->ICER[i] = 0xFFFFFFFFU;
    NVIC->ICPR[i] = 0xFFFFFFFFU;
  }

  /* 2. Wakeup timer de la RTC arme pour 30 s (WUTE, WUTIE), WUTF efface */
  RTC_ArmWakeup();

  /* 3. WUF efface apres WUTF : sinon la sortie de Standby est immediate */
  PWR->CR |= PWR_CR_CWUF;

  /* 4. Standby : PDDS = 1 (Power Down DeepSleep), SLEEPDEEP = 1, puis WFI */
  PWR->CR  |= PWR_CR_PDDS;
  SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
  __DSB();                                  /* ecritures (Backup SRAM...) terminees */
  __WFI();

  /* Non atteint : la sortie de Standby est un reset. Si WFI revenait quand
   * meme (evenement en attente), le cycle repart par un reset logiciel. */
  NVIC_SystemReset();
}
