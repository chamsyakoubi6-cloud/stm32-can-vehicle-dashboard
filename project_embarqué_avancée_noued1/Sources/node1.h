/**
  ******************************************************************************
  * @file    node1.h
  * @brief   Noeud 1 : mesure de V1, V2, V3 a la demande du noeud central.
  *          Commandes 0x58C, 0x58D, 0x58E (DLC 0) -> reponses 0x6A0, 0x6A1,
  *          0x6A2 (DLC 2, mV). Mise en sommeil apres CAN_NODE_IDLE_MS sans
  *          commande, reveil par la reception CAN.
  ******************************************************************************
  */

#ifndef NODE1_H
#define NODE1_H

#include "config.h"

/* Etat du noeud (Node1_Diag.state) */
#define NODE1_ASLEEP            0U
#define NODE1_AWAKE             1U

/* Resultat de l'autotest CAN (Node1_Diag.can_selftest, option CAN_SELFTEST) */
#define CAN_SELFTEST_NOT_RUN    0U  /* autotest desactive                         */
#define CAN_SELFTEST_OK         1U  /* 0x58C recue, 0x6A0 rejetee                 */
#define CAN_SELFTEST_NO_RX      2U  /* 0x58C non recue ou trame inattendue        */
#define CAN_SELFTEST_FILTER     3U  /* 0x6A0 acceptee a tort par le filtre        */
#define CAN_SELFTEST_ERROR      4U  /* init en silent loopback ou emission en echec */

/* Diagnostic, a observer dans la fenetre Watch de Keil (Node1_Diag) */
typedef struct
{
  uint8_t  state;           /* NODE1_AWAKE ou NODE1_ASLEEP                     */
  int      can_status;      /* resultat de CAN1_Init (0 = CAN_OK)              */
  uint8_t  can_selftest;    /* CAN_SELFTEST_xxx                                */
  uint16_t last_id;         /* dernier identifiant recu (STID de CAN_RI0R)     */
  uint16_t v_mv[3];         /* derniere mesure de V1, V2, V3 en mV             */
  uint16_t vdda_mv;         /* VDDA mesure (ou VDDA_MV de secours)             */
  uint8_t  vdda_from_cal;   /* 1 : VDDA calcule avec VREFINT_CAL ; 0 : secours */
  uint32_t commands;        /* commandes valides recues (0x58C a 0x58E)        */
  uint32_t responses;       /* reponses placees en emission                    */
  uint32_t can_errors;      /* erreurs CAN (voir USE_ERROR_LED, config.h)   */
  uint32_t wakeups;         /* reveils du processeur apres un sommeil          */
  uint32_t ignored;         /* trames ignorees (0x58F, requete, DLC non nul)   */
} Node1_Diag_t;

extern volatile Node1_Diag_t Node1_Diag;

/* Programme du noeud 1. Ne revient jamais. */
__NO_RETURN void Node1_Run(void);

#endif /* NODE1_H */
