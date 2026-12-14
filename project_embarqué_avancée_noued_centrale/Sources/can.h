/**
  ******************************************************************************
  * @file    can.h
  * @brief   Pilote CAN1 (bxCAN) par registres, reutilisable sur les 3 noeuds :
  *          seule la configuration du filtre change (passee en parametre).
  *          Trames standard (11 bits), reception par interruption sur le
  *          FIFO0 (FMPIE0, CAN1_RX0_IRQHandler) vers une file logicielle.
  ******************************************************************************
  */

#ifndef CAN_H
#define CAN_H

#include "config.h"

/* Trame CAN standard */
typedef struct
{
  uint16_t id;          /* identifiant 11 bits                        */
  uint8_t  rtr;         /* 1 : trame de requete (remote), 0 : donnees */
  uint8_t  dlc;         /* nombre d'octets de donnees (0 a 8)         */
  uint8_t  data[8];
} CAN_Frame_t;

/* Filtre en mode masque/ID, echelle 32 bits (valeurs dans can_protocol.h) */
typedef struct
{
  uint32_t fr1;         /* identifiant */
  uint32_t fr2;         /* masque      */
} CAN_Filter_t;

/* Modes de fonctionnement (bits SILM et LBKM de CAN_BTR) */
#define CAN_MODE_NORMAL             0UL
#define CAN_MODE_LOOPBACK           CAN_BTR_LBKM
#define CAN_MODE_SILENT             CAN_BTR_SILM
#define CAN_MODE_SILENT_LOOPBACK    (CAN_BTR_SILM | CAN_BTR_LBKM)

/* Codes de retour de CAN1_Init() */
#define CAN_OK                  0
#define CAN_ERR_INIT            1   /* mode initialisation non acquitte (INAK)      */
#define CAN_ERR_BUS             2   /* pas de passage en mode normal : CAN_RX n'a   */
                                    /* pas vu 11 bits recessifs (transceiver absent */
                                    /* ou non alimente, bus en court-circuit)       */

/* Etat d'une emission */
typedef enum
{
  CAN_TX_PENDING = 0,   /* en cours : pas encore acquittee (retransmise)  */
  CAN_TX_OK,            /* emise et acquittee                             */
  CAN_TX_FAILED         /* terminee sans succes (abandon par ABRQ)        */
} CAN_TxState_t;

/* Initialisation : PD0/PD1, options MCR, 500 kbit/s, filtre 'filter' sur le
 * banc CAN_FILTER_BANK vers le FIFO0, interruption FMPIE0, puis mode
 * 'mode' (CAN_MODE_NORMAL en fonctionnement). Renvoie CAN_OK ou un code
 * d'erreur.                                                                */
int CAN1_Init(const CAN_Filter_t *filter, uint32_t mode);

/* Place une trame de donnees dans une boite d'emission libre et demande son
 * emission. 'data' peut valoir NULL si dlc = 0.
 * Renvoie le numero de la boite (0 a 2), ou -1 si aucune n'est libre.     */
int32_t CAN1_Send(uint16_t id, const uint8_t *data, uint8_t dlc);

/* Etat de l'emission en cours dans la boite 'mailbox' (0 a 2).             */
CAN_TxState_t CAN1_TxState(uint8_t mailbox);

/* Abandon de l'emission de la boite 'mailbox' (ABRQ), puis attente de la
 * liberation de la boite.                                                  */
void CAN1_Abort(uint8_t mailbox);

/* Lit la plus ancienne trame recue. Renvoie 1 si une trame a ete copiee
 * dans 'frame', 0 si la file est vide.                                     */
uint8_t CAN1_Receive(CAN_Frame_t *frame);

/* Vide la file des trames recues.                                          */
void CAN1_FlushRx(void);

/* Nombre de trames perdues (file logicielle pleine ou FIFO0 en debordement). */
uint32_t CAN1_LostFrames(void);

/* Noeuds 1 et 2 : mode Sleep du controleur (SLEEP, acquittement SLAK).
 * Avec AWUM = 1, le controleur se reveille seul sur activite du bus ;
 * la trame qui le reveille est perdue pour lui. Elle n'est retransmise
 * (NART = 0) que si aucun autre noeud ne l'a acquittee : sinon, seule la
 * tentative suivante de l'emetteur l'atteint. Renvoient 1 en cas de
 * succes.                                                                  */
uint8_t CAN1_Sleep(void);
uint8_t CAN1_WakeUp(void);

#endif /* CAN_H */
