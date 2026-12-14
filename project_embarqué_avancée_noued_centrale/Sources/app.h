/**
  ******************************************************************************
  * @file    app.h
  * @brief   Cycle du noeud central (machine d'etats) :
  *          demarrage -> lire V1, V2, V3 (noeud 1) -> lire Temp (noeud 2)
  *          -> sauvegarde en Backup SRAM -> affichage LCD -> connexion
  *          Wi-Fi/MQTT -> publication -> veille de l'ESP32 -> Standby 30 s
  *          -> (reset) ...
  ******************************************************************************
  */

#ifndef APP_H
#define APP_H

#include "config.h"

/* Etats du cycle */
typedef enum
{
  STATE_STARTUP = 0,    /* initialisations (demarrage a froid ou reveil) */
  STATE_READ_V1,        /* commande 0x58C -> reponse 0x6A0               */
  STATE_READ_V2,        /* commande 0x58D -> reponse 0x6A1               */
  STATE_READ_V3,        /* commande 0x58E -> reponse 0x6A2               */
  STATE_READ_TEMP,      /* commande 0x590 -> reponse 0x6A3               */
  STATE_SAVE,           /* sauvegarde des 4 valeurs en Backup SRAM       */
  STATE_DISPLAY,        /* affichage sur le LCD                          */
  STATE_CONNECT,        /* ESP32 : verification / reconnexion Wi-Fi, MQTT */
  STATE_PUBLISH,        /* AT+MQTTPUB des 4 valeurs                      */
  STATE_ESP_SLEEP,      /* veille de l'ESP32 (ESP_SLEEP_MODE)            */
  STATE_STANDBY         /* Standby 30 s (ou attente si USE_STANDBY = 0)  */
} App_State_t;

/* Resultat de l'autotest CAN (App_Diag.can_selftest, option CAN_SELFTEST) */
#define CAN_SELFTEST_NOT_RUN    0U  /* autotest desactive                       */
#define CAN_SELFTEST_OK         1U  /* 0x6A0 recue (donnees justes), 0x58C rejetee */
#define CAN_SELFTEST_NO_RX      2U  /* 0x6A0 non recue ou donnees fausses       */
#define CAN_SELFTEST_FILTER     3U  /* 0x58C acceptee a tort par le filtre      */
#define CAN_SELFTEST_ERROR      4U  /* init en silent loopback ou emission en echec */

/* Diagnostic, a observer dans la fenetre Watch de Keil (App_Diag) */
typedef struct
{
  App_State_t state;        /* etat courant de la machine                    */
  uint8_t     woke_up;      /* 1 : sortie de Standby, 0 : demarrage a froid  */
  uint8_t     lcd_addr;     /* adresse du PCF8574 detecte (0 = absent)       */
  uint8_t     can_selftest; /* CAN_SELFTEST_xxx                              */
  int         can_status;   /* resultat de CAN1_Init (0 = CAN_OK)            */
  uint8_t     esp_state;    /* ESP_State_t du dernier cycle (0 = connecte)   */
  uint8_t     published;    /* valeurs publiees au dernier cycle (0 a 4)     */
  uint32_t    cycle_count;  /* sauvegardes en Backup SRAM depuis sa perte    */
} App_Diag_t;

extern volatile App_Diag_t App_Diag;

/* Execute le cycle du noeud central. Ne revient jamais. */
__NO_RETURN void App_Run(void);

#endif /* APP_H */
