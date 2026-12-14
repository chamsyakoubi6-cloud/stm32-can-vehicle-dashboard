/**
  ******************************************************************************
  * @file    can.c
  * @brief   Pilote CAN1 (bxCAN) par registres, reutilisable sur les 3 noeuds.
  *          Sequences reprises du cours et de la Standard Peripheral Library
  *          (stm32f4xx_can.c), sans appeler ses fonctions.
  ******************************************************************************
  */

#include "can.h"
#include "gpio.h"
#include "systick.h"

/* File logicielle des trames recues, remplie par CAN1_RX0_IRQHandler */
static CAN_Frame_t       s_rx_queue[CAN_RX_QUEUE_SIZE];
static volatile uint8_t  s_rx_head = 0U;    /* prochaine case ecrite (interruption) */
static volatile uint8_t  s_rx_tail = 0U;    /* prochaine case lue (programme)       */
static volatile uint32_t s_rx_lost = 0U;    /* trames perdues                       */

/* Attente de (CAN1->MSR & mask) == expected pendant au plus timeout_ms.
 * Renvoie 1 si l'etat est atteint, 0 sinon.                                */
static uint8_t CAN1_WaitMsr(uint32_t mask, uint32_t expected, uint32_t timeout_ms)
{
  uint32_t start = Tick_Get();

  while ((CAN1->MSR & mask) != expected)
  {
    if (Tick_Elapsed(start) > timeout_ms)
    {
      return 0U;
    }
  }
  return 1U;
}

int CAN1_Init(const CAN_Filter_t *filter, uint32_t mode)
{
  uint32_t bank_bit = 1UL << CAN_FILTER_BANK;

  /* 1. Horloges du port D (AHB1) et de CAN1 (APB1) */
  RCC->AHB1ENR |= CAN_GPIO_CLK;
  RCC->APB1ENR |= RCC_APB1ENR_CAN1EN;
  (void)RCC->APB1ENR;                       /* delai apres activation d'horloge (errata) */

  /* 2. PD0 = CAN1_RX et PD1 = CAN1_TX en AF9.
   *    Le MCP2551, alimente en 5 V, sort environ 5 V sur RXD. Sur une broche
   *    FT, les tirages internes doivent etre desactives au-dela de
   *    VDD + 0,3 V (datasheet, "I/O static characteristics") : PD0 est donc
   *    sans tirage, sauf CAN_RX_PULLUP = 1, reserve aux essais sans
   *    transceiver (niveau recessif sur PD0).
   *    PD1 n'a jamais de tirage interne : push-pull, ou open-drain avec
   *    pull-up externe vers le 5 V (CAN_TX_OPEN_DRAIN). */
  GPIO_ConfigAF(CAN_GPIO, CAN_PIN_RX, CAN_AF, GPIO_PUSH_PULL,
                (CAN_RX_PULLUP != 0) ? GPIO_PULL_UP : GPIO_NO_PULL);
  GPIO_ConfigAF(CAN_GPIO, CAN_PIN_TX, CAN_AF,
                (CAN_TX_OPEN_DRAIN != 0) ? GPIO_OPEN_DRAIN : GPIO_PUSH_PULL, GPIO_NO_PULL);

  /* 3. Sortie du mode Sleep (actif apres un reset) et demande du mode
   *    initialisation, acquitte par INAK = 1 */
  CAN1->MCR &= ~CAN_MCR_SLEEP;
  CAN1->MCR |= CAN_MCR_INRQ;
  if (CAN1_WaitMsr(CAN_MSR_INAK | CAN_MSR_SLAK, CAN_MSR_INAK, CAN_INIT_TIMEOUT_MS) == 0U)
  {
    return CAN_ERR_INIT;
  }

  /* 4. Options, identiques sur les 3 cartes :
   *    ABOM = 1 : sortie automatique de l'etat bus-off
   *    AWUM = 1 : sortie automatique du mode Sleep sur activite du bus
   *    NART = 0 : retransmission automatique jusqu'a l'acquittement
   *    TTCM = 0 : pas de mode a declenchement temporel
   *    RFLM = 0 : FIFO non verrouille (une trame recue FIFO plein ecrase
   *               la plus ancienne)
   *    TXFP = 0 : ordre d'emission fixe par la priorite de l'identifiant */
  CAN1->MCR |= CAN_MCR_ABOM | CAN_MCR_AWUM;
  CAN1->MCR &= ~(CAN_MCR_NART | CAN_MCR_TTCM | CAN_MCR_RFLM | CAN_MCR_TXFP);

  /* 5. Bit timing 500 kbit/s (registre modifiable en mode init uniquement)
   *    BTR = SJW(3) << 24 | TS2(3) << 20 | TS1(10) << 16 | BRP(1) = 0x033A0001
   *    + bits SILM / LBKM selon le mode demande */
  CAN1->BTR = mode
            | ((CAN_SJW_TQ - 1UL) << 24)
            | ((CAN_BS2_TQ - 1UL) << 20)
            | ((CAN_BS1_TQ - 1UL) << 16)
            | (CAN_PRESCALER - 1UL);

  /* 6. Filtre : mode masque/ID, echelle 32 bits, vers le FIFO0.
   *    Les registres de filtres, communs a CAN1 et CAN2, sont dans CAN1. */
  CAN1->FMR   |= CAN_FMR_FINIT;             /* filtres en mode initialisation */
  CAN1->FA1R  &= ~bank_bit;                 /* banc desactive pendant sa configuration */
  CAN1->FS1R  |= bank_bit;                  /* echelle 32 bits                */
  CAN1->FM1R  &= ~bank_bit;                 /* mode masque/ID                 */
  CAN1->FFA1R &= ~bank_bit;                 /* trames acceptees -> FIFO0      */
  CAN1->sFilterRegister[CAN_FILTER_BANK].FR1 = filter->fr1;     /* identifiant */
  CAN1->sFilterRegister[CAN_FILTER_BANK].FR2 = filter->fr2;     /* masque      */
  CAN1->FA1R  |= bank_bit;                  /* banc active                    */
  CAN1->FMR   &= ~CAN_FMR_FINIT;            /* fin d'initialisation des filtres */

  /* 7. Reception par interruption : message en attente dans le FIFO0 */
  s_rx_head = 0U;
  s_rx_tail = 0U;
  CAN1->IER |= CAN_IER_FMPIE0;
  NVIC_SetPriority(CAN1_RX0_IRQn, PRIO_CAN1_RX0);
  NVIC_EnableIRQ(CAN1_RX0_IRQn);

  /* 8. Sortie du mode initialisation : le controleur attend 11 bits
   *    recessifs consecutifs sur CAN_RX, puis acquitte par INAK = 0 */
  CAN1->MCR &= ~CAN_MCR_INRQ;
  if (CAN1_WaitMsr(CAN_MSR_INAK, 0U, CAN_INIT_TIMEOUT_MS) == 0U)
  {
    return CAN_ERR_BUS;
  }
  return CAN_OK;
}

int32_t CAN1_Send(uint16_t id, const uint8_t *data, uint8_t dlc)
{
  uint8_t  buf[8] = { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
  uint32_t tsr = CAN1->TSR;
  uint32_t mb;
  uint32_t i;

  /* 1. Boite d'emission libre : TMEx = 1 */
  if ((tsr & CAN_TSR_TME0) != 0U)
  {
    mb = 0U;
  }
  else if ((tsr & CAN_TSR_TME1) != 0U)
  {
    mb = 1U;
  }
  else if ((tsr & CAN_TSR_TME2) != 0U)
  {
    mb = 2U;
  }
  else
  {
    return -1;
  }

  if (dlc > 8U)
  {
    dlc = 8U;
  }
  for (i = 0U; i < dlc; i++)
  {
    buf[i] = data[i];
  }

  /* 2. Identifiant standard dans STID (bits 31..21) ; IDE = 0 (standard),
   *    RTR = 0 (trame de donnees), TXRQ = 0 pendant le remplissage */
  CAN1->sTxMailBox[mb].TIR  = ((uint32_t)id & 0x7FFUL) << 21;
  /* 3. Longueur (DLC, bits 3..0) */
  CAN1->sTxMailBox[mb].TDTR = dlc;
  /* 4. Donnees : octet 0 dans les bits 7..0 de TDLR, octet 4 dans TDHR */
  CAN1->sTxMailBox[mb].TDLR = ((uint32_t)buf[3] << 24) | ((uint32_t)buf[2] << 16)
                            | ((uint32_t)buf[1] << 8)  |  (uint32_t)buf[0];
  CAN1->sTxMailBox[mb].TDHR = ((uint32_t)buf[7] << 24) | ((uint32_t)buf[6] << 16)
                            | ((uint32_t)buf[5] << 8)  |  (uint32_t)buf[4];
  /* 5. Demande d'emission (remet aussi a 0 RQCPx et TXOKx de la boite) */
  CAN1->sTxMailBox[mb].TIR |= CAN_TI0R_TXRQ;

  return (int32_t)mb;
}

CAN_TxState_t CAN1_TxState(uint8_t mailbox)
{
  /* Dans CAN_TSR, chaque boite a son octet : RQCPx = bit 0, TXOKx = bit 1 */
  uint32_t status = CAN1->TSR >> (8U * mailbox);

  if ((status & CAN_TSR_RQCP0) == 0U)
  {
    return CAN_TX_PENDING;                  /* requete pas encore terminee */
  }
  return ((status & CAN_TSR_TXOK0) != 0U) ? CAN_TX_OK : CAN_TX_FAILED;
}

void CAN1_Abort(uint8_t mailbox)
{
  uint32_t start = Tick_Get();

  /* ABRQx : ecriture directe ('=' et non '|=') pour ne pas effacer les
   * drapeaux rc_w1 (RQCP, TXOK...) des autres boites */
  CAN1->TSR = CAN_TSR_ABRQ0 << (8U * mailbox);

  /* La boite redevient libre (TMEx = 1) des que l'abandon est effectif */
  while (((CAN1->TSR & (CAN_TSR_TME0 << mailbox)) == 0U) &&
         (Tick_Elapsed(start) < CAN_INIT_TIMEOUT_MS))
  {
  }
}

uint8_t CAN1_Receive(CAN_Frame_t *frame)
{
  if (s_rx_tail == s_rx_head)
  {
    return 0U;                              /* file vide */
  }
  __DMB();                                  /* lecture de la case apres celle de l'index */
  *frame = s_rx_queue[s_rx_tail];
  __DMB();
  s_rx_tail = (uint8_t)((s_rx_tail + 1U) % CAN_RX_QUEUE_SIZE);
  return 1U;
}

void CAN1_FlushRx(void)
{
  s_rx_tail = s_rx_head;
}

uint32_t CAN1_LostFrames(void)
{
  return s_rx_lost;
}

uint8_t CAN1_Sleep(void)
{
  /* Demande du mode Sleep : SLEEP = 1, INRQ = 0 ; acquittement SLAK = 1 */
  CAN1->MCR = (CAN1->MCR & ~CAN_MCR_INRQ) | CAN_MCR_SLEEP;
  return CAN1_WaitMsr(CAN_MSR_SLAK | CAN_MSR_INAK, CAN_MSR_SLAK, CAN_INIT_TIMEOUT_MS);
}

uint8_t CAN1_WakeUp(void)
{
  /* Sortie logicielle du mode Sleep : SLEEP = 0 ; SLAK repasse a 0 apres
   * synchronisation sur le bus (11 bits recessifs) */
  CAN1->MCR &= ~CAN_MCR_SLEEP;
  return CAN1_WaitMsr(CAN_MSR_SLAK, 0U, CAN_INIT_TIMEOUT_MS);
}

/* Handler du fichier startup_stm32f407xx.s : au moins un message dans le
 * FIFO0 (FMP0 != 0). Toutes les trames presentes sont copiees dans la file. */
void CAN1_RX0_IRQHandler(void)
{
  uint32_t guard;

  while ((CAN1->RF0R & CAN_RF0R_FMP0) != 0U)
  {
    uint32_t rir  = CAN1->sFIFOMailBox[0].RIR;
    uint32_t rdtr = CAN1->sFIFOMailBox[0].RDTR;
    uint32_t rdlr = CAN1->sFIFOMailBox[0].RDLR;
    uint32_t rdhr = CAN1->sFIFOMailBox[0].RDHR;
    uint8_t  next = (uint8_t)((s_rx_head + 1U) % CAN_RX_QUEUE_SIZE);

    if ((rir & CAN_RI0R_IDE) == 0U)         /* trames standard uniquement */
    {
      if (next != s_rx_tail)
      {
        CAN_Frame_t *f = &s_rx_queue[s_rx_head];

        f->id  = (uint16_t)((rir >> 21) & 0x7FFUL);
        f->rtr = ((rir & CAN_RI0R_RTR) != 0U) ? 1U : 0U;
        f->dlc = (uint8_t)(rdtr & CAN_RDT0R_DLC);
        if (f->dlc > 8U)
        {
          f->dlc = 8U;
        }
        f->data[0] = (uint8_t)rdlr;
        f->data[1] = (uint8_t)(rdlr >> 8);
        f->data[2] = (uint8_t)(rdlr >> 16);
        f->data[3] = (uint8_t)(rdlr >> 24);
        f->data[4] = (uint8_t)rdhr;
        f->data[5] = (uint8_t)(rdhr >> 8);
        f->data[6] = (uint8_t)(rdhr >> 16);
        f->data[7] = (uint8_t)(rdhr >> 24);
        __DMB();                            /* case ecrite avant la mise a jour de l'index */
        s_rx_head = next;
      }
      else
      {
        s_rx_lost++;                        /* file logicielle pleine */
      }
    }

    /* Liberation de la boite de sortie du FIFO0 (RFOM0), puis attente de
     * sa prise en compte pour ne pas relire la meme trame. Ecriture '='
     * pour ne pas effacer FULL0 / FOVR0 (rc_w1) par effet de bord. */
    CAN1->RF0R = CAN_RF0R_RFOM0;
    guard = 1000U;
    while (((CAN1->RF0R & CAN_RF0R_RFOM0) != 0U) && (guard > 0U))
    {
      guard--;
    }
  }

  /* Debordement du FIFO0 materiel : une trame a ete perdue */
  if ((CAN1->RF0R & CAN_RF0R_FOVR0) != 0U)
  {
    CAN1->RF0R = CAN_RF0R_FOVR0 | CAN_RF0R_FULL0;   /* rc_w1 : effacement */
    s_rx_lost++;
  }
}
