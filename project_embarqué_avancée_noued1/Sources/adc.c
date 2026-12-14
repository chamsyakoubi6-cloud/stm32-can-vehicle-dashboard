/**
  ******************************************************************************
  * @file    adc.c
  * @brief   ADC1 12 bits par registres : V1, V2, V3 et VDDA (VREFINT).
  *
  *          Sur la Discovery, le STM32 est alimente sous environ 3 V et non
  *          3,3 V : la pleine echelle de l'ADC (VREF+ = VDDA) est donc
  *          mesuree a chaque commande. VREFINT (~1,21 V, stable) est
  *          convertie, puis comparee a VREFINT_CAL, sa conversion en usine
  *          sous VDDA = 3,3 V :  VDDA = 3300 mV x VREFINT_CAL / VREFINT.
  ******************************************************************************
  */

#include "adc.h"

/* Calibration d'usine de VREFINT (16 bits en memoire systeme) */
#define VREFINT_CAL             (*(const volatile uint16_t *)VREFINT_CAL_ADDR)

/* Pleine echelle 12 bits */
#define ADC_FULL_SCALE          4095U

/* Attente active courte (~60 us a 16 MHz), sans SysTick */
static void ADC1_ShortDelay(void)
{
  volatile uint32_t n;

  for (n = 0U; n < ADC_STARTUP_LOOPS; n++)
  {
  }
}

/* Temps d'echantillonnage d'un canal : SMPR2 pour les canaux 0 a 9,
 * SMPR1 pour les canaux 10 a 18 (3 bits par canal) */
static void ADC1_SetSampleTime(uint32_t channel)
{
  if (channel < 10U)
  {
    ADC1->SMPR2 = (ADC1->SMPR2 & ~(7UL << (3U * channel)))
                | ((uint32_t)ADC_SAMPLE_TIME << (3U * channel));
  }
  else
  {
    ADC1->SMPR1 = (ADC1->SMPR1 & ~(7UL << (3U * (channel - 10U))))
                | ((uint32_t)ADC_SAMPLE_TIME << (3U * (channel - 10U)));
  }
}

void ADC1_Init(void)
{
  uint32_t analog = (3UL << (2U * ADC_PIN_V1)) | (3UL << (2U * ADC_PIN_V2))
                  | (3UL << (2U * ADC_PIN_V3));

  /* 1. Horloges du port A (AHB1) et de l'ADC1 (APB2) */
  RCC->AHB1ENR |= ADC_GPIO_CLK;
  RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
  (void)RCC->APB2ENR;                       /* delai apres activation d'horloge (errata) */

  /* 2. PA1, PA2, PA3 en mode analogique (MODER = 11), sans pull-up ni
   *    pull-down (le tirage fausserait la mesure du potentiometre) */
  ADC_GPIO->PUPDR &= ~analog;
  ADC_GPIO->MODER |= analog;

  /* 3. ADCCLK = PCLK2 / 2 = 8 MHz (ADCPRE = 00, max 36 MHz) */
  ADC->CCR = (ADC->CCR & ~ADC_CCR_ADCPRE) | ((uint32_t)ADC_PRESCALER << ADC_CCR_ADCPRE_Pos);

  /* 4. 12 bits (RES = 00), pas de mode scan ni d'interruption ; conversion
   *    unique (CONT = 0), alignement a droite, ADC arrete (ADON = 0) */
  ADC1->CR1 = 0U;
  ADC1->CR2 = 0U;

  /* 5. 144 cycles d'echantillonnage (18 us a 8 MHz) sur V1, V2, V3 et
   *    VREFINT (au moins 10 us exiges pour VREFINT) */
  ADC1_SetSampleTime(ADC_CHANNEL_V1);
  ADC1_SetSampleTime(ADC_CHANNEL_V2);
  ADC1_SetSampleTime(ADC_CHANNEL_V3);
  ADC1_SetSampleTime(ADC_CHANNEL_VREFINT);

  /* 6. Sequence reguliere d'une seule conversion (L = 0) */
  ADC1->SQR1 = 0U;
}

void ADC1_PowerOn(void)
{
  ADC->CCR  |= ADC_CCR_TSVREFE;             /* VREFINT (et capteur de temperature) actives */
  ADC1->CR2 |= ADC_CR2_ADON;                /* ADC en marche */
  ADC1_ShortDelay();                        /* stabilisation de l'ADC et de VREFINT */
}

void ADC1_PowerOff(void)
{
  ADC1->CR2 &= ~ADC_CR2_ADON;
  ADC->CCR  &= ~ADC_CCR_TSVREFE;
}

uint16_t ADC1_ReadAverage(uint32_t channel)
{
  uint32_t sum = 0U;
  uint32_t i;
  uint32_t guard;

  ADC1->SQR3 = channel;                     /* SQ1 : canal a convertir */

  for (i = 0U; i < ADC_SAMPLES; i++)
  {
    ADC1->CR2 |= ADC_CR2_SWSTART;           /* declenchement logiciel */
    guard = ADC_EOC_TIMEOUT_LOOPS;
    while (((ADC1->SR & ADC_SR_EOC) == 0U) && (guard > 0U))
    {
      guard--;                              /* fin de conversion attendue en ~20 us */
    }
    sum += ADC1->DR & 0x0FFFUL;             /* lecture de DR : efface EOC */
  }
  return (uint16_t)((sum + (ADC_SAMPLES / 2U)) / ADC_SAMPLES);
}

uint16_t ADC1_MeasureVdda(uint8_t *from_cal)
{
  uint32_t cal = VREFINT_CAL;               /* VREFINT converti en usine sous 3,3 V */
  uint32_t raw = ADC1_ReadAverage(ADC_CHANNEL_VREFINT);
  uint32_t vdda;

  if ((cal >= VREFINT_CAL_MIN) && (cal <= VREFINT_CAL_MAX) && (raw > 0U))
  {
    /* VDDA = 3300 mV x VREFINT_CAL / VREFINT mesure, arrondi */
    vdda = ((VREFINT_CAL_VDDA_MV * cal) + (raw / 2U)) / raw;
    if ((vdda >= VDDA_MIN_MV) && (vdda <= VDDA_MAX_MV))
    {
      *from_cal = 1U;
      return (uint16_t)vdda;
    }
  }

  *from_cal = 0U;                           /* calibration absente ou incoherente */
  return VDDA_MV;
}

uint16_t ADC1_ToMillivolts(uint16_t raw, uint16_t vdda_mv)
{
  /* V = VDDA x brut / 4095, arrondi (au plus 3600 x 4095 : tient sur 32 bits) */
  return (uint16_t)((((uint32_t)vdda_mv * raw) + (ADC_FULL_SCALE / 2U)) / ADC_FULL_SCALE);
}
