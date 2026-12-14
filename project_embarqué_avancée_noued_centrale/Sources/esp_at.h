/**
  ******************************************************************************
  * @file    esp_at.h
  * @brief   Pilotage de l'ESP32-S3 par commandes AT sur USART2 : Wi-Fi
  *          station et client MQTT. Firmware Arduino compatible ESP-AT
  *          (esp32s3_at_firmware.ino), sans controle de flux materiel.
  *          Liaison : PA2 -> GPIO18 (RX), PA3 <- GPIO17 (TX), 115200 8N1.
  *          Syntaxe des commandes : celle d'ESP-AT
  *          (AT+UART_CUR, AT+CWMODE, AT+CWJAP, AT+CWSTATE, AT+MQTTUSERCFG,
  *          AT+MQTTCONN, AT+MQTTPUB, AT+MQTTCLEAN, AT+SLEEP, AT+GSLP).
  *          Version du firmware : AT+GMR.
  ******************************************************************************
  */

#ifndef ESP_AT_H
#define ESP_AT_H

#include "config.h"

/* Resultat d'une commande AT */
typedef enum
{
  AT_OK = 0,            /* ligne "OK" recue                              */
  AT_ERROR,             /* "ERROR", "FAIL" ou "busy p..." recu           */
  AT_TIMEOUT            /* pas de reponse finale dans le delai           */
} AT_Result_t;

/* Etat de la liaison apres ESP_CheckConnection() */
typedef enum
{
  ESP_CONNECTED = 0,    /* Wi-Fi et broker MQTT connectes                */
  ESP_NO_ANSWER,        /* l'ESP32 ne repond pas a "AT"                  */
  ESP_WIFI_FAILED,      /* connexion au point d'acces impossible         */
  ESP_MQTT_FAILED       /* connexion au broker impossible                */
} ESP_State_t;

/* Diagnostic (fenetre Watch de Keil) :
 *   AT_LastLine      : derniere ligne d'information recue (hors OK/ERROR),
 *                      ex. "+CWJAP:2" = mauvais mot de passe Wi-Fi
 *   AT_LastFailedCmd : derniere commande terminee par ERROR ou timeout    */
extern char AT_LastLine[64];
extern char AT_LastFailedCmd[48];

/* USART2 et analyseur de reponses.                                          */
void ESP_Init(void);

/* Envoie 'cmd' (sans "\r\n") et attend la reponse finale pendant au plus
 * timeout_ms. Les autres lignes (echo, "WIFI CONNECTED", "+MQTTCONNECTED"..)
 * sont ignorees.                                                            */
AT_Result_t AT_Command(const char *cmd, uint32_t timeout_ms);

/* Comme AT_Command, et copie dans 'answer' (taille 'size') la ligne qui
 * commence par 'prefix' (ex. "+CWSTATE:").                                  */
AT_Result_t AT_Query(const char *cmd, const char *prefix,
                     char *answer, uint32_t size, uint32_t timeout_ms);

/* "AT" jusqu'a obtenir OK (l'ESP32 peut encore demarrer), puis "ATE0".
 * Avec ESP_FORCE_NO_FLOW_CONTROL, AT+UART_CUR=115200,8,1,0,0 est envoye
 * avant le premier AT, puis a nouveau si AT ne repond pas.                 */
uint8_t ESP_Sync(void);

/* Sortie de deep sleep : attend la ligne "ready" ou une reponse OK a "AT",
 * pendant au plus timeout_ms. Renvoie 1 si l'ESP32 est pret.               */
uint8_t ESP_WaitReady(uint32_t timeout_ms);

/* Veille de l'ESP32 en fin de cycle :
 *   ESP_ModemSleep : AT+SLEEP=1 (Wi-Fi conserve, mode station connecte)
 *   ESP_DeepSleep  : AT+GSLP=duration_ms (redemarrage a la fin du delai)  */
uint8_t ESP_ModemSleep(void);
uint8_t ESP_DeepSleep(uint32_t duration_ms);

/* Wi-Fi : AT+CWSTATE? (etat 2 = connecte avec adresse IP) ;
 * connexion : AT+CWMODE=1 puis AT+CWJAP="ssid","mot de passe".             */
uint8_t ESP_WifiIsConnected(void);
uint8_t ESP_WifiConnect(void);

/* MQTT : AT+MQTTCONN? (etat 4 a 6 = connecte) ;
 * connexion : AT+MQTTCLEAN, AT+MQTTUSERCFG puis AT+MQTTCONN.               */
uint8_t ESP_MqttIsConnected(void);
uint8_t ESP_MqttConnect(void);

/* Verification de l'ESP32, du Wi-Fi puis du broker, avec reconnexion si
 * besoin (a appeler a chaque cycle).                                        */
ESP_State_t ESP_CheckConnection(void);

/* AT+MQTTPUB=0,"topic","payload",qos,retain puis attente du OK.            */
uint8_t ESP_MqttPublish(const char *topic, const char *payload);

#endif /* ESP_AT_H */
