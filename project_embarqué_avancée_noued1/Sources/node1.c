/**
  ******************************************************************************
  * @file    node1.c
  * @brief   Noeud 1 : mesure de V1, V2, V3 a la demande du noeud central.
  *
  *          Boucle principale : chaque trame recue (file remplie par
  *          CAN1_RX0_IRQHandler) est traitee ; une commande 0x58C a 0x58E
  *          declenche la mesure de la tension correspondante et l'envoi de
  *          la reponse 0x6A0 a 0x6A2. Sans commande pendant
  *          CAN_NODE_IDLE_MS (can_protocol.h), le noeud s'endort : CAN en
  *          Sleep (AWUM = 1), horloges coupees, SysTick arrete, WFI. La
  *          trame qui reveille le controleur est perdue ; la suivante
  *          (retransmission ou nouvel essai du noeud central) declenche
  *          l'interruption CAN1_RX0 qui reveille le processeur. Le noeud
  *          reste ensuite eveille au moins CAN_NODE_IDLE_MS.
  ******************************************************************************
  */

#include <stddef.h>
#include "node1.h"
#include "can_protocol.h"
#include "systick.h"
#include "can.h"
#include "adc.h"

volatile Node1_Diag_t Node1_Diag;

/* Pour V1, V2, V3 : canal de l'ADC */
static const uint32_t k_adc_channel[3] = { ADC_CHANNEL_V1, ADC_CHANNEL_V2, ADC_CHANNEL_V3 };

#if (NODE1_ADC_TEST == 0)
/* Filtre du noeud 1 : commandes 0x58C a 0x58F */
static const CAN_Filter_t k_node1_filter =
{
  CAN_FILTER_NODE1_FR1,
  CAN_FILTER_NODE1_FR2
};

/* Pour V1, V2, V3 : identifiant de la reponse */
static const uint16_t k_resp_id[3] = { CAN_ID_RESP_V1, CAN_ID_RESP_V2, CAN_ID_RESP_V3 };

/* Trame lue pendant l'entree en sommeil, a traiter en premier */
static CAN_Frame_t s_held_frame;
static uint8_t     s_held_valid = 0U;
#endif

/*============================================================================*/
/* LED verte PD12 : allumee tant que le noeud est eveille (USE_LEDS)          */
/*============================================================================*/
static void Node1_LedInit(void)
{
#if (USE_LEDS != 0)
  RCC->AHB1ENR |= LED_GPIO_CLK;
  (void)RCC->AHB1ENR;                       /* delai apres activation d'horloge (errata) */
  LED_GPIO->BSRR    = 1UL << (LED_PIN + 16U);                      /* eteinte          */
  LED_GPIO->OTYPER &= ~(1UL << LED_PIN);                           /* push-pull        */
  LED_GPIO->OSPEEDR &= ~(3UL << (2U * LED_PIN));                   /* vitesse basse    */
  LED_GPIO->PUPDR  &= ~(3UL << (2U * LED_PIN));                    /* sans tirage      */
  LED_GPIO->MODER   = (LED_GPIO->MODER & ~(3UL << (2U * LED_PIN)))
                    | (1UL << (2U * LED_PIN));                     /* 01 : sortie      */
#endif
#if (USE_ERROR_LED != 0)
  RCC->AHB1ENR |= LED_GPIO_CLK;
  (void)RCC->AHB1ENR;
  LED_GPIO->BSRR    = 1UL << (LED_ERR_PIN + 16U);                  /* eteinte          */
  LED_GPIO->OTYPER &= ~(1UL << LED_ERR_PIN);
  LED_GPIO->OSPEEDR &= ~(3UL << (2U * LED_ERR_PIN));
  LED_GPIO->PUPDR  &= ~(3UL << (2U * LED_ERR_PIN));
  LED_GPIO->MODER   = (LED_GPIO->MODER & ~(3UL << (2U * LED_ERR_PIN)))
                    | (1UL << (2U * LED_ERR_PIN));
#endif
}

static void Node1_Led(uint8_t on)
{
#if (USE_LEDS != 0)
  LED_GPIO->BSRR = (on != 0U) ? (1UL << LED_PIN) : (1UL << (LED_PIN + 16U));
#else
  (void)on;
#endif
}

#if (NODE1_ADC_TEST == 0)
/*============================================================================*/
/* Diagnostic sans debogueur : LED rouge PD14 (USE_ERROR_LED)                 */
/*============================================================================*/
static void Node1_ErrorLed(uint8_t on)
{
#if (USE_ERROR_LED != 0)
  LED_GPIO->BSRR = (on != 0U) ? (1UL << LED_ERR_PIN) : (1UL << (LED_ERR_PIN + 16U));
#else
  (void)on;
#endif
}

/* Erreur CAN : comptee dans Node1_Diag.can_errors, LED rouge allumee */
static void Node1_CanError(void)
{
  Node1_Diag.can_errors++;
  Node1_ErrorLed(1U);
}
#endif

/*============================================================================*/
/* Mesure                                                                     */
/*============================================================================*/
/* Mesure de la tension 'index' (0 = V1, 1 = V2, 2 = V3) en mV : VDDA par
 * VREFINT, puis moyenne de 8 conversions du canal. Environ 0,35 ms.        */
static uint16_t Node1_Measure(uint32_t index)
{
  uint8_t  from_cal;
  uint16_t vdda = ADC1_MeasureVdda(&from_cal);
  uint16_t raw  = ADC1_ReadAverage(k_adc_channel[index]);
  uint16_t mv   = ADC1_ToMillivolts(raw, vdda);

  Node1_Diag.vdda_mv       = vdda;
  Node1_Diag.vdda_from_cal = from_cal;
  Node1_Diag.v_mv[index]   = mv;
  return mv;
}

#if (NODE1_ADC_TEST == 0)
/*============================================================================*/
/* Traitement des trames                                                      */
/*============================================================================*/
/* Trame suivante : d'abord celle lue pendant l'entree en sommeil, puis la
 * file du pilote CAN. Renvoie 1 si 'frame' a ete rempli.                   */
static uint8_t Node1_NextFrame(CAN_Frame_t *frame)
{
  if (s_held_valid != 0U)
  {
    *frame = s_held_frame;
    s_held_valid = 0U;
    return 1U;
  }
  return CAN1_Receive(frame);
}

/* Traite une trame recue. Renvoie 1 si c'etait une commande valide (le
 * delai d'inactivite est alors relance), 0 si elle a ete ignoree.          */
static uint8_t Node1_HandleFrame(const CAN_Frame_t *frame)
{
  uint8_t  data[2];
  uint32_t index;

  Node1_Diag.last_id = frame->id;           /* STID lu dans CAN_RI0R par l'interruption */

  /* Commande = trame de donnees, DLC 0, identifiant 0x58C, 0x58D ou 0x58E.
   * 0x58F (reserve) passe le filtre mais est ignore, comme toute trame de
   * requete ou de DLC non nul. */
  if ((frame->rtr != 0U) || (frame->dlc != CAN_DLC_CMD) ||
      (frame->id < CAN_ID_CMD_V1) || (frame->id > CAN_ID_CMD_V3))
  {
    Node1_Diag.ignored++;
    return 0U;
  }

  index = (uint32_t)frame->id - CAN_ID_CMD_V1;   /* 0x58C -> V1, 0x58D -> V2, 0x58E -> V3 */
  Node1_Diag.commands++;

  /* Mesure puis reponse 0x6A0 + index, DLC 2, mV (octet 0 = poids fort) */
  CAN_EncodeVoltage(Node1_Measure(index), data);
  if (CAN1_Send(k_resp_id[index], data, CAN_DLC_RESP) >= 0)
  {
    Node1_Diag.responses++;
    Node1_ErrorLed(0U);
  }
  else
  {
    Node1_CanError();                       /* aucune boite d'emission libre */
  }
  return 1U;
}

/*============================================================================*/
/* Sommeil                                                                    */
/*============================================================================*/
#if (USE_SLEEP != 0)
static void Node1_Sleep(void)
{
  const uint32_t tx_empty = CAN_TSR_TME0 | CAN_TSR_TME1 | CAN_TSR_TME2;
  uint32_t start = Tick_Get();
  uint8_t  slept = 0U;

  /* 1. Fin de l'emission en cours (boites d'emission vides). Une reponse
   *    jamais acquittee (noeud central absent) est abandonnee (ABRQ). */
  while ((CAN1->TSR & tx_empty) != tx_empty)
  {
    if (Tick_Elapsed(start) > CAN_TX_DONE_TIMEOUT_MS)
    {
      CAN1_Abort(0U);
      CAN1_Abort(1U);
      CAN1_Abort(2U);
      Node1_CanError();
      break;
    }
  }
  /* Controleur error-passive (TEC ou REC >= 128) ou bus-off : signale */
  if ((CAN1->ESR & (CAN_ESR_EPVF | CAN_ESR_BOFF)) != 0U)
  {
    Node1_CanError();
  }

  /* 2. Controleur CAN en Sleep (SLEEP, attente de SLAK). Avec AWUM = 1,
   *    il se reveille seul sur activite du bus. Si la demande echoue (delai
   *    depasse), les etapes 3 a 6 sont sautees : le noeud reste eveille et
   *    la sortie (etape 7) annule la demande encore en attente. */
  if (CAN1_Sleep() != 0U)
  {
    /* 3. ADC arrete, LED eteinte */
    ADC1_PowerOff();
    Node1_Led(0U);

    /* 4. Horloges coupees pendant le Sleep, sauf CAN1 et son port GPIO
     *    (registres RCC_xxxLPENR : Flash, SRAM, DMA et autres peripheriques
     *    arretes ; elles reviennent seules au reveil) */
    RCC->AHB1LPENR = CAN_GPIO_LPEN;
    RCC->AHB2LPENR = 0U;
    RCC->AHB3LPENR = 0U;
    RCC->APB1LPENR = RCC_APB1LPENR_CAN1LPEN;
    RCC->APB2LPENR = 0U;

    /* 5. SysTick arrete : sinon il reveillerait le processeur chaque ms */
    SysTick_Stop();
    Node1_Diag.state = NODE1_ASLEEP;

    /* 6. Sleep (SLEEPDEEP = 0) jusqu'a l'interruption CAN1_RX0. Les
     *    interruptions sont masquees pendant le test de la file : une
     *    commande deja recue (arrivee entre la fin du delai d'inactivite et
     *    l'entree en Sleep du controleur) empeche le sommeil ; une trame qui
     *    arrive ensuite rend l'interruption en attente et WFI se termine
     *    aussitot. */
    SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;
    __disable_irq();
    if (CAN1_Receive(&s_held_frame) != 0U)
    {
      s_held_valid = 1U;                    /* commande en attente : WFI saute */
    }
    else
    {
      __DSB();
      __WFI();
      /* Precaution : WFI execute interruptions masquees, avec DBG_SLEEP
       * actif en debogage (DbgMCU_CR = 0x7). Un defaut non repertorie par
       * ST a ete observe sur des STM32L4 dans ces conditions ; l'ISB est
       * le contournement (cliffle.com/blog/stm32-wfi-bug). */
      __ISB();
      slept = 1U;
    }
    __enable_irq();                         /* CAN1_RX0_IRQHandler s'execute ici */
  }
  else
  {
    Node1_CanError();                       /* SLAK non obtenu : le noeud reste eveille */
  }

  /* 7. Sortie unique, que le WFI ait ete execute ou non et meme si la
   *    demande de Sleep a echoue, avant tout traitement de commande :
   *    - SysTick relance en premier (les delais maximaux en dependent) ;
   *    - controleur CAN reveille par logiciel : SLEEP = 0 puis attente de
   *      SLAK = 0, delai maximal CAN_INIT_TIMEOUT_MS (CAN1_WakeUp). Sans
   *      cela, une demande de Sleep restee en attente ferait entrer le
   *      controleur en Sleep a la fin de la reception en cours. En cas
   *      d'echec, can_status passe a CAN_ERR_BUS et la boucle principale
   *      reinitialise CAN1 ;
   *    - ADC en marche, LED allumee. */
  SysTick_Init();
  if (CAN1_WakeUp() == 0U)
  {
    Node1_Diag.can_status = CAN_ERR_BUS;
    Node1_CanError();
  }
  ADC1_PowerOn();
  Node1_Led(1U);
  Node1_Diag.state = NODE1_AWAKE;
  if (slept != 0U)
  {
    Node1_Diag.wakeups++;
  }
}
#endif

/*============================================================================*/
/* Autotest CAN (option CAN_SELFTEST)                                         */
/*============================================================================*/
#if (CAN_SELFTEST != 0)
/* En silent loopback, CAN1 recoit ses propres trames (si elles passent le
 * filtre) et CANTX reste recessif : le bus reel n'est pas perturbe.
 * Renvoie un code CAN_SELFTEST_xxx (node1.h).                              */
static uint8_t Node1_CanSelfTest(void)
{
  static const uint8_t k_test_data[2] = { 0x0CU, 0xE4U };   /* 3300 mV */
  CAN_Frame_t frame;
  uint32_t    start;
  int32_t     mailbox;
  uint8_t     result = CAN_SELFTEST_NO_RX;

  if (CAN1_Init(&k_node1_filter, CAN_MODE_SILENT_LOOPBACK) != CAN_OK)
  {
    return CAN_SELFTEST_ERROR;
  }
  CAN1_FlushRx();

  /* 1. Commande 0x58C (DLC 0) : acceptee par le filtre, elle doit arriver
   *    dans le FIFO0, par CAN1_RX0_IRQHandler */
  mailbox = CAN1_Send(CAN_ID_CMD_V1, NULL, CAN_DLC_CMD);
  if (mailbox < 0)
  {
    return CAN_SELFTEST_ERROR;
  }
  start = Tick_Get();
  while ((result == CAN_SELFTEST_NO_RX) && (Tick_Elapsed(start) < CAN_SELFTEST_TIMEOUT_MS))
  {
    if (CAN1_Receive(&frame) != 0U)
    {
      if ((frame.id == CAN_ID_CMD_V1) && (frame.rtr == 0U) && (frame.dlc == CAN_DLC_CMD))
      {
        result = CAN_SELFTEST_OK;
      }
      else
      {
        break;                              /* trame inattendue */
      }
    }
  }
  if (result != CAN_SELFTEST_OK)
  {
    if (CAN1_TxState((uint8_t)mailbox) == CAN_TX_PENDING)
    {
      CAN1_Abort((uint8_t)mailbox);
    }
    return CAN_SELFTEST_NO_RX;
  }

  /* 2. Reponse 0x6A0 (DLC 2) : emise (en loopback, l'absence
   *    d'acquittement est ignoree) mais rejetee par le filtre */
  mailbox = CAN1_Send(CAN_ID_RESP_V1, k_test_data, CAN_DLC_RESP);
  if (mailbox < 0)
  {
    return CAN_SELFTEST_ERROR;
  }
  start = Tick_Get();
  while (Tick_Elapsed(start) < CAN_SELFTEST_TIMEOUT_MS)
  {
    if (CAN1_Receive(&frame) != 0U)
    {
      return CAN_SELFTEST_FILTER;           /* trame acceptee a tort */
    }
  }
  if (CAN1_TxState((uint8_t)mailbox) != CAN_TX_OK)
  {
    CAN1_Abort((uint8_t)mailbox);
    return CAN_SELFTEST_ERROR;              /* 0x6A0 non emise : test non concluant */
  }
  return CAN_SELFTEST_OK;
}
#endif

#endif /* NODE1_ADC_TEST == 0 */

/*============================================================================*/
/* Test de l'ADC seul (option NODE1_ADC_TEST)                                 */
/*============================================================================*/
#if (NODE1_ADC_TEST != 0)
/* Mesure en continu de V1, V2, V3 et VDDA dans Node1_Diag, sans CAN ni
 * sommeil ; la LED clignote a chaque mesure.                               */
static __NO_RETURN void Node1_AdcTest(void)
{
  uint32_t i;
  uint8_t  led = 0U;

  for (;;)
  {
    for (i = 0U; i < 3U; i++)
    {
      (void)Node1_Measure(i);
    }
    led ^= 1U;
    Node1_Led(led);
    Delay_ms(NODE1_ADC_TEST_PERIOD_MS);
  }
}
#endif

/*============================================================================*/
/* Programme principal du noeud 1                                             */
/*============================================================================*/
void Node1_Run(void)
{
  Node1_Diag.state = NODE1_AWAKE;
  Node1_LedInit();
  Node1_Led(1U);
  ADC1_Init();
  ADC1_PowerOn();

#if (NODE1_ADC_TEST != 0)
  Node1_AdcTest();                          /* ne revient pas */
#else
  {
    CAN_Frame_t frame;
    uint32_t    last_init;
#if (USE_SLEEP != 0)
    uint32_t    last_cmd;
#endif

    /* Autotest eventuel, puis CAN1 dans le mode configure (filtre du noeud 1) */
#if (CAN_SELFTEST != 0)
    Node1_Diag.can_selftest = Node1_CanSelfTest();
#else
    Node1_Diag.can_selftest = CAN_SELFTEST_NOT_RUN;
#endif
    Node1_Diag.can_status = CAN1_Init(&k_node1_filter, CAN_OPERATING_MODE);
    if (Node1_Diag.can_status != CAN_OK)
    {
      Node1_CanError();
    }
    last_init = Tick_Get();

#if (USE_SLEEP != 0)
    /* Le delai d'inactivite court des le demarrage */
    last_cmd = Tick_Get();
#endif

    for (;;)
    {
      /* CAN1 non operationnel (transceiver absent...) : nouvel essai */
      if (Node1_Diag.can_status != CAN_OK)
      {
        if (Tick_Elapsed(last_init) >= CAN_INIT_RETRY_MS)
        {
          Node1_Diag.can_status = CAN1_Init(&k_node1_filter, CAN_OPERATING_MODE);
          if (Node1_Diag.can_status != CAN_OK)
          {
            Node1_CanError();
          }
          last_init = Tick_Get();
        }
        continue;
      }

      if (Node1_NextFrame(&frame) != 0U)
      {
#if (USE_SLEEP != 0)
        if (Node1_HandleFrame(&frame) != 0U)
        {
          last_cmd = Tick_Get();            /* delai relance a chaque commande */
        }
#else
        (void)Node1_HandleFrame(&frame);
#endif
      }
#if (USE_SLEEP != 0)
      else if (Tick_Elapsed(last_cmd) >= CAN_NODE_IDLE_MS)
      {
        Node1_Sleep();                      /* retour au reveil */
        /* Delai d'inactivite relance a chaque reveil : le noeud reste
         * eveille au moins CAN_NODE_IDLE_MS, meme si la trame qui l'a
         * reveille est perdue pour lui (AWUM) ou ne lui est pas destinee.
         * La commande arrive alors par la retransmission automatique ou
         * par la tentative suivante du noeud central. */
        last_cmd = Tick_Get();
      }
#endif
      else
      {
        /* rien a faire : nouvelle scrutation */
      }
    }
  }
#endif
}
