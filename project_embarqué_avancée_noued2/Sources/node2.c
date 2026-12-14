/**
  ******************************************************************************
  * @file    node2.c
  * @brief   Noeud 2 : temperature du DS1621 a la demande du noeud central.
  *
  *          Demarrage : DS1621 configure en conversion continue (1SHOT = 0,
  *          ecrit en EEPROM seulement si besoin), Start Convert, attente de
  *          la premiere conversion (1 s au plus), puis seulement CAN1 : le
  *          noeud ne recoit jamais de commande avant d'avoir une mesure.
  *          Boucle principale : une commande 0x590 declenche la lecture du
  *          DS1621 et la reponse 0x6A3 (les 2 octets recopies tels quels).
  *          Si le DS1621 ne repond pas ou si la valeur est incoherente, pas
  *          de reponse (le noeud central marquera Temp invalide), erreur
  *          comptee, et nouvelle initialisation a la commande suivante.
  *          Sans commande pendant CAN_NODE_IDLE_MS, le noeud s'endort comme
  *          le noeud 1 ; le DS1621 continue ses conversions.
  *          Le filtre accepte aussi les commandes du noeud 1 (0x580 a
  *          0x59F) : la premiere commande du cycle (0x58C), que personne
  *          n'acquitte tant que les deux noeuds dorment, est retransmise
  *          par le noeud central et reveille ce noeud par l'interruption de
  *          reception CAN1_RX0, comme le noeud 1. Toute trame recue relance
  *          le delai d'inactivite : le noeud est eveille quand la commande
  *          0x590 arrive, comme en mode test.
  ******************************************************************************
  */

#include <stddef.h>
#include "node2.h"
#include "can_protocol.h"
#include "systick.h"
#include "can.h"
#include "i2c.h"
#include "ds1621.h"

volatile Node2_Diag_t Node2_Diag;

/* Instant du Start Convert (attente de la premiere conversion) */
static uint32_t s_conv_start = 0U;

#if (NODE2_TEMP_TEST == 0)
/* Filtre du noeud 2 : 0x580 a 0x59F (commande 0x590, et commandes du
 * noeud 1 qui servent seulement a reveiller ce noeud au debut du cycle) */
static const CAN_Filter_t k_node2_filter =
{
  CAN_FILTER_NODE2_FR1,
  CAN_FILTER_NODE2_FR2
};

/* Trame lue pendant l'entree en sommeil, a traiter en premier */
static CAN_Frame_t s_held_frame;
static uint8_t     s_held_valid = 0U;
#endif

/*============================================================================*/
/* LED verte PD12 : allumee tant que le noeud est eveille (USE_LEDS)          */
/*============================================================================*/
static void Node2_LedInit(void)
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

static void Node2_Led(uint8_t on)
{
#if (USE_LEDS != 0)
  LED_GPIO->BSRR = (on != 0U) ? (1UL << LED_PIN) : (1UL << (LED_PIN + 16U));
#else
  (void)on;
#endif
}

/*============================================================================*/
/* Diagnostic sans debogueur : LED rouge PD14 (USE_ERROR_LED)                 */
/*============================================================================*/
static void Node2_ErrorLed(uint8_t on)
{
#if (USE_ERROR_LED != 0)
  LED_GPIO->BSRR = (on != 0U) ? (1UL << LED_ERR_PIN) : (1UL << (LED_ERR_PIN + 16U));
#else
  (void)on;
#endif
}

#if (NODE2_TEMP_TEST == 0)
/* Erreur CAN : comptee dans Node2_Diag.can_errors, LED rouge allumee */
static void Node2_CanError(void)
{
  Node2_Diag.can_errors++;
  Node2_ErrorLed(1U);
}
#endif

/*============================================================================*/
/* DS1621                                                                     */
/*============================================================================*/
/* (Re)initialisation, sans attente de la conversion :
 * 1. deblocage du bus et I2C1 (I2C1_Init) ;
 * 2. registre de configuration : si 1SHOT = 1, ecriture de 1SHOT = 0 en
 *    gardant les autres bits, puis attente de NVB = 0. Ce registre est en
 *    EEPROM : il n'est ecrit que s'il le faut ;
 * 3. Start Convert (EEh) : conversions continues.
 * Renvoie 1 si le DS1621 a repondu (etat STARTING), 0 sinon (etat ABSENT). */
static uint8_t Node2_SensorStart(void)
{
  uint8_t  cfg;
  uint32_t start;

  Node2_Diag.ds_state = DS1621_STATE_ABSENT;
  I2C1_Init();

  if (DS1621_ReadConfig(&cfg) != I2C_OK)
  {
    Node2_Diag.i2c_errors++;
    return 0U;
  }
  Node2_Diag.ds_config = cfg;

  if ((cfg & DS1621_CFG_1SHOT) != 0U)
  {
    if (DS1621_WriteConfig((uint8_t)(cfg & ~DS1621_CFG_1SHOT)) != I2C_OK)
    {
      Node2_Diag.i2c_errors++;
      return 0U;
    }
    /* Ecriture EEPROM : NVB = 1 pendant au plus DS1621_NVB_TIMEOUT_MS */
    start = Tick_Get();
    do
    {
      Delay_ms(1U);
      if (DS1621_ReadConfig(&cfg) != I2C_OK)
      {
        Node2_Diag.i2c_errors++;
        return 0U;
      }
    } while (((cfg & DS1621_CFG_NVB) != 0U) && (Tick_Elapsed(start) < DS1621_NVB_TIMEOUT_MS));
    Node2_Diag.ds_config = cfg;

    if ((cfg & (DS1621_CFG_NVB | DS1621_CFG_1SHOT)) != 0U)
    {
      Node2_Diag.i2c_errors++;              /* ecriture non terminee ou non prise en compte */
      return 0U;
    }
  }

  if (DS1621_StartConvert() != I2C_OK)
  {
    Node2_Diag.i2c_errors++;
    return 0U;
  }
  Node2_Diag.ds_state = DS1621_STATE_STARTING;
  s_conv_start = Tick_Get();
  return 1U;
}

/* Fin de la premiere conversion : etat OK apres DS1621_CONV_TIME_MS
 * (duree maximale tTC). Le temps est compte en etat eveille : le noeud ne
 * s'endort pas tant que le DS1621 est dans l'etat STARTING.                */
static void Node2_SensorUpdate(void)
{
  if ((Node2_Diag.ds_state == DS1621_STATE_STARTING) &&
      (Tick_Elapsed(s_conv_start) >= DS1621_CONV_TIME_MS))
  {
    Node2_Diag.ds_state = DS1621_STATE_OK;
  }
}

/* Demarrage : initialisation puis attente bloquante de la premiere
 * conversion. La presence du DS1621 est verifiee toutes les DS1621_POLL_MS :
 * s'il ne repond plus, l'attente s'arrete (etat ABSENT).                    */
static void Node2_SensorStartAndWait(void)
{
  uint8_t cfg;

  if (Node2_SensorStart() == 0U)
  {
    return;                                 /* DS1621 absent : pas d'attente */
  }
  while (Node2_Diag.ds_state == DS1621_STATE_STARTING)
  {
    Delay_ms(DS1621_POLL_MS);
    if (DS1621_ReadConfig(&cfg) != I2C_OK)
    {
      Node2_Diag.i2c_errors++;
      Node2_Diag.ds_state = DS1621_STATE_ABSENT;
      return;
    }
    Node2_Diag.ds_config = cfg;
    Node2_SensorUpdate();
  }
}

/* Lecture de la temperature (DS1621 dans l'etat OK). Renvoie 1 et les
 * 2 octets si la valeur est coherente ; sinon erreur comptee, etat ABSENT
 * (reinitialisation a la commande suivante) et 0.                          */
static uint8_t Node2_SensorRead(uint8_t raw[2])
{
  if (DS1621_ReadTemperature(raw) != I2C_OK)
  {
    Node2_Diag.i2c_errors++;
    Node2_Diag.ds_state = DS1621_STATE_ABSENT;
    return 0U;
  }
  Node2_Diag.raw[0] = raw[0];
  Node2_Diag.raw[1] = raw[1];

  if (DS1621_IsPlausible(raw) == 0U)
  {
    Node2_Diag.bad_values++;
    Node2_Diag.ds_state = DS1621_STATE_ABSENT;
    return 0U;
  }
  Node2_Diag.temp_half_deg = DS1621_ToHalfDegrees(raw);
  return 1U;
}

#if (NODE2_TEMP_TEST == 0)
/*============================================================================*/
/* Traitement des trames                                                      */
/*============================================================================*/
/* Trame suivante : d'abord celle lue pendant l'entree en sommeil, puis la
 * file du pilote CAN. Renvoie 1 si 'frame' a ete rempli.                   */
static uint8_t Node2_NextFrame(CAN_Frame_t *frame)
{
  if (s_held_valid != 0U)
  {
    *frame = s_held_frame;
    s_held_valid = 0U;
    return 1U;
  }
  return CAN1_Receive(frame);
}

/* Traite une trame recue. Renvoie 1 si c'etait une commande 0x590, 0 si
 * elle a ete ignoree.                                                      */
static uint8_t Node2_HandleFrame(const CAN_Frame_t *frame)
{
  uint8_t raw[2];

  Node2_Diag.last_id = frame->id;           /* STID lu dans CAN_RI0R par l'interruption */

  /* Commande = trame de donnees 0x590 de DLC 0 ; trame de requete, DLC non
   * nul ou autre identifiant (commandes 0x58C a 0x58E du noeud 1, acceptees
   * par le filtre pour reveiller ce noeud) : ignoree */
  if ((frame->rtr != 0U) || (frame->dlc != CAN_DLC_CMD) || (frame->id != CAN_ID_CMD_TEMP))
  {
    Node2_Diag.ignored++;
    return 0U;
  }
  Node2_Diag.commands++;

  if (Node2_Diag.ds_state == DS1621_STATE_ABSENT)
  {
    Node2_ErrorLed(1U);
    /* Erreur precedente : nouvelle initialisation (deblocage du bus,
     * configuration, Start Convert), sans reponse : la premiere conversion
     * n'est pas terminee */
    (void)Node2_SensorStart();
    return 1U;
  }
  if (Node2_Diag.ds_state == DS1621_STATE_STARTING)
  {
    return 1U;                              /* premiere conversion en cours : pas de reponse */
  }

  /* Lecture et reponse 0x6A3, DLC 2 : octets du DS1621 recopies tels quels */
  if (Node2_SensorRead(raw) != 0U)
  {
    if (CAN1_Send(CAN_ID_RESP_TEMP, raw, CAN_DLC_RESP) >= 0)
    {
      Node2_Diag.responses++;
      Node2_ErrorLed(0U);
    }
    else
    {
      Node2_CanError();                     /* aucune boite d'emission libre */
    }
  }
  else
  {
    Node2_ErrorLed(1U);                     /* DS1621 : pas de reponse ce cycle */
  }
  return 1U;
}

/*============================================================================*/
/* Sommeil (routine du noeud 1, sans l'ADC)                                   */
/*============================================================================*/
#if (USE_SLEEP != 0)
static void Node2_Sleep(void)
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
      Node2_CanError();
      break;
    }
  }
  /* Controleur error-passive (TEC ou REC >= 128) ou bus-off : signale */
  if ((CAN1->ESR & (CAN_ESR_EPVF | CAN_ESR_BOFF)) != 0U)
  {
    Node2_CanError();
  }

  /* 2. Controleur CAN en Sleep (SLEEP, attente de SLAK). Avec AWUM = 1,
   *    il se reveille seul sur activite du bus. Si la demande echoue (delai
   *    depasse), les etapes 3 a 6 sont sautees : le noeud reste eveille et
   *    la sortie (etape 7) annule la demande encore en attente. */
  if (CAN1_Sleep() != 0U)
  {
    /* 3. LED eteinte. Le DS1621 continue ses conversions ; le bus I2C
     *    reste au repos grace aux pull-ups externes. */
    Node2_Led(0U);

    /* 4. Horloges coupees pendant le Sleep, sauf CAN1 et son port GPIO
     *    (registres RCC_xxxLPENR : Flash, SRAM, I2C1, GPIOB et autres
     *    peripheriques arretes ; elles reviennent seules au reveil) */
    RCC->AHB1LPENR = CAN_GPIO_LPEN;
    RCC->AHB2LPENR = 0U;
    RCC->AHB3LPENR = 0U;
    RCC->APB1LPENR = RCC_APB1LPENR_CAN1LPEN;
    RCC->APB2LPENR = 0U;

    /* 5. SysTick arrete : sinon il reveillerait le processeur chaque ms */
    SysTick_Stop();
    Node2_Diag.state = NODE2_ASLEEP;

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
    Node2_CanError();                       /* SLAK non obtenu : le noeud reste eveille */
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
   *    - I2C1 reconfigure (deblocage du bus, reset logiciel, 100 kHz) :
   *      ses horloges et celle de GPIOB ont ete coupees pendant le Sleep ;
   *      environ 0,1 ms, sans effet sur la configuration du DS1621 ;
   *    - LED allumee. */
  SysTick_Init();
  if (CAN1_WakeUp() == 0U)
  {
    Node2_Diag.can_status = CAN_ERR_BUS;
    Node2_CanError();
  }
  I2C1_Init();
  Node2_Led(1U);
  Node2_Diag.state = NODE2_AWAKE;
  if (slept != 0U)
  {
    Node2_Diag.wakeups++;
  }
}
#endif

/*============================================================================*/
/* Autotest CAN (option CAN_SELFTEST)                                         */
/*============================================================================*/
#if (CAN_SELFTEST != 0)
/* En silent loopback, CAN1 recoit ses propres trames (si elles passent le
 * filtre) et CANTX reste recessif : le bus reel n'est pas perturbe.
 * Renvoie un code CAN_SELFTEST_xxx (node2.h).                              */
static uint8_t Node2_CanSelfTest(void)
{
  static const uint8_t k_test_data[2] = { 0x19U, 0x80U };   /* +25,5 C */
  CAN_Frame_t frame;
  uint32_t    start;
  int32_t     mailbox;
  uint8_t     result = CAN_SELFTEST_NO_RX;

  if (CAN1_Init(&k_node2_filter, CAN_MODE_SILENT_LOOPBACK) != CAN_OK)
  {
    return CAN_SELFTEST_ERROR;
  }
  CAN1_FlushRx();

  /* 1. Commande 0x590 (DLC 0) : acceptee par le filtre, elle doit arriver
   *    dans le FIFO0, par CAN1_RX0_IRQHandler */
  mailbox = CAN1_Send(CAN_ID_CMD_TEMP, NULL, CAN_DLC_CMD);
  if (mailbox < 0)
  {
    return CAN_SELFTEST_ERROR;
  }
  start = Tick_Get();
  while ((result == CAN_SELFTEST_NO_RX) && (Tick_Elapsed(start) < CAN_SELFTEST_TIMEOUT_MS))
  {
    if (CAN1_Receive(&frame) != 0U)
    {
      if ((frame.id == CAN_ID_CMD_TEMP) && (frame.rtr == 0U) && (frame.dlc == CAN_DLC_CMD))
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

#endif /* NODE2_TEMP_TEST == 0 */

/*============================================================================*/
/* Test du DS1621 seul (option NODE2_TEMP_TEST)                               */
/*============================================================================*/
#if (NODE2_TEMP_TEST != 0)
/* Lecture de la temperature toutes les NODE2_TEMP_TEST_PERIOD_MS dans
 * Node2_Diag, sans CAN ni sommeil ; la LED clignote a chaque lecture. En
 * cas d'erreur, nouvelle initialisation au tour suivant et LED rouge
 * allumee (USE_ERROR_LED).                   */
static __NO_RETURN void Node2_TempTest(void)
{
  uint8_t raw[2];
  uint8_t led = 0U;

  for (;;)
  {
    if (Node2_Diag.ds_state == DS1621_STATE_ABSENT)
    {
      Node2_SensorStartAndWait();
    }
    if (Node2_Diag.ds_state == DS1621_STATE_OK)
    {
      Node2_ErrorLed((Node2_SensorRead(raw) != 0U) ? 0U : 1U);
    }
    else
    {
      Node2_ErrorLed(1U);                   /* DS1621 absent */
    }
    led ^= 1U;
    Node2_Led(led);
    Delay_ms(NODE2_TEMP_TEST_PERIOD_MS);
  }
}
#endif

/*============================================================================*/
/* Programme principal du noeud 2                                             */
/*============================================================================*/
void Node2_Run(void)
{
  Node2_Diag.state = NODE2_AWAKE;
  Node2_LedInit();
  Node2_Led(1U);

  /* DS1621 avant le CAN : premiere mesure disponible avant toute commande */
  Node2_SensorStartAndWait();

#if (NODE2_TEMP_TEST != 0)
  Node2_TempTest();                         /* ne revient pas */
#else
  {
    CAN_Frame_t frame;
    uint32_t    last_init;
#if (USE_SLEEP != 0)
    uint32_t    last_cmd;
#endif

    /* Autotest eventuel, puis CAN1 dans le mode configure (filtre du noeud 2) */
#if (CAN_SELFTEST != 0)
    Node2_Diag.can_selftest = Node2_CanSelfTest();
#else
    Node2_Diag.can_selftest = CAN_SELFTEST_NOT_RUN;
#endif
    Node2_Diag.can_status = CAN1_Init(&k_node2_filter, CAN_OPERATING_MODE);
    if (Node2_Diag.can_status != CAN_OK)
    {
      Node2_CanError();
    }
    last_init = Tick_Get();

#if (USE_SLEEP != 0)
    /* Le delai d'inactivite court des le demarrage */
    last_cmd = Tick_Get();
#endif

    for (;;)
    {
      /* CAN1 non operationnel (transceiver absent...) : nouvel essai */
      if (Node2_Diag.can_status != CAN_OK)
      {
        if (Tick_Elapsed(last_init) >= CAN_INIT_RETRY_MS)
        {
          Node2_Diag.can_status = CAN1_Init(&k_node2_filter, CAN_OPERATING_MODE);
          if (Node2_Diag.can_status != CAN_OK)
          {
            Node2_CanError();
          }
          last_init = Tick_Get();
        }
        continue;
      }

      /* Fin de la premiere conversion apres une reinitialisation */
      Node2_SensorUpdate();

      if (Node2_NextFrame(&frame) != 0U)
      {
#if (USE_SLEEP != 0)
        /* Delai relance a chaque trame recue, commande 0x590 ou commande
         * du noeud 1 : le noeud reste eveille pendant tout le cycle du
         * noeud central (V1, V2, V3 puis Temp) */
        (void)Node2_HandleFrame(&frame);
        last_cmd = Tick_Get();
#else
        (void)Node2_HandleFrame(&frame);
#endif
      }
#if (USE_SLEEP != 0)
      /* Pas de sommeil pendant une premiere conversion : sa duree est
       * comptee par le SysTick, arrete pendant le sommeil */
      else if ((Tick_Elapsed(last_cmd) >= CAN_NODE_IDLE_MS) &&
               (Node2_Diag.ds_state != DS1621_STATE_STARTING))
      {
        Node2_Sleep();                      /* retour au reveil */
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
