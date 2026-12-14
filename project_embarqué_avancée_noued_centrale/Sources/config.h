/**
  ******************************************************************************
  * @file    config.h
  * @brief   Noeud central : tous les parametres du firmware regroupes ici
  *          (reseau, horloges, broches, priorites, CAN, I2C, LCD, ESP32, MQTT,
  *          Backup SRAM, RTC et Standby).
  *          Les identifiants et filtres CAN, communs aux 3 noeuds, sont dans
  *          can_protocol.h.
  ******************************************************************************
  */

#ifndef CONFIG_H
#define CONFIG_H

#include "stm32f4xx.h"

/*============================================================================*/
/* A RENSEIGNER avant la mise en service                                      */
/*============================================================================*/
/* Reseau Wi-Fi (box 4G) */
#define WIFI_SSID               "VOTRE_SSID"          /* a renseigner avant compilation */
#define WIFI_PASSWORD           "VOTRE_MOT_DE_PASSE"  /* a renseigner avant compilation */

/* Broker Mosquitto : adresse IP (ou nom d'hote) et port */
#define MQTT_BROKER             "192.168.x.x"         /* a renseigner avant compilation */
#define MQTT_PORT               1883U
#define MQTT_CLIENT_ID          "noeud_central"
#define MQTT_USERNAME           ""      /* vide : broker sans authentification */
#define MQTT_PASSWORD           ""

/* Topics du sujet (V1, V2, V3, Temp) : identiques a ceux des noeuds
 * "mqtt in" de Node-RED */
#define MQTT_TOPIC_V1           "V1"
#define MQTT_TOPIC_V2           "V2"
#define MQTT_TOPIC_V3           "V3"
#define MQTT_TOPIC_TEMP         "Temp"

/* Mettre a 0 une fois le Wi-Fi et le broker renseignes : tant qu'il vaut 1,
 * un avertissement le rappelle a chaque compilation (esp_at.c).            */
#define CONFIG_NETWORK_TO_FILL  1

/*============================================================================*/
/* Format des valeurs publiees en MQTT                                        */
/*============================================================================*/
#define MQTT_QOS                0U
/* 1 : le broker garde la derniere valeur de chaque topic (retain) */
#define MQTT_RETAIN             1U
/* Tensions : 0 -> en mV ("3300") ; 1 -> en V avec 3 decimales ("3.300").
 * Temperature : en degres avec une decimale ("25.5", "-0.5").              */
#define MQTT_VOLTAGE_IN_VOLTS   0
/* Valeur invalide : 0 -> rien n'est publie ; 1 -> MQTT_INVALID_TEXT publie */
#define MQTT_PUBLISH_INVALID    0
#define MQTT_INVALID_TEXT       "--"

/*============================================================================*/
/* Cycle et basse consommation                                                */
/*============================================================================*/
/* 1 : Standby entre deux cycles (fonctionnement reel).
 * 0 : simple attente (debogage : la sonde ST-Link reste connectee).        */
#define USE_STANDBY             1
/* 1 : le firmware met a 1 le bit DBG_STANDBY de DBGMCU_CR (debogage AVEC
 *     le Standby, consommation plus elevee en Standby).
 * 0 : bit laisse tel quel. Keil le met deja a 1 a chaque session de
 *     debogage (DebugConfig\...dbgconf : DbgMCU_CR = 0x00000007) ; il
 *     n'est remis a 0 que par une coupure d'alimentation.                  */
#define DEBUG_STANDBY           0
/* Duree du Standby (ou de l'attente) entre deux cycles */
#define CYCLE_PERIOD_S          30U

/* Veille de l'ESP32 en fin de cycle (apres la publication) :
 *   0 : pas de veille
 *   1 : modem sleep (AT+SLEEP=1) : radio coupee entre les balises du point
 *       d'acces, connexions Wi-Fi et MQTT conservees (mode station connecte)
 *   2 : deep sleep (AT+GSLP) : l'ESP32 s'arrete puis redemarre seul ; au
 *       cycle suivant, attente de "ready" puis nouvelles connexions Wi-Fi
 *       et MQTT                                                             */
#define ESP_SLEEP_MODE          1
/* Mode 2 : l'ESP32 se reveille ESP_WAKE_ADVANCE_MS avant la fin du cycle
 * pour etre pret (et deja reconnecte au Wi-Fi) au reveil du noeud central. */
#define ESP_WAKE_ADVANCE_MS     5000U
#define ESP_DEEP_SLEEP_MS       ((CYCLE_PERIOD_S * 1000U) - ESP_WAKE_ADVANCE_MS)
/* Mode 2 : attente maximale de "ready" au cycle suivant. Couvre un Standby
 * du noeud central plus court que prevu (LSI jusqu'a 47 kHz : 30 s -> 20 s). */
#define ESP_READY_TIMEOUT_MS    10000U

/*============================================================================*/
/* Horloges                                                                   */
/*============================================================================*/
/* SYSCLK = HSI 16 MHz sans PLL ; AHB, APB1 et APB2 non divises :
 * HCLK = PCLK1 = PCLK2 = 16 MHz ; Flash a 0 wait state.                     */
#define HSI_FREQ_HZ             16000000UL

/* SysTick : une interruption par ms. LOAD = 16 000 000 / 1000 - 1 = 15999   */
#define SYSTICK_FREQ_HZ         1000UL
#define SYSTICK_RELOAD          ((HSI_FREQ_HZ / SYSTICK_FREQ_HZ) - 1UL)

/*============================================================================*/
/* Priorites des interruptions (0 = la plus haute, 15 = la plus basse)        */
/*============================================================================*/
#define PRIO_USART2             1U      /* un octet toutes les 87 us a 115200 bauds */
#define PRIO_CAN1_RX0           2U
#define PRIO_SYSTICK            3U

/*============================================================================*/
/* CAN1 : PD0 = CAN1_RX, PD1 = CAN1_TX (AF9), transceiver MCP2551             */
/*============================================================================*/
#define CAN_GPIO                GPIOD
#define CAN_GPIO_CLK            RCC_AHB1ENR_GPIODEN
#define CAN_PIN_RX              0U
#define CAN_PIN_TX              1U
#define CAN_AF                  9U
/* Sortie CAN1_TX : 0 = push-pull (3,3 V) ; 1 = open-drain, avec une
 * resistance de 4,7 kOhm entre PD1 et le 5 V du MCP2551 (PD1 tolere 5 V).
 * Le MCP2551 demande VIH >= 3,5 V sur TXD : passer a 1 si le bus reste
 * en erreur alors que le cablage est bon.                                   */
#define CAN_TX_OPEN_DRAIN       0
/* Pull-up interne sur PD0 (CAN1_RX) : 0 en fonctionnement, car le MCP2551
 * sort environ 5 V sur RXD et une broche FT ne doit pas avoir de tirage
 * interne au-dela de VDD + 0,3 V. 1 seulement pour les essais sans
 * transceiver (PD0 maintenue au niveau recessif).                           */
#define CAN_RX_PULLUP           0

/* 500 kbit/s avec PCLK1 = 16 MHz : tq = 2 / 16 MHz = 125 ns ;
 * 1 bit = 1 (SYNC) + 11 (BS1) + 4 (BS2) = 16 tq = 2 us ; echantillonnage a
 * 12/16 = 75 % (marge pour l'imprecision du HSI) ; SJW = 4 tq.
 * Champs de CAN_BTR = valeur - 1 : BRP = 1, TS1 = 10, TS2 = 3, SJW = 3.     */
#define CAN_PRESCALER           2U
#define CAN_BS1_TQ              11U
#define CAN_BS2_TQ              4U
#define CAN_SJW_TQ              4U

/* Mode de CAN1 (bits SILM et LBKM de CAN_BTR) :
 *   0UL                           : normal (fonctionnement reel)
 *   (CAN_BTR_SILM | CAN_BTR_LBKM) : silent loopback, carte seule sans bus  */
#define CAN_OPERATING_MODE      0UL

#define CAN_FILTER_BANK         0U      /* banc de filtre utilise (0 a 13 pour CAN1) */
#define CAN_RX_QUEUE_SIZE       8U      /* trames recues en attente de lecture */

#define CAN_INIT_TIMEOUT_MS     50U     /* entree / sortie du mode initialisation */
#define CAN_RESPONSE_TIMEOUT_MS 100U    /* attente d'une reponse V1, V2 ou V3     */
#define CAN_TEMP_RESPONSE_TIMEOUT_MS 100U   /* attente de la reponse Temp (le noeud 2
                                           renvoie la derniere conversion du DS1621) */
#define CAN_MAX_ATTEMPTS        3U      /* envois d'une commande avant abandon    */

/* Autotest au demarrage (1 = actif) : en silent loopback, une trame 0x6A0
 * doit arriver dans le FIFO0 avec ses donnees et une trame 0x58C doit etre
 * rejetee par le filtre ; CAN1 est ensuite reinitialise dans le mode
 * CAN_OPERATING_MODE. Resultat dans App_Diag.can_selftest.                 */
#define CAN_SELFTEST            0
#define CAN_SELFTEST_TIMEOUT_MS 10U     /* attente de chaque trame de l'autotest */

/*============================================================================*/
/* I2C1 : PB8 = SCL, PB7 = SDA (AF4, open-drain) -> PCF8574 -> LCD 16x2       */
/*============================================================================*/
/* Definitions identiques au noeud 2 (i2c.c est commun aux deux projets).
 * SCL sur PB8 et non sur PB6 : PB6 (SCL) et PB9 (SDA) forment le bus I2C du
 * DAC audio CS43L22 de la Discovery, alimente en 3 V, dont les entrees ne
 * supportent pas le 5 V des pull-ups du module LCD. PB7 et PB8 sont des
 * broches FT, configurees sans tirage interne (i2c.c).                      */
#define I2C_GPIO                GPIOB
#define I2C_GPIO_CLK            RCC_AHB1ENR_GPIOBEN
#define I2C_PIN_SCL             8U
#define I2C_PIN_SDA             7U
#define I2C_AF                  4U

/* Mode standard 100 kHz avec PCLK1 = 16 MHz :
 * FREQ = 16 ; CCR = 16 MHz / (2 x 100 kHz) = 80 ;
 * TRISE = 1000 ns / 62,5 ns + 1 = 17                                        */
#define I2C_FREQ_MHZ            16U
#define I2C_CCR_VALUE           80U
#define I2C_TRISE_VALUE         17U
#define I2C_TIMEOUT_MS          10U

/* Adresse 7 bits du PCF8574 : 0x27 (PCF8574) ou 0x3F (PCF8574A).
 * Les deux adresses sont essayees a chaque demarrage, dans cet ordre.      */
#define LCD_ADDR_1              0x27U
#define LCD_ADDR_2              0x3FU

/* Brochage PCF8574 -> LCD : P0 = RS, P1 = RW, P2 = E, P3 = retroeclairage,
 * P4 a P7 = D4 a D7 (mode 4 bits)                                           */
#define LCD_BIT_RS              0x01U
#define LCD_BIT_RW              0x02U
#define LCD_BIT_E               0x04U
#define LCD_BIT_BACKLIGHT       0x08U

/*============================================================================*/
/* USART2 -> ESP32-S3 (firmware Arduino compatible ESP-AT)                    */
/*============================================================================*/
/* PA2 = USART2_TX -> GPIO18 (RX de l'ESP32-S3)
 * PA3 = USART2_RX <- GPIO17 (TX de l'ESP32-S3), AF7, masse commune
 * 115200 bauds 8N1, sans controle de flux                                   */
#define USART_GPIO              GPIOA
#define USART_GPIO_CLK          RCC_AHB1ENR_GPIOAEN
#define USART_PIN_TX            2U
#define USART_PIN_RX            3U
#define USART_AF                7U

/* 115200 bauds, 8N1, OVER8 = 0 : USARTDIV = 16 MHz / (16 x 115200) = 8,68
 * mantisse 8, fraction 0,68 x 16 = 11 -> BRR = 0x8B (115108 bauds, -0,08 %) */
#define USART_BAUDRATE          115200U
#define USART_BRR_VALUE         0x8BU
#define USART_RX_BUFFER_SIZE    512U    /* tampon circulaire de reception */

/* Le firmware de l'ESP32-S3 n'a pas de controle de flux materiel.
 * 1 : AT+UART_CUR=115200,8,1,0,0 (sans controle de flux) est envoye avant
 * le premier AT, puis a nouveau si AT ne repond pas. Sans effet avec ce
 * firmware, mais sans danger : la valeur 1 peut rester.                    */
#define ESP_FORCE_NO_FLOW_CONTROL 1

/* Delais des commandes AT (ms) */
#define AT_TIMEOUT_MS           2000U   /* commande simple                         */
#define AT_UART_CUR_TIMEOUT_MS  100U    /* AT+UART_CUR (reponse ignoree)           */
#define AT_DRAIN_MS             20U     /* attente des reponses tardives a ignorer */
#define AT_SYNC_TIMEOUT_MS      500U    /* "AT" de synchronisation                 */
#define AT_SYNC_ATTEMPTS        10U     /* l'ESP32 peut encore demarrer : 10 x 0,5 s */
#define AT_WIFI_TIMEOUT_MS      20000U  /* AT+CWJAP : 15 s cote ESP-AT + marge      */
#define AT_MQTT_TIMEOUT_MS      20000U  /* AT+MQTTCONN : 15 s cote ESP-AT + marge   */
#define AT_PUBLISH_TIMEOUT_MS   5000U   /* AT+MQTTPUB                              */
#define AT_PUBLISH_ATTEMPTS     2U

/*============================================================================*/
/* Backup SRAM                                                                */
/*============================================================================*/
#define BACKUP_MAGIC            0x4E43454EUL    /* marqueur de validite */
#define BACKUP_TIMEOUT_MS       1000U           /* attente de BRR (valeur du HAL ST) */

/*============================================================================*/
/* RTC sur LSI (pas de quartz LSE sur la Discovery)                           */
/*============================================================================*/
/* LSI ~32 kHz (imprecis) : ck_spre = 32 000 / ((127 + 1) x (249 + 1)) = 1 Hz */
#define RTC_PREDIV_A            127U
#define RTC_PREDIV_S            249U
/* Wakeup timer sur ck_spre (WUCKSEL = 10x) : periode = (WUTR + 1) s.
 * WUTR = 30 - 1 = 29 -> 30 s                                                */
#define RTC_WUTR_VALUE          (CYCLE_PERIOD_S - 1U)
#define RTC_TIMEOUT_MS          100U            /* LSIRDY, INITF, WUTWF */

#endif /* CONFIG_H */
