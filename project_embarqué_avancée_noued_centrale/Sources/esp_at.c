/**
  ******************************************************************************
  * @file    esp_at.c
  * @brief   Pilotage de l'ESP32-S3 (firmware Arduino compatible ESP-AT,
  *          sans controle de flux) par commandes AT.
  *
  *          Les reponses de l'ESP32 sont lues ligne par ligne (fin = "\r\n")
  *          dans le tampon de reception d'USART2. Une commande se termine
  *          par une ligne "OK", "ERROR" ou "FAIL" ; les messages non
  *          sollicites ("WIFI DISCONNECT", "+MQTTDISCONNECTED:0"...) sont
  *          ignores.
  *          Les chaines entre guillemets sont echappees : ',', '"' et '\'
  *          sont precedes d'un '\' (regle ESP-AT). Une commande fait au plus
  *          256 octets, "\r\n" compris.
  ******************************************************************************
  */

#include <stddef.h>
#include <string.h>
#include "esp_at.h"
#include "usart.h"
#include "systick.h"
#include "format.h"

#if (CONFIG_NETWORK_TO_FILL != 0)
  #warning "config.h : renseigner WIFI_SSID, WIFI_PASSWORD et MQTT_BROKER, puis mettre CONFIG_NETWORK_TO_FILL a 0"
#endif

#define AT_LINE_SIZE            128U    /* ligne de reponse conservee         */
#define AT_CMD_SIZE             255U    /* 254 caracteres + '\0' (+ "\r\n")   */

char AT_LastLine[64];                   /* diagnostic : derniere ligne d'information */
char AT_LastFailedCmd[48];              /* diagnostic : derniere commande en echec   */

static char     s_line[AT_LINE_SIZE];   /* ligne en cours de reception        */
static uint32_t s_line_len = 0U;
static char     s_cmd[AT_CMD_SIZE];     /* commande en construction           */
static uint32_t s_cmd_len = 0U;
static uint8_t  s_cmd_overflow = 0U;

/*============================================================================*/
/* Reception ligne par ligne                                                  */
/*============================================================================*/
/* Lit les octets disponibles. Renvoie 1 quand une ligne non vide est
 * complete : elle est alors dans s_line, sans "\r\n".                       */
static uint8_t AT_ReadLine(void)
{
  uint8_t c;

  while (USART2_ReadByte(&c) != 0U)
  {
    if (c == (uint8_t)'\n')
    {
      if (s_line_len > 0U)
      {
        s_line[s_line_len] = '\0';
        s_line_len = 0U;
        return 1U;
      }
    }
    else if (c != (uint8_t)'\r')
    {
      if (s_line_len < (AT_LINE_SIZE - 1U))
      {
        s_line[s_line_len] = (char)c;
        s_line_len++;
      }
      /* ligne trop longue : la fin est ignoree */
    }
    else
    {
      /* '\r' ignore */
    }
  }
  return 0U;
}

/* Copie bornee (resultat toujours termine par '\0') */
static void AT_CopyBounded(char *dst, const char *src, uint32_t size)
{
  uint32_t i = 0U;

  if (size == 0U)
  {
    return;
  }
  while ((src[i] != '\0') && (i < (size - 1U)))
  {
    dst[i] = src[i];
    i++;
  }
  dst[i] = '\0';
}

void ESP_Init(void)
{
  USART2_Init();
  s_line_len = 0U;
  AT_LastLine[0] = '\0';
  AT_LastFailedCmd[0] = '\0';
}

AT_Result_t AT_Query(const char *cmd, const char *prefix,
                     char *answer, uint32_t size, uint32_t timeout_ms)
{
  size_t      prefix_len = (prefix != NULL) ? strlen(prefix) : 0U;
  uint32_t    start;
  AT_Result_t result = AT_TIMEOUT;

  if ((answer != NULL) && (size > 0U))
  {
    answer[0] = '\0';
  }

  /* Les octets deja recus (messages non sollicites) sont oublies */
  USART2_FlushRx();
  s_line_len = 0U;

  USART2_SendString(cmd);
  USART2_SendString("\r\n");

  start = Tick_Get();
  while ((result == AT_TIMEOUT) && (Tick_Elapsed(start) < timeout_ms))
  {
    if (AT_ReadLine() != 0U)
    {
      if (strcmp(s_line, "OK") == 0)
      {
        result = AT_OK;
      }
      else if ((strcmp(s_line, "ERROR") == 0) || (strcmp(s_line, "FAIL") == 0))
      {
        result = AT_ERROR;
      }
      else
      {
        /* Ligne d'information : gardee pour le diagnostic ("+CWJAP:2"...) */
        AT_CopyBounded(AT_LastLine, s_line, sizeof(AT_LastLine));
        if (strncmp(s_line, "busy", 4U) == 0)
        {
          result = AT_ERROR;                /* "busy p..." : commande refusee */
        }
        else if ((prefix_len > 0U) && (answer != NULL) &&
                 (strncmp(s_line, prefix, prefix_len) == 0))
        {
          AT_CopyBounded(answer, s_line, size);
        }
        else
        {
          /* echo, "WIFI CONNECTED", "+MQTTCONNECTED:..." : ignores */
        }
      }
    }
  }

  if (result != AT_OK)
  {
    AT_CopyBounded(AT_LastFailedCmd, cmd, sizeof(AT_LastFailedCmd));
  }
  return result;
}

AT_Result_t AT_Command(const char *cmd, uint32_t timeout_ms)
{
  return AT_Query(cmd, NULL, NULL, 0U, timeout_ms);
}

/*============================================================================*/
/* Construction des commandes avec parametres                                 */
/*============================================================================*/
static void Cmd_AppendChar(char c)
{
  if (s_cmd_len < (AT_CMD_SIZE - 1U))
  {
    s_cmd[s_cmd_len] = c;
    s_cmd_len++;
    s_cmd[s_cmd_len] = '\0';
  }
  else
  {
    s_cmd_overflow = 1U;                    /* commande trop longue : non envoyee */
  }
}

static void Cmd_Append(const char *text)
{
  while (*text != '\0')
  {
    Cmd_AppendChar(*text);
    text++;
  }
}

static void Cmd_Start(const char *text)
{
  s_cmd_len = 0U;
  s_cmd_overflow = 0U;
  s_cmd[0] = '\0';
  Cmd_Append(text);
}

/* Parametre chaine : entre guillemets, avec echappement de , " et \ */
static void Cmd_AppendString(const char *text)
{
  Cmd_AppendChar('"');
  while (*text != '\0')
  {
    if ((*text == ',') || (*text == '"') || (*text == '\\'))
    {
      Cmd_AppendChar('\\');
    }
    Cmd_AppendChar(*text);
    text++;
  }
  Cmd_AppendChar('"');
}

static void Cmd_AppendUint(uint32_t value)
{
  char digits[11];

  (void)Fmt_Uint(digits, value);
  Cmd_Append(digits);
}

static AT_Result_t Cmd_Send(uint32_t timeout_ms)
{
  if (s_cmd_overflow != 0U)
  {
    return AT_ERROR;
  }
  return AT_Command(s_cmd, timeout_ms);
}

/*============================================================================*/
/* ESP32 : synchronisation, Wi-Fi, MQTT                                       */
/*============================================================================*/
#if (ESP_FORCE_NO_FLOW_CONTROL != 0)
/* AT+UART_CUR=115200,8,1,0,0 : 8 bits, 1 bit de stop, sans parite, sans
 * controle de flux (reglage non enregistre en flash). La reponse est
 * ignoree. Le firmware de l'ESP32-S3 n'a pas de controle de flux materiel :
 * la commande est sans effet, mais sans danger.                           */
static void ESP_DisableFlowControl(void)
{
  Cmd_Start("AT+UART_CUR=");
  Cmd_AppendUint(USART_BAUDRATE);
  Cmd_Append(",8,1,0,0");
  (void)Cmd_Send(AT_UART_CUR_TIMEOUT_MS);
}

/* Attente puis oubli des reponses tardives (ex. le "OK" d'un AT+UART_CUR
 * emis apres coup), pour ne pas les prendre pour la reponse a la commande
 * suivante.                                                                */
static void ESP_Drain(void)
{
  Delay_ms(AT_DRAIN_MS);
  USART2_FlushRx();
  s_line_len = 0U;
}
#endif

uint8_t ESP_Sync(void)
{
  uint32_t    i;
  AT_Result_t res;

#if (ESP_FORCE_NO_FLOW_CONTROL != 0)
  ESP_DisableFlowControl();                 /* avant le premier AT */
#endif

  /* Au demarrage a froid, l'ESP32 met environ 1 s a etre pret ; apres un
   * Standby du STM32 il repond tout de suite. Le premier "AT" peut aussi
   * recevoir ERROR si des octets parasites sont restes dans son tampon. */
  for (i = 0U; i < AT_SYNC_ATTEMPTS; i++)
  {
    res = AT_Command("AT", AT_SYNC_TIMEOUT_MS);
    if (res == AT_OK)
    {
#if (ESP_FORCE_NO_FLOW_CONTROL != 0)
      ESP_Drain();
#endif
      (void)AT_Command("ATE0", AT_TIMEOUT_MS);   /* plus d'echo des commandes */
      return 1U;
    }
#if (ESP_FORCE_NO_FLOW_CONTROL != 0)
    if (res == AT_TIMEOUT)
    {
      ESP_DisableFlowControl();             /* AT sans reponse : a nouveau */
    }
#endif
  }
  return 0U;
}

uint8_t ESP_WaitReady(uint32_t timeout_ms)
{
  char     line[8];
  uint32_t start = Tick_Get();

  /* "ready" est envoye une seule fois, a la fin du demarrage : s'il a deja
   * ete emis (pendant le Standby du STM32), l'ESP32 repond a "AT". */
  do
  {
#if (ESP_FORCE_NO_FLOW_CONTROL != 0)
    ESP_DisableFlowControl();               /* reglage perdu au redemarrage */
#endif
    if (AT_Query("AT", "ready", line, sizeof(line), AT_SYNC_TIMEOUT_MS) == AT_OK)
    {
      return 1U;                            /* ESP32 deja demarre */
    }
    if (line[0] != '\0')
    {
      return 1U;                            /* "ready" : fin du demarrage */
    }
  } while (Tick_Elapsed(start) < timeout_ms);
  return 0U;
}

uint8_t ESP_WifiIsConnected(void)
{
  char        answer[48];
  AT_Result_t res;

  /* +CWSTATE:<state>,"<ssid>" ; state 2 = connecte avec une adresse IPv4 */
  res = AT_Query("AT+CWSTATE?", "+CWSTATE:", answer, sizeof(answer), AT_TIMEOUT_MS);
  if (res == AT_OK)
  {
    /* answer commence par "+CWSTATE:" (9 caracteres) s'il n'est pas vide */
    return ((answer[0] != '\0') && (answer[9] == '2')) ? 1U : 0U;
  }
  if (res == AT_ERROR)
  {
    /* Firmware sans AT+CWSTATE : une ligne +CWJAP: signifie connecte */
    res = AT_Query("AT+CWJAP?", "+CWJAP:", answer, sizeof(answer), AT_TIMEOUT_MS);
    return ((res == AT_OK) && (answer[0] != '\0')) ? 1U : 0U;
  }
  return 0U;
}

uint8_t ESP_WifiConnect(void)
{
  /* Mode station */
  if (AT_Command("AT+CWMODE=1", AT_TIMEOUT_MS) != AT_OK)
  {
    return 0U;
  }

  /* AT+CWJAP="ssid","mot de passe" : reponses "WIFI CONNECTED",
   * "WIFI GOT IP" puis "OK" ; en cas d'echec "+CWJAP:<code>" puis "ERROR"
   * (1 : delai depasse, 2 : mauvais mot de passe, 3 : point d'acces
   * introuvable, 4 : echec de connexion) */
  Cmd_Start("AT+CWJAP=");
  Cmd_AppendString(WIFI_SSID);
  Cmd_AppendChar(',');
  Cmd_AppendString(WIFI_PASSWORD);
  return (Cmd_Send(AT_WIFI_TIMEOUT_MS) == AT_OK) ? 1U : 0U;
}

uint8_t ESP_MqttIsConnected(void)
{
  char        answer[96];
  const char *comma;

  /* +MQTTCONN:<LinkID>,<state>,<scheme>,"<host>",<port>,"<path>",<reconnect>
   * state : 0 non initialise, 1 MQTTUSERCFG fait, 2 MQTTCONNCFG fait,
   *         3 deconnecte, 4 connecte, 5 connecte sans abonnement,
   *         6 connecte avec abonnements */
  if (AT_Query("AT+MQTTCONN?", "+MQTTCONN:", answer, sizeof(answer), AT_TIMEOUT_MS) != AT_OK)
  {
    return 0U;
  }
  comma = strchr(answer, ',');
  if (comma == NULL)
  {
    return 0U;
  }
  return ((comma[1] >= '4') && (comma[1] <= '6')) ? 1U : 0U;
}

uint8_t ESP_MqttConnect(void)
{
  /* Liberation d'une ancienne connexion (repond ERROR s'il n'y en a pas) */
  (void)AT_Command("AT+MQTTCLEAN=0", AT_TIMEOUT_MS);

  /* AT+MQTTUSERCFG=0,1,"client_id","username","password",0,0,""
   * LinkID = 0, scheme = 1 (MQTT sur TCP), pas de certificat, pas de path */
  Cmd_Start("AT+MQTTUSERCFG=0,1,");
  Cmd_AppendString(MQTT_CLIENT_ID);
  Cmd_AppendChar(',');
  Cmd_AppendString(MQTT_USERNAME);
  Cmd_AppendChar(',');
  Cmd_AppendString(MQTT_PASSWORD);
  Cmd_Append(",0,0,\"\"");
  if (Cmd_Send(AT_TIMEOUT_MS) != AT_OK)
  {
    return 0U;
  }

  /* AT+MQTTCONN=0,"broker",1883,0 : reconnect = 0, la reconnexion est
   * verifiee par le noeud central a chaque cycle */
  Cmd_Start("AT+MQTTCONN=0,");
  Cmd_AppendString(MQTT_BROKER);
  Cmd_AppendChar(',');
  Cmd_AppendUint(MQTT_PORT);
  Cmd_Append(",0");
  return (Cmd_Send(AT_MQTT_TIMEOUT_MS) == AT_OK) ? 1U : 0U;
}

ESP_State_t ESP_CheckConnection(void)
{
  if (ESP_Sync() == 0U)
  {
    return ESP_NO_ANSWER;
  }
  if (ESP_WifiIsConnected() == 0U)
  {
    if (ESP_WifiConnect() == 0U)
    {
      return ESP_WIFI_FAILED;
    }
  }
  if (ESP_MqttIsConnected() == 0U)
  {
    if (ESP_MqttConnect() == 0U)
    {
      return ESP_MQTT_FAILED;
    }
  }
  return ESP_CONNECTED;
}

uint8_t ESP_ModemSleep(void)
{
  /* AT+SLEEP=1 : Wi-Fi modem sleep (mode station, connecte au point d'acces).
   * L'ESP32 repart en mode actif apres chaque redemarrage. */
  return (AT_Command("AT+SLEEP=1", AT_TIMEOUT_MS) == AT_OK) ? 1U : 0U;
}

uint8_t ESP_DeepSleep(uint32_t duration_ms)
{
  /* AT+GSLP=<ms> : reponses "<ms>" puis "OK", puis deep sleep ; a la fin du
   * delai, l'ESP32 redemarre et envoie "ready" */
  Cmd_Start("AT+GSLP=");
  Cmd_AppendUint(duration_ms);
  return (Cmd_Send(AT_TIMEOUT_MS) == AT_OK) ? 1U : 0U;
}

uint8_t ESP_MqttPublish(const char *topic, const char *payload)
{
  /* AT+MQTTPUB=0,"topic","payload",qos,retain -> "OK" */
  Cmd_Start("AT+MQTTPUB=0,");
  Cmd_AppendString(topic);
  Cmd_AppendChar(',');
  Cmd_AppendString(payload);
  Cmd_AppendChar(',');
  Cmd_AppendUint(MQTT_QOS);
  Cmd_AppendChar(',');
  Cmd_AppendUint(MQTT_RETAIN);
  return (Cmd_Send(AT_PUBLISH_TIMEOUT_MS) == AT_OK) ? 1U : 0U;
}
