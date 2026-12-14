/**
  ******************************************************************************
  * @file    backup.h
  * @brief   Backup SRAM (4 Ko a l'adresse 0x40024000) : conservation des
  *          4 mesures pendant le Standby grace au regulateur de sauvegarde.
  *          Le contenu est perdu a la coupure d'alimentation (VBAT relie a
  *          VDD sur la Discovery).
  ******************************************************************************
  */

#ifndef BACKUP_H
#define BACKUP_H

#include "config.h"

/* Index des mesures dans Measures_t */
#define MEAS_V1                 0U
#define MEAS_V2                 1U
#define MEAS_V3                 2U
#define MEAS_TEMP               3U
#define MEAS_COUNT              4U

/* Les 4 valeurs d'un cycle et leurs indicateurs de validite */
typedef struct
{
  uint16_t voltage_mv[3];       /* V1, V2, V3 en mV                         */
  int16_t  temp_half_deg;       /* temperature en demi-degres Celsius       */
  uint8_t  valid[MEAS_COUNT];   /* 1 = valeur recue : V1, V2, V3, Temp      */
} Measures_t;

/* Horloge de la Backup SRAM (BKPSRAMEN) et regulateur de sauvegarde (BRE,
 * puis attente de BRR). A appeler a chaque reset, apres Power_Init() qui
 * ouvre l'acces au domaine de sauvegarde (DBP).
 * Renvoie 1 si le regulateur est pret.                                     */
uint8_t Backup_Init(void);

/* Sauvegarde des mesures : marqueur invalide, valeurs, compteur de cycles,
 * puis marqueur valide (un reset pendant l'ecriture laisse le marqueur
 * invalide).                                                               */
void Backup_Save(const Measures_t *m);

/* Relecture : renvoie 1 et remplit 'm' si le marqueur est valide, 0 sinon. */
uint8_t Backup_Load(Measures_t *m);

/* Nombre de sauvegardes depuis la derniere perte du contenu (0 si invalide). */
uint32_t Backup_CycleCount(void);

#endif /* BACKUP_H */
