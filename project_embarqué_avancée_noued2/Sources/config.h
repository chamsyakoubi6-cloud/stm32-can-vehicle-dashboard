/**
  ******************************************************************************
  * @file    config.h
  * @brief   Noeud 2 : tous les parametres du firmware (modes de test,
  *          horloges, priorites, CAN, I2C, DS1621, basse consommation, LED).
  *          Les fichiers communs (clock, systick, gpio, can, can_protocol.h
  *          et i2c) utilisent les definitions de ce fichier, avec les memes
  *          valeurs que sur les autres noeuds.
  ******************************************************************************
  */

#ifndef CONFIG_H
#define CONFIG_H

#include "stm32f4xx.h"

/*============================================================================*/
/* Modes de fonctionnement et de test                                         */
/*============================================================================*/
/* 1 : mise en sommeil apres CAN_NODE_IDLE_MS sans commande (fonctionnement
 *     reel). 0 : toujours eveille (debogage).                               */
#define USE_SLEEP               1

/* 1 : LED verte PD12 allumee tant que le noeud est eveille */
#define USE_LEDS                1

/* 1 : diagnostic sans debogueur : LED rouge PD14 allumee apres une erreur
 *     et eteinte a la reponse suivante placee en emission. Erreurs : echec
 *     de CAN1_Init, de la mise en Sleep ou du reveil du controleur ; reponse
 *     sans boite d'emission libre ou abandonnee faute d'acquittement ;
 *     controleur error-passive ou bus-off ; DS1621 qui ne repond pas
 *     ou valeur incoherente. 0 : LED rouge inutilisee.     */
#define USE_ERROR_LED           0

/* 1 : test du DS1621 seul : lecture de la temperature toutes les
 *     NODE2_TEMP_TEST_PERIOD_MS (Node2_Diag), sans CAN ni sommeil.          */
#define NODE2_TEMP_TEST         0
#define NODE2_TEMP_TEST_PERIOD_MS 1000U

/* 1 : autotest au demarrage en silent loopback : une trame 0x590 doit
 *     arriver dans le FIFO0 par interruption et une trame 0x6A0 doit etre
 *     rejetee par le filtre. Resultat dans Node2_Diag.can_selftest.        */
#define CAN_SELFTEST            0
#define CAN_SELFTEST_TIMEOUT_MS 10U     /* attente de chaque trame de l'autotest */

/*============================================================================*/
/* Horloges (identiques aux autres noeuds)                                    */
/*============================================================================*/
/* SYSCLK = HSI 16 MHz sans PLL ; AHB, APB1 et APB2 non divises :
 * HCLK = PCLK1 = PCLK2 = 16 MHz ; Flash a 0 wait state.                     */
#define HSI_FREQ_HZ             16000000UL

/* SysTick : une interruption par ms. LOAD = 16 000 000 / 1000 - 1 = 15999   */
#define SYSTICK_FREQ_HZ         1000UL
#define SYSTICK_RELOAD          ((HSI_FREQ_HZ / SYSTICK_FREQ_HZ) - 1UL)

/*============================================================================*/
/* Priorites des interruptions (identiques aux autres noeuds)                 */
/*============================================================================*/
#define PRIO_CAN1_RX0           2U
#define PRIO_SYSTICK            3U

/*============================================================================*/
/* CAN1 : PD0 = CAN1_RX, PD1 = CAN1_TX (AF9), transceiver MCP2551             */
/* (valeurs identiques aux autres noeuds)                                     */
/*============================================================================*/
#define CAN_GPIO                GPIOD
#define CAN_GPIO_CLK            RCC_AHB1ENR_GPIODEN
#define CAN_GPIO_LPEN           RCC_AHB1LPENR_GPIODLPEN   /* horloge gardee en Sleep */
#define CAN_PIN_RX              0U
#define CAN_PIN_TX              1U
#define CAN_AF                  9U
/* Sortie CAN1_TX : 0 = push-pull (3,3 V) ; 1 = open-drain avec 4,7 kOhm
 * entre PD1 et le 5 V du MCP2551 (PD1 tolere 5 V)                          */
#define CAN_TX_OPEN_DRAIN       0
/* Pull-up interne sur PD0 (CAN1_RX) : 0 en fonctionnement, car le MCP2551
 * sort environ 5 V sur RXD et une broche FT ne doit pas avoir de tirage
 * interne au-dela de VDD + 0,3 V. 1 seulement pour les essais sans
 * transceiver (PD0 maintenue au niveau recessif).                           */
#define CAN_RX_PULLUP           0

/* 500 kbit/s avec PCLK1 = 16 MHz : prescaler 2, 1 + 11 + 4 = 16 tq = 2 us,
 * echantillonnage a 75 %, SJW = 4 tq. CAN_BTR = 0x033A0001.                */
#define CAN_PRESCALER           2U
#define CAN_BS1_TQ              11U
#define CAN_BS2_TQ              4U
#define CAN_SJW_TQ              4U

/* Mode de CAN1 (bits SILM et LBKM de CAN_BTR) : 0UL = normal */
#define CAN_OPERATING_MODE      0UL

#define CAN_FILTER_BANK         0U      /* banc de filtre utilise              */
#define CAN_RX_QUEUE_SIZE       8U      /* trames recues en attente de lecture */
#define CAN_INIT_TIMEOUT_MS     50U     /* entree / sortie du mode initialisation */

/* Delai d'attente du noeud central pour Temp : la reponse doit etre emise
 * avant (lecture I2C et emission prennent moins de 1 ms).                   */
#define CAN_TEMP_RESPONSE_TIMEOUT_MS 100U
/* Avant le sommeil : attente de la fin de l'emission en cours, puis abandon
 * (ABRQ) si la reponse n'est toujours pas acquittee.                        */
#define CAN_TX_DONE_TIMEOUT_MS  20U
/* Si CAN1_Init echoue (transceiver absent...), nouvel essai a cette periode */
#define CAN_INIT_RETRY_MS       1000U

/*============================================================================*/
/* I2C1 : PB8 = SCL, PB7 = SDA (AF4, open-drain, sans tirage interne)         */
/* (valeurs identiques au noeud central)                                      */
/*============================================================================*/
/* Definitions identiques au noeud central (i2c.c est commun aux deux
 * projets). PB6 (SCL) et PB9 (SDA), bus I2C du DAC audio CS43L22 de la
 * Discovery, ne sont pas utilisees : le bus du DS1621 en est separe.
 * Pull-ups externes de 4,7 kOhm vers le 3 V sur SCL et SDA.                */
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

/*============================================================================*/
/* DS1621 (datasheet Maxim / Analog Devices)                                  */
/*============================================================================*/
/* Adresse 7 bits 1001 A2 A1 A0 : A2 = A1 = A0 = 0 (a la masse) -> 0x48 */
#define DS1621_ADDR             0x48U
/* Duree d'une conversion tTC : 0,4 s typique, 1 s maximum */
#define DS1621_CONV_TIME_MS     1000U
/* Ecriture EEPROM (registre de configuration) : NVB = 1 pendant
 * l'ecriture. tWR = 10 ms typique, 50 ms maximum (tableau AC).              */
#define DS1621_NVB_TIMEOUT_MS   50U
/* Pendant l'attente de la premiere conversion, presence verifiee a cette
 * periode (lecture du registre de configuration).                           */
#define DS1621_POLL_MS          100U
/* Plage de mesure du DS1621 : -55 a +125 C, en demi-degres */
#define DS1621_TEMP_MIN_HALF    (-110)
#define DS1621_TEMP_MAX_HALF    250

/*============================================================================*/
/* LED                                                                        */
/*============================================================================*/
#define LED_GPIO                GPIOD
#define LED_GPIO_CLK            RCC_AHB1ENR_GPIODEN
#define LED_PIN                 12U     /* LD4 verte : noeud eveille */
#define LED_ERR_PIN             14U     /* LD5 rouge : erreur (USE_ERROR_LED) */

#endif /* CONFIG_H */
