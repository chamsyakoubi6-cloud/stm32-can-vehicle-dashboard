/**
  ******************************************************************************
  * @file    backup.c
  * @brief   Backup SRAM : conservation des 4 mesures pendant le Standby.
  ******************************************************************************
  */

#include "backup.h"
#include "systick.h"

/* Organisation de la zone de sauvegarde, placee au debut de la Backup SRAM */
typedef struct
{
  uint32_t   magic;             /* BACKUP_MAGIC : contenu valide     */
  Measures_t measures;          /* V1, V2, V3, Temp et validite      */
  uint32_t   cycle_count;       /* nombre de sauvegardes             */
} Backup_Area_t;

#define BACKUP_AREA             ((volatile Backup_Area_t *)BKPSRAM_BASE)

uint8_t Backup_Init(void)
{
  uint32_t start;

  /* 1. Horloge de l'interface Backup SRAM (AHB1). L'ecriture n'est possible
   *    que si DBP = 1 (fait par Power_Init). */
  RCC->AHB1ENR |= RCC_AHB1ENR_BKPSRAMEN;
  (void)RCC->AHB1ENR;                       /* delai apres activation d'horloge (errata) */

  /* 2. Regulateur de sauvegarde : sans lui, la Backup SRAM est perdue en
   *    Standby. BRE n'est pas remis a 0 par la sortie de Standby ; le
   *    reecrire est sans effet. Attente de BRR (regulateur pret). */
  PWR->CSR |= PWR_CSR_BRE;
  start = Tick_Get();
  while ((PWR->CSR & PWR_CSR_BRR) == 0U)
  {
    if (Tick_Elapsed(start) > BACKUP_TIMEOUT_MS)
    {
      return 0U;
    }
  }
  return 1U;
}

void Backup_Save(const Measures_t *m)
{
  volatile Backup_Area_t *area = BACKUP_AREA;
  uint32_t count = (area->magic == BACKUP_MAGIC) ? area->cycle_count : 0U;
  uint32_t i;

  area->magic = 0U;                         /* contenu invalide pendant l'ecriture */
  for (i = 0U; i < 3U; i++)
  {
    area->measures.voltage_mv[i] = m->voltage_mv[i];
  }
  area->measures.temp_half_deg = m->temp_half_deg;
  for (i = 0U; i < MEAS_COUNT; i++)
  {
    area->measures.valid[i] = m->valid[i];
  }
  area->cycle_count = count + 1U;
  __DSB();                                  /* valeurs ecrites avant le marqueur */
  area->magic = BACKUP_MAGIC;
  __DSB();
}

uint8_t Backup_Load(Measures_t *m)
{
  volatile Backup_Area_t *area = BACKUP_AREA;
  uint32_t i;

  if (area->magic != BACKUP_MAGIC)
  {
    return 0U;                              /* jamais ecrite ou perdue */
  }
  for (i = 0U; i < 3U; i++)
  {
    m->voltage_mv[i] = area->measures.voltage_mv[i];
  }
  m->temp_half_deg = area->measures.temp_half_deg;
  for (i = 0U; i < MEAS_COUNT; i++)
  {
    m->valid[i] = area->measures.valid[i];
  }
  return 1U;
}

uint32_t Backup_CycleCount(void)
{
  volatile Backup_Area_t *area = BACKUP_AREA;

  return (area->magic == BACKUP_MAGIC) ? area->cycle_count : 0U;
}
