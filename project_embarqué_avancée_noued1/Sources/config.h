/**
  ******************************************************************************
  * @file    config.h
  * @brief   Noeud 1 : tous les parametres du firmware (modes de test,
  *          horloges, priorites, CAN, ADC, basse consommation, LED).
  *          Les fichiers communs aux 3 noeuds (clock, systick, gpio, can,
  *          can_protocol.h) utilisent les definitions de ce fichier, avec
  *          les memes valeurs que sur le noeud central.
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
 *     controleur error-passive ou bus-off. 0 : LED rouge inutilisee.     */
#define USE_ERROR_LED           0

/* 1 : test de l'ADC seul : mesure en continu de V1, V2, V3 et VDDA
 *     (Node1_Diag), sans CAN ni sommeil.                                    */
#define NODE1_ADC_TEST          0
#define NODE1_ADC_TEST_PERIOD_MS 200U

/* 1 : autotest au demarrage en silent loopback : une trame 0x58C doit
 *     arriver dans le FIFO0 par interruption et une trame 0x6A0 doit etre
 *     rejetee par le filtre. Resultat dans Node1_Diag.can_selftest.        */
#define CAN_SELFTEST            0
#define CAN_SELFTEST_TIMEOUT_MS 10U     /* attente de chaque trame de l'autotest */

/*============================================================================*/
/* Horloges (identiques au noeud central)                                     */
/*============================================================================*/
/* SYSCLK = HSI 16 MHz sans PLL ; AHB, APB1 et APB2 non divises :
 * HCLK = PCLK1 = PCLK2 = 16 MHz ; Flash a 0 wait state.                     */
#define HSI_FREQ_HZ             16000000UL

/* SysTick : une interruption par ms. LOAD = 16 000 000 / 1000 - 1 = 15999   */
#define SYSTICK_FREQ_HZ         1000UL
#define SYSTICK_RELOAD          ((HSI_FREQ_HZ / SYSTICK_FREQ_HZ) - 1UL)

/*============================================================================*/
/* Priorites des interruptions (identiques au noeud central)                  */
/*============================================================================*/
#define PRIO_CAN1_RX0           2U
#define PRIO_SYSTICK            3U

/*============================================================================*/
/* CAN1 : PD0 = CAN1_RX, PD1 = CAN1_TX (AF9), transceiver MCP2551             */
/* (valeurs identiques au noeud central)                                      */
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

/* Delai d'attente du noeud central : la reponse doit etre emise avant
 * (mesure et emission prennent moins de 1 ms).                              */
#define CAN_RESPONSE_TIMEOUT_MS 100U
/* Avant le sommeil : attente de la fin de l'emission en cours, puis abandon
 * (ABRQ) si la reponse n'est toujours pas acquittee.                        */
#define CAN_TX_DONE_TIMEOUT_MS  20U
/* Si CAN1_Init echoue (transceiver absent...), nouvel essai a cette periode */
#define CAN_INIT_RETRY_MS       1000U

/*============================================================================*/
/* ADC1 : V1 = PA1 (ADC1_IN1), V2 = PA2 (ADC1_IN2), V3 = PA3 (ADC1_IN3)       */
/*============================================================================*/
/* Broches libres sur la Discovery (aucune fonction de carte), en mode
 * analogique. Potentiometres entre GND et 3V, jamais le 5 V.               */
#define ADC_GPIO                GPIOA
#define ADC_GPIO_CLK            RCC_AHB1ENR_GPIOAEN
#define ADC_PIN_V1              1U
#define ADC_PIN_V2              2U
#define ADC_PIN_V3              3U
#define ADC_CHANNEL_V1          1U
#define ADC_CHANNEL_V2          2U
#define ADC_CHANNEL_V3          3U
#define ADC_CHANNEL_VREFINT     17U     /* reference interne (bit TSVREFE) */

/* ADCCLK = PCLK2 / 2 = 8 MHz (ADCPRE = 00 dans ADC_CCR, max 36 MHz) */
#define ADC_PRESCALER           0U
/* Temps d'echantillonnage : SMP = 110 -> 144 cycles = 18 us a 8 MHz
 * (entrees a forte impedance ; VREFINT demande au moins 10 us)              */
#define ADC_SAMPLE_TIME         6U
/* Moyenne de 8 conversions 12 bits declenchees par logiciel :
 * 8 x (144 + 12) cycles = 156 us par mesure                                 */
#define ADC_SAMPLES             8U
#define ADC_EOC_TIMEOUT_LOOPS   10000U  /* garde d'attente de EOC (~20 us attendus) */
#define ADC_STARTUP_LOOPS       200U    /* ~60 us : tSTAB (3 us) et VREFINT (10 us) */

/* Calibration d'usine de VREFINT (datasheet STM32F407, et
 * stm32f4xx_ll_adc.h) : mesure brute a 30 C sous VDDA = 3,3 V, a l'adresse
 * 0x1FFF7A2A. VDDA = 3300 mV x VREFINT_CAL / VREFINT mesure.                */
#define VREFINT_CAL_ADDR        0x1FFF7A2AUL
#define VREFINT_CAL_VDDA_MV     3300U
#define VREFINT_CAL_MIN         1300U   /* valeurs plausibles (~1500 attendu) */
#define VREFINT_CAL_MAX         1700U
/* VDDA de secours (Discovery : environ 3 V) si la calibration est absente
 * ou si le resultat sort de [VDDA_MIN_MV, VDDA_MAX_MV]                       */
#define VDDA_MV                 3000U
#define VDDA_MIN_MV             1800U
#define VDDA_MAX_MV             3600U

/*============================================================================*/
/* LED                                                                        */
/*============================================================================*/
#define LED_GPIO                GPIOD
#define LED_GPIO_CLK            RCC_AHB1ENR_GPIODEN
#define LED_PIN                 12U     /* LD4 verte : noeud eveille */
#define LED_ERR_PIN             14U     /* LD5 rouge : erreur (USE_ERROR_LED) */

#endif /* CONFIG_H */
