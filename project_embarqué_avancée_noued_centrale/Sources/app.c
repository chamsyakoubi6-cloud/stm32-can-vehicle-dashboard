/**
  ******************************************************************************
  * @file    app.c
  * @brief   Cycle du noeud central (machine d'etats).
  *
  *          Avec USE_STANDBY = 1, chaque cycle se termine par un Standby :
  *          la sortie de Standby est un reset, le programme repart donc de
  *          main() puis de STATE_STARTUP, qui distingue demarrage a froid
  *          et reveil grace au drapeau SBF.
  *          Avec USE_STANDBY = 0 (debogage), une simple attente remplace le
  *          Standby et la machine repart de STATE_READ_V1.
  ******************************************************************************
  */

#include <stddef.h>
#include "app.h"
#include "can_protocol.h"
#include "systick.h"
#include "can.h"
#include "i2c.h"
#include "lcd.h"
#include "esp_at.h"
#include "backup.h"
#include "rtc.h"
#include "power.h"
#include "format.h"

/* Regle de mise en sommeil des noeuds 1 et 2 (can_protocol.h) : le delai
 * d'inactivite doit couvrir toutes les tentatives du noeud central.        */
#if (CAN_NODE_IDLE_MS <= (CAN_MAX_ATTEMPTS * CAN_RESPONSE_TIMEOUT_MS)) || \
    (CAN_NODE_IDLE_MS <= CAN_TEMP_RESPONSE_TIMEOUT_MS)
  #error "CAN_NODE_IDLE_MS doit depasser CAN_MAX_ATTEMPTS x CAN_RESPONSE_TIMEOUT_MS et CAN_TEMP_RESPONSE_TIMEOUT_MS"
#endif

volatile App_Diag_t App_Diag;

/* Filtre du noeud central : reponses 0x6A0 a 0x6A3 */
static const CAN_Filter_t k_central_filter =
{
  CAN_FILTER_CENTRAL_FR1,
  CAN_FILTER_CENTRAL_FR2
};

/* Pour chaque mesure (V1, V2, V3, Temp) : commande, reponse attendue, topic */
static const uint16_t k_cmd_id[MEAS_COUNT] =
{
  CAN_ID_CMD_V1, CAN_ID_CMD_V2, CAN_ID_CMD_V3, CAN_ID_CMD_TEMP
};
static const uint16_t k_resp_id[MEAS_COUNT] =
{
  CAN_ID_RESP_V1, CAN_ID_RESP_V2, CAN_ID_RESP_V3, CAN_ID_RESP_TEMP
};
static const char * const k_topic[MEAS_COUNT] =
{
  MQTT_TOPIC_V1, MQTT_TOPIC_V2, MQTT_TOPIC_V3, MQTT_TOPIC_TEMP
};

static Measures_t s_meas;                   /* mesures du cycle en cours */

static void App_Display(const Measures_t *m);

/*============================================================================*/
/* Autotest CAN (option CAN_SELFTEST)                                         */
/*============================================================================*/
#if (CAN_SELFTEST != 0)
/* En silent loopback, CAN1 recoit ses propres trames (si elles passent le
 * filtre) et CANTX reste recessif : le bus reel n'est pas perturbe.
 * Renvoie un code CAN_SELFTEST_xxx (app.h).                                */
static uint8_t App_CanSelfTest(void)
{
  static const uint8_t k_test_data[2] = { 0x0CU, 0xE4U };   /* 3300 mV */
  CAN_Frame_t frame;
  uint32_t    start;
  int32_t     mailbox;
  uint8_t     result = CAN_SELFTEST_NO_RX;

  if (CAN1_Init(&k_central_filter, CAN_MODE_SILENT_LOOPBACK) != CAN_OK)
  {
    return CAN_SELFTEST_ERROR;
  }
  CAN1_FlushRx();

  /* 1. Trame 0x6A0 (DLC 2) : acceptee par le filtre, elle doit arriver dans
   *    le FIFO0, par CAN1_RX0_IRQHandler, avec les memes donnees */
  mailbox = CAN1_Send(CAN_ID_RESP_V1, k_test_data, CAN_DLC_RESP);
  if (mailbox < 0)
  {
    return CAN_SELFTEST_ERROR;
  }
  start = Tick_Get();
  while ((result == CAN_SELFTEST_NO_RX) && (Tick_Elapsed(start) < CAN_SELFTEST_TIMEOUT_MS))
  {
    if (CAN1_Receive(&frame) != 0U)
    {
      if ((frame.id == CAN_ID_RESP_V1) && (frame.rtr == 0U) &&
          (frame.dlc == CAN_DLC_RESP) &&
          (frame.data[0] == k_test_data[0]) && (frame.data[1] == k_test_data[1]))
      {
        result = CAN_SELFTEST_OK;
      }
      else
      {
        break;                              /* trame ou donnees inattendues */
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

  /* 2. Trame 0x58C : emise (en loopback, l'absence d'acquittement est
   *    ignoree) mais rejetee par le filtre : rien ne doit arriver */
  mailbox = CAN1_Send(CAN_ID_CMD_V1, NULL, CAN_DLC_CMD);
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
    return CAN_SELFTEST_ERROR;              /* 0x58C non emise : test non concluant */
  }
  return CAN_SELFTEST_OK;
}
#endif

/*============================================================================*/
/* Demarrage                                                                  */
/*============================================================================*/
static void App_Startup(void)
{
  /* 1. Apres chaque reset, y compris la sortie de Standby : horloge PWR,
   *    DBP et LSI, puis Backup SRAM et son regulateur */
  (void)Power_Init();
  App_Diag.woke_up = Power_WokeFromStandby();   /* lit puis efface SBF */
  (void)Backup_Init();

  /* 2. I2C1 puis LCD reinitialises apres CHAQUE reset, reveil compris.
   *    Pendant le Standby, le bus I2C reste au repos (SCL = SDA = 1 par
   *    les pull-ups du module) et le PCF8574 garde ses sorties : le LCD ne
   *    recoit rien. La reinitialisation complete (environ 60 ms) remet
   *    quand meme le HD44780 dans un etat connu, meme si un reset est
   *    survenu au milieu d'un octet (quartets decales). Au reveil, les
   *    valeurs du cycle precedent (Backup SRAM) sont reaffichees tout de
   *    suite, en attendant les nouvelles mesures.
   *    RTC initialisee au demarrage a froid seulement : elle continue de
   *    compter pendant le Standby. */
  I2C1_Init();
  (void)LCD_Init();
  App_Diag.lcd_addr = LCD_Address();        /* 0 : aucun PCF8574 ne repond */
  if ((App_Diag.woke_up != 0U) && (Backup_Load(&s_meas) != 0U))
  {
    App_Display(&s_meas);
  }
  else
  {
    (void)LCD_WriteLine(0U, "Noeud central");
    (void)LCD_WriteLine(1U, "Demarrage...");
  }
  if ((App_Diag.woke_up == 0U) || (RTC_IsConfigured() == 0U))
  {
    (void)RTC_Init();                       /* reveil : securite si le domaine de sauvegarde est perdu */
  }

  /* 3. CAN1 : autotest eventuel en silent loopback, puis initialisation
   *    dans le mode configure (filtre 0x6A0..0x6A3) ; liaison avec l'ESP32 */
#if (CAN_SELFTEST != 0)
  App_Diag.can_selftest = App_CanSelfTest();
#else
  App_Diag.can_selftest = CAN_SELFTEST_NOT_RUN;
#endif
  App_Diag.can_status = CAN1_Init(&k_central_filter, CAN_OPERATING_MODE);
  ESP_Init();
}

/*============================================================================*/
/* Acquisition par CAN                                                        */
/*============================================================================*/
/* Envoie la commande de la mesure 'index' et attend sa reponse (DLC = 2).
 * Le noeud qui dort (Sleep + AWUM) perd la trame qui le reveille : le
 * controleur la retransmet seul (NART = 0) jusqu'a l'acquittement.
 * Jusqu'a CAN_MAX_ATTEMPTS essais de CAN_RESPONSE_TIMEOUT_MS (de
 * CAN_TEMP_RESPONSE_TIMEOUT_MS pour Temp) ; une emission encore en attente
 * a la fin d'un essai (aucun noeud n'acquitte) est abandonnee (ABRQ).
 * Renvoie 1 et les 2 octets recus, 0 si la valeur est invalide.           */
static uint8_t App_CanRequest(uint32_t index, uint8_t data[2])
{
  CAN_Frame_t frame;
  uint32_t    attempt;
  uint32_t    start;
  int32_t     mailbox;
  uint32_t    timeout = (index == MEAS_TEMP) ? CAN_TEMP_RESPONSE_TIMEOUT_MS
                                             : CAN_RESPONSE_TIMEOUT_MS;

  if (App_Diag.can_status != CAN_OK)
  {
    return 0U;                              /* CAN1 non operationnel */
  }

  CAN1_FlushRx();                           /* reponses tardives d'une requete precedente */
  for (attempt = 0U; attempt < CAN_MAX_ATTEMPTS; attempt++)
  {
    mailbox = CAN1_Send(k_cmd_id[index], NULL, CAN_DLC_CMD);
    if (mailbox < 0)
    {
      /* aucune boite libre : abandon de toutes les emissions en cours */
      CAN1_Abort(0U);
      CAN1_Abort(1U);
      CAN1_Abort(2U);
      continue;
    }

    start = Tick_Get();
    while (Tick_Elapsed(start) < timeout)
    {
      if ((CAN1_Receive(&frame) != 0U) && (frame.id == k_resp_id[index]) &&
          (frame.rtr == 0U) && (frame.dlc == CAN_DLC_RESP))
      {
        data[0] = frame.data[0];
        data[1] = frame.data[1];
        return 1U;
      }
    }

    /* Pas de reponse : emission abandonnee si elle n'est pas terminee */
    if (CAN1_TxState((uint8_t)mailbox) == CAN_TX_PENDING)
    {
      CAN1_Abort((uint8_t)mailbox);
    }
  }
  return 0U;                                /* valeur invalide */
}

static void App_ReadMeasure(uint32_t index)
{
  uint8_t data[2];

  s_meas.valid[index] = App_CanRequest(index, data);

  if (index == MEAS_TEMP)
  {
    s_meas.temp_half_deg = (s_meas.valid[index] != 0U) ? CAN_DecodeTemperature(data) : 0;
  }
  else
  {
    s_meas.voltage_mv[index] = (s_meas.valid[index] != 0U) ? CAN_DecodeVoltage(data) : 0U;
  }
}

/*============================================================================*/
/* Affichage : "V1:xxxx V2:xxxx" / "V3:xxxx T:+xx.x", "--" si invalide        */
/*============================================================================*/
static void App_Display(const Measures_t *m)
{
  char     line[20];
  uint32_t n;

  n  = Fmt_Copy(line, "V1:");
  n += Fmt_VoltageField(&line[n], m->voltage_mv[MEAS_V1], m->valid[MEAS_V1]);
  n += Fmt_Copy(&line[n], " V2:");
  (void)Fmt_VoltageField(&line[n], m->voltage_mv[MEAS_V2], m->valid[MEAS_V2]);
  (void)LCD_WriteLine(0U, line);

  n  = Fmt_Copy(line, "V3:");
  n += Fmt_VoltageField(&line[n], m->voltage_mv[MEAS_V3], m->valid[MEAS_V3]);
  n += Fmt_Copy(&line[n], " T:");
  if (m->valid[MEAS_TEMP] != 0U)
  {
    (void)Fmt_Temperature(&line[n], m->temp_half_deg, 1U, 2U);   /* "+25.5" */
  }
  else
  {
    (void)Fmt_Copy(&line[n], "--");
  }
  (void)LCD_WriteLine(1U, line);
}

/*============================================================================*/
/* Publication MQTT                                                           */
/*============================================================================*/
static void App_Publish(const Measures_t *m)
{
  char     payload[24];
  uint32_t i;
  uint32_t attempt;
  uint8_t  ok;

  App_Diag.published = 0U;
  for (i = 0U; i < MEAS_COUNT; i++)
  {
    if (m->valid[i] == 0U)
    {
#if (MQTT_PUBLISH_INVALID == 0)
      continue;                             /* valeur invalide : rien n'est publie */
#else
      (void)Fmt_Copy(payload, MQTT_INVALID_TEXT);
#endif
    }
    else if (i == MEAS_TEMP)
    {
      (void)Fmt_Temperature(payload, m->temp_half_deg, 0U, 1U);  /* "25.5" */
    }
    else
    {
#if (MQTT_VOLTAGE_IN_VOLTS != 0)
      (void)Fmt_Volts(payload, m->voltage_mv[i]);                /* "3.300" */
#else
      (void)Fmt_Millivolts(payload, m->voltage_mv[i]);           /* "3300"  */
#endif
    }

    /* AT+MQTTPUB puis attente du OK, avec un nouvel essai en cas d'echec */
    ok = 0U;
    for (attempt = 0U; (attempt < AT_PUBLISH_ATTEMPTS) && (ok == 0U); attempt++)
    {
      ok = ESP_MqttPublish(k_topic[i], payload);
    }
    if (ok == 0U)
    {
      break;                                /* connexion perdue : reprise au cycle suivant */
    }
    App_Diag.published++;
  }
}

/*============================================================================*/
/* Fin de cycle                                                               */
/*============================================================================*/
/* Veille de l'ESP32 (ESP_SLEEP_MODE), s'il a repondu pendant ce cycle */
static void App_EspSleep(void)
{
#if (ESP_SLEEP_MODE == 1)
  /* Modem sleep : demande le mode station connecte au point d'acces */
  if ((App_Diag.esp_state == (uint8_t)ESP_CONNECTED) ||
      (App_Diag.esp_state == (uint8_t)ESP_MQTT_FAILED))
  {
    (void)ESP_ModemSleep();
  }
#elif (ESP_SLEEP_MODE == 2)
  /* Deep sleep un peu plus court que le cycle : l'ESP32 redemarre et se
   * reconnecte au Wi-Fi avant le reveil du noeud central */
  if (App_Diag.esp_state != (uint8_t)ESP_NO_ANSWER)
  {
    (void)ESP_DeepSleep(ESP_DEEP_SLEEP_MS);
  }
#endif
}

static void App_Standby(void)
{
#if (USE_STANDBY != 0)
  Power_EnterStandby();                     /* ne revient pas : reveil = reset */
#else
  Delay_ms(CYCLE_PERIOD_S * 1000U);         /* debogage : simple attente */
#endif
}

/*============================================================================*/
/* Machine d'etats                                                            */
/*============================================================================*/
void App_Run(void)
{
  App_State_t state = STATE_STARTUP;
  ESP_State_t esp;

  for (;;)
  {
    App_Diag.state = state;

    switch (state)
    {
      case STATE_STARTUP:
        App_Startup();
        state = STATE_READ_V1;
        break;

      case STATE_READ_V1:
        App_ReadMeasure(MEAS_V1);
        state = STATE_READ_V2;
        break;

      case STATE_READ_V2:
        App_ReadMeasure(MEAS_V2);
        state = STATE_READ_V3;
        break;

      case STATE_READ_V3:
        App_ReadMeasure(MEAS_V3);
        state = STATE_READ_TEMP;
        break;

      case STATE_READ_TEMP:
        App_ReadMeasure(MEAS_TEMP);
        state = STATE_SAVE;
        break;

      case STATE_SAVE:
        Backup_Save(&s_meas);
        App_Diag.cycle_count = Backup_CycleCount();
        state = STATE_DISPLAY;
        break;

      case STATE_DISPLAY:
        (void)Backup_Load(&s_meas);         /* valeurs relues en Backup SRAM */
        App_Display(&s_meas);
        state = STATE_CONNECT;
        break;

      case STATE_CONNECT:
#if (ESP_SLEEP_MODE == 2)
        /* ESP32 en deep sleep au cycle precedent : attente de "ready" */
        esp = (ESP_WaitReady(ESP_READY_TIMEOUT_MS) != 0U) ? ESP_CheckConnection()
                                                           : ESP_NO_ANSWER;
#else
        esp = ESP_CheckConnection();        /* AT, Wi-Fi, MQTT (reconnexion si besoin) */
#endif
        App_Diag.esp_state = (uint8_t)esp;
        state = (esp == ESP_CONNECTED) ? STATE_PUBLISH : STATE_ESP_SLEEP;
        break;

      case STATE_PUBLISH:
        App_Publish(&s_meas);
        state = STATE_ESP_SLEEP;
        break;

      case STATE_ESP_SLEEP:
        App_EspSleep();
        state = STATE_STANDBY;
        break;

      case STATE_STANDBY:
      default:
        App_Standby();                      /* USE_STANDBY = 1 : pas de retour */
        state = STATE_READ_V1;              /* USE_STANDBY = 0 : cycle suivant */
        break;
    }
  }
}
