/**
  ******************************************************************************
  * @file    can_protocol.h
  * @brief   Protocole CAN commun aux 3 noeuds (central, noeud 1, noeud 2) :
  *          identifiants, longueurs, filtres et codage des donnees.
  *          Trames standard uniquement (identifiants 11 bits, IDE = 0).
  *          Fichier a copier tel quel dans les projets des noeuds 1 et 2.
  ******************************************************************************
  */

#ifndef CAN_PROTOCOL_H
#define CAN_PROTOCOL_H

#include <stdint.h>

/*============================================================================*/
/* Identifiants                                                               */
/*============================================================================*/
/* Commandes du noeud central : trames de donnees, DLC = 0 */
#define CAN_ID_CMD_V1           0x58CU  /* lire V1   (vers noeud 1) */
#define CAN_ID_CMD_V2           0x58DU  /* lire V2   (vers noeud 1) */
#define CAN_ID_CMD_V3           0x58EU  /* lire V3   (vers noeud 1) */
#define CAN_ID_RESERVED         0x58FU  /* reserve : ne jamais l'utiliser,
                                           il passe le filtre du noeud 1 */
#define CAN_ID_CMD_TEMP         0x590U  /* lire Temp (vers noeud 2) */
#define CAN_DLC_CMD             0U

/* Reponses vers le noeud central : DLC = 2 */
#define CAN_ID_RESP_V1          0x6A0U  /* tension en mV, octet 0 = poids fort */
#define CAN_ID_RESP_V2          0x6A1U
#define CAN_ID_RESP_V3          0x6A2U
#define CAN_ID_RESP_TEMP        0x6A3U  /* format DS1621 */
#define CAN_DLC_RESP            2U

/* Noeud 2 : le DS1621 doit rester en conversion continue (bit 1SHOT = 0,
 * Start Convert 0xEE envoye une fois au demarrage) et le noeud renvoie la
 * derniere temperature lue. Une conversion lancee a la demande peut durer
 * jusqu'a environ 1 s et depasserait le delai d'attente du noeud central
 * (CAN_TEMP_RESPONSE_TIMEOUT_MS, 100 ms par defaut).                       */

/*============================================================================*/
/* Mise en sommeil des noeuds 1 et 2                                          */
/*============================================================================*/
/* Un noeud reveille par le bus (Sleep + AWUM) se rendort quand il n'a recu
 * aucune commande pendant CAN_NODE_IDLE_MS ; ce delai est relance a chaque
 * reveil et a chaque commande recue (noeud 2 : a chaque trame recue). La
 * trame qui reveille un controleur est perdue pour lui ; si l'autre noeud,
 * deja eveille, l'acquitte, elle n'est pas retransmise et seule la nouvelle
 * tentative du noeud central atteint le noeud vise. Pour l'eviter, le
 * filtre du noeud 2 accepte aussi les commandes du noeud 1 : la premiere
 * commande du cycle (0x58C), que personne n'acquitte tant que les deux
 * noeuds dorment, est retransmise jusqu'a ce que les deux controleurs
 * soient resynchronises, puis reveille les deux processeurs par
 * l'interruption de reception CAN1_RX0.
 * Valeur superieure a CAN_MAX_ATTEMPTS x CAN_RESPONSE_TIMEOUT_MS (3 x 100 ms)
 * et a CAN_TEMP_RESPONSE_TIMEOUT_MS (config.h du noeud central).           */
#define CAN_NODE_IDLE_MS        500U

/*============================================================================*/
/* Filtres : mode masque/ID, echelle 32 bits, IDE verifie, RTR libre          */
/*============================================================================*/
/* Registres CAN_FiRx en echelle 32 bits :
 *   bits 31..21 = STID[10:0], 20..3 = EXID[17:0], 2 = IDE, 1 = RTR, 0 = 0
 * FR1 = identifiant (IDE = 0) ; FR2 = masque (bit IDE a 1 : verifie ;
 * bit RTR a 0 : libre).                                                     */
#define CAN_FILTER_ID(id)       ((uint32_t)(id) << 21)
#define CAN_FILTER_MASK(m)      (((uint32_t)(m) << 21) | 0x00000004UL)

/* Noeud central : accepte 0x6A0 a 0x6A3 */
#define CAN_FILTER_CENTRAL_FR1  CAN_FILTER_ID(0x6A0U)       /* 0xD4000000 */
#define CAN_FILTER_CENTRAL_FR2  CAN_FILTER_MASK(0x7FCU)     /* 0xFF800004 */

/* Noeud 1 : accepte 0x58C a 0x58F (d'ou l'identifiant reserve 0x58F) */
#define CAN_FILTER_NODE1_FR1    CAN_FILTER_ID(0x58CU)       /* 0xB1800000 */
#define CAN_FILTER_NODE1_FR2    CAN_FILTER_MASK(0x7FCU)     /* 0xFF800004 */

/* Noeud 2 : accepte 0x580 a 0x59F, soit sa commande 0x590 et les commandes
 * du noeud 1 (0x58C a 0x58E), qui le reveillent au debut du cycle et sont
 * ensuite ignorees. Les reponses 0x6A0 a 0x6A3 sont rejetees.             */
#define CAN_FILTER_NODE2_FR1    CAN_FILTER_ID(0x580U)       /* 0xB0000000 */
#define CAN_FILTER_NODE2_FR2    CAN_FILTER_MASK(0x7E0U)     /* 0xFC000004 */

/*============================================================================*/
/* Codage des donnees (pas de float)                                          */
/*============================================================================*/
/* Tension en mV -> 2 octets, octet 0 = poids fort (noeud 1) */
static inline void CAN_EncodeVoltage(uint16_t mv, uint8_t data[2])
{
  data[0] = (uint8_t)(mv >> 8);
  data[1] = (uint8_t)(mv & 0xFFU);
}

/* 2 octets -> tension en mV (noeud central) */
static inline uint16_t CAN_DecodeVoltage(const uint8_t data[2])
{
  return (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
}

/* Format DS1621 -> temperature en demi-degres (noeud central).
 * Octet 0 = partie entiere signee (complement a 2), octet 1 = 0x80 si +0,5.
 * Exemples : 0x19 0x80 -> +25,5 C -> 51 ; 0xFF 0x80 -> -0,5 C -> -1.       */
static inline int16_t CAN_DecodeTemperature(const uint8_t data[2])
{
  int16_t integer = (int16_t)data[0];

  if (integer > 127)
  {
    integer = (int16_t)(integer - 256);       /* octet signe */
  }
  return (int16_t)((integer * 2) + (((data[1] & 0x80U) != 0U) ? 1 : 0));
}

/* Temperature en demi-degres -> format DS1621 (noeud 2, s'il ne recopie pas
 * directement les 2 octets lus dans le DS1621).
 * Partie entiere arrondie vers -infini : -0,5 C -> 0xFF 0x80.               */
static inline void CAN_EncodeTemperature(int16_t half_deg, uint8_t data[2])
{
  int16_t integer = (half_deg >= 0) ? (int16_t)(half_deg / 2)
                                    : (int16_t)(-((1 - half_deg) / 2));

  data[0] = (uint8_t)integer;
  data[1] = ((half_deg - (integer * 2)) != 0) ? 0x80U : 0x00U;
}

#endif /* CAN_PROTOCOL_H */
