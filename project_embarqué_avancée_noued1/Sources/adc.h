/**
  ******************************************************************************
  * @file    adc.h
  * @brief   ADC1 12 bits par registres : mesure de V1, V2, V3 (PA1, PA2,
  *          PA3) et de VDDA grace a la reference interne VREFINT (canal 17)
  *          et a sa calibration d'usine. Conversions declenchees par
  *          logiciel, moyenne de ADC_SAMPLES echantillons, sans float.
  ******************************************************************************
  */

#ifndef ADC_H
#define ADC_H

#include "config.h"

/* Horloges, broches en mode analogique, ADCCLK = PCLK2 / 2, 12 bits,
 * 144 cycles d'echantillonnage. L'ADC reste arrete (ADC1_PowerOn).         */
void ADC1_Init(void);

/* Mise en marche (ADON, TSVREFE) puis attente de stabilisation ;
 * arret avant le sommeil.                                                   */
void ADC1_PowerOn(void);
void ADC1_PowerOff(void);

/* Moyenne de ADC_SAMPLES conversions du canal 'channel' : valeur brute
 * 0 a 4095. L'ADC doit etre en marche.                                      */
uint16_t ADC1_ReadAverage(uint32_t channel);

/* VDDA en mV, calcule avec VREFINT et VREFINT_CAL. 'from_cal' vaut 1 si la
 * calibration a ete utilisee, 0 si VDDA_MV (valeur de secours) est renvoye. */
uint16_t ADC1_MeasureVdda(uint8_t *from_cal);

/* Conversion d'une valeur brute en mV : V = VDDA x brut / 4095 (arrondi). */
uint16_t ADC1_ToMillivolts(uint16_t raw, uint16_t vdda_mv);

#endif /* ADC_H */
