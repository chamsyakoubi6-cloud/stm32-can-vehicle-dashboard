/**
  ******************************************************************************
  * @file    node2.h
  * @brief   Noeud 2 : temperature du DS1621 a la demande du noeud central.
  *          Commande 0x590 (DLC 0) -> reponse 0x6A3 (DLC 2, les 2 octets du
  *          DS1621 recopies tels quels). Mise en sommeil apres
  *          CAN_NODE_IDLE_MS sans commande, reveil par la reception CAN.
  ******************************************************************************
  */

#ifndef NODE2_H
#define NODE2_H

#include "config.h"

/* Etat du noeud (Node2_Diag.state) */
#define NODE2_ASLEEP            0U
#define NODE2_AWAKE             1U

/* Etat du DS1621 (Node2_Diag.ds_state) */
#define DS1621_STATE_ABSENT     0U  /* ne repond pas, ou valeur incoherente :
                                       reinitialisation a la commande suivante */
#define DS1621_STATE_STARTING   1U  /* Start Convert envoye, premiere conversion
                                       en cours (au plus DS1621_CONV_TIME_MS) */
#define DS1621_STATE_OK         2U  /* conversions continues, lecture possible */

/* Resultat de l'autotest CAN (Node2_Diag.can_selftest, option CAN_SELFTEST) */
#define CAN_SELFTEST_NOT_RUN    0U  /* autotest desactive                         */
#define CAN_SELFTEST_OK         1U  /* 0x590 recue, 0x6A0 rejetee                 */
#define CAN_SELFTEST_NO_RX      2U  /* 0x590 non recue ou trame inattendue        */
#define CAN_SELFTEST_FILTER     3U  /* 0x6A0 acceptee a tort par le filtre        */
#define CAN_SELFTEST_ERROR      4U  /* init en silent loopback ou emission en echec */

/* Diagnostic, a observer dans la fenetre Watch de Keil (Node2_Diag) */
typedef struct
{
  uint8_t  state;           /* NODE2_AWAKE ou NODE2_ASLEEP                       */
  int      can_status;      /* resultat de CAN1_Init (0 = CAN_OK)                */
  uint8_t  can_selftest;    /* CAN_SELFTEST_xxx                                  */
  uint8_t  ds_state;        /* DS1621_STATE_xxx                                  */
  uint8_t  ds_config;       /* dernier registre de configuration lu              */
  uint8_t  raw[2];          /* derniers octets lus (Read Temperature)            */
  int16_t  temp_half_deg;   /* derniere temperature coherente, en demi-degres    */
  uint32_t i2c_errors;      /* echecs de communication ou de configuration       */
  uint32_t bad_values;      /* valeurs incoherentes rejetees                     */
  uint16_t last_id;         /* dernier identifiant recu (STID de CAN_RI0R)       */
  uint32_t commands;        /* commandes valides recues (0x590)                  */
  uint32_t responses;       /* reponses placees en emission                      */
  uint32_t can_errors;      /* erreurs CAN (voir USE_ERROR_LED, config.h)     */
  uint32_t wakeups;         /* reveils du processeur apres un sommeil            */
  uint32_t ignored;         /* trames ignorees (commandes du noeud 1, requete...) */
} Node2_Diag_t;

extern volatile Node2_Diag_t Node2_Diag;

/* Programme du noeud 2. Ne revient jamais. */
__NO_RETURN void Node2_Run(void);

#endif /* NODE2_H */
