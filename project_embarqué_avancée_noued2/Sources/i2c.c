/**
  ******************************************************************************
  * @file    i2c.c
  * @brief   I2C1 maitre, par scrutation avec timeouts. Fichier commun au
  *          noeud central (LCD) et au noeud 2 (DS1621). Broches dans
  *          config.h : SCL = PB8, SDA = PB7.
  *          Sequence d'emission du manuel de reference (RM0090) :
  *          START -> SB (EV5) -> adresse -> ADDR (EV6) -> TXE (EV8) ...
  *          -> BTF (EV8_2) -> STOP.
  *          Reception apres START repete (I2C1_WriteRead) : sequences du
  *          RM0090 pour 1 octet (ACK = 0 avant d'effacer ADDR, puis STOP)
  *          et pour 2 octets (ACK = 0, POS = 1, attente de BTF, STOP).
  *          CR1 n'est jamais ecrit tant qu'un bit START ou STOP attend
  *          d'etre remis a 0 par le materiel (note du registre I2C_CR1).
  ******************************************************************************
  */

#include <stddef.h>
#include "i2c.h"
#include "gpio.h"
#include "systick.h"

/* Pause d'environ 5 us a 16 MHz (generation manuelle d'impulsions SCL) */
static void I2C1_ShortDelay(void)
{
  volatile uint32_t n;

  for (n = 0U; n < 20U; n++)
  {
  }
}

/* Deblocage du bus : si un esclave maintient SDA a 0 (reset du STM32 au
 * milieu d'un transfert), jusqu'a 9 impulsions sur SCL lui font terminer
 * son octet, puis une condition STOP libere le bus. SCL et SDA sont pilotees
 * en sorties open-drain le temps de l'operation, sans tirage interne : les
 * pull-ups externes remontent les lignes (5 V sur le module LCD du noeud
 * central, 3 V pour le DS1621 du noeud 2).                                 */
static void I2C1_BusRecovery(void)
{
  uint32_t scl = 1UL << I2C_PIN_SCL;
  uint32_t sda = 1UL << I2C_PIN_SDA;
  uint32_t i;

  I2C_GPIO->BSRR   = scl | sda;                                   /* niveau haut (relache) */
  I2C_GPIO->OTYPER |= scl | sda;                                  /* open-drain            */
  I2C_GPIO->PUPDR  &= ~((3UL << (2U * I2C_PIN_SCL)) | (3UL << (2U * I2C_PIN_SDA)));   /* 00 : sans tirage */
  I2C_GPIO->MODER   = (I2C_GPIO->MODER & ~((3UL << (2U * I2C_PIN_SCL)) | (3UL << (2U * I2C_PIN_SDA))))
                    | (1UL << (2U * I2C_PIN_SCL)) | (1UL << (2U * I2C_PIN_SDA));   /* 01 : sortie */
  I2C1_ShortDelay();

  for (i = 0U; i < 9U; i++)
  {
    if ((I2C_GPIO->IDR & sda) != 0U)
    {
      break;                                /* SDA libere */
    }
    I2C_GPIO->BSRR = scl << 16;             /* SCL = 0 */
    I2C1_ShortDelay();
    I2C_GPIO->BSRR = scl;                   /* SCL = 1 */
    I2C1_ShortDelay();
  }

  /* Condition STOP : SDA passe de 0 a 1 pendant que SCL est a 1 */
  I2C_GPIO->BSRR = scl << 16;
  I2C1_ShortDelay();
  I2C_GPIO->BSRR = sda << 16;
  I2C1_ShortDelay();
  I2C_GPIO->BSRR = scl;
  I2C1_ShortDelay();
  I2C_GPIO->BSRR = sda;
  I2C1_ShortDelay();
}

/* Reset logiciel et configuration du peripherique I2C1 (100 kHz) */
static void I2C1_Configure(void)
{
  I2C1->CR1 = I2C_CR1_SWRST;                /* reset logiciel : efface un BUSY bloque */
  I2C1->CR1 = 0U;
  I2C1->CR2 = I2C_FREQ_MHZ;                 /* FREQ = 16 : PCLK1 = 16 MHz            */
  I2C1->CCR = I2C_CCR_VALUE;                /* F/S = 0 (standard), CCR = 80 : 100 kHz */
  I2C1->TRISE = I2C_TRISE_VALUE;            /* temps de montee max 1000 ns : 17       */
  I2C1->CR1 = I2C_CR1_PE;                   /* activation du peripherique            */
}

/* Fin d'un transfert en erreur : STOP, effacement des drapeaux d'erreur et,
 * apres un timeout, reset logiciel du peripherique.                        */
static int I2C1_Fail(int error)
{
  I2C1->CR1 |= I2C_CR1_STOP;
  /* Drapeaux rc_w0 : ecrire 0 sur AF, BERR et ARLO les efface, ecrire 1
   * sur les autres bits est sans effet */
  I2C1->SR1 = ~(I2C_SR1_AF | I2C_SR1_BERR | I2C_SR1_ARLO);
  if (error == I2C_ERR_TIMEOUT)
  {
    I2C1_Configure();
  }
  return error;
}

/* Attente d'un des bits 'flags' de SR1 ; renvoie le contenu de SR1, ou 0
 * en cas de timeout.                                                       */
static uint32_t I2C1_WaitSr1(uint32_t flags, uint32_t start)
{
  uint32_t sr1;

  do
  {
    sr1 = I2C1->SR1;
    if ((sr1 & flags) != 0U)
    {
      return sr1;
    }
  } while (Tick_Elapsed(start) <= I2C_TIMEOUT_MS);
  return 0U;
}

void I2C1_Init(void)
{
  /* 1. Horloges du port B (AHB1) et d'I2C1 (APB1) */
  RCC->AHB1ENR |= I2C_GPIO_CLK;
  RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
  (void)RCC->APB1ENR;                       /* delai apres activation d'horloge (errata) */

  /* 2. Liberation du bus si un esclave est reste bloque */
  I2C1_BusRecovery();

  /* 3. SCL = PB8, SDA = PB7 (config.h) : AF4, open-drain, sans tirage
   *    interne. Sur le noeud central, les pull-ups du module LCD (PCF8574)
   *    vont au 5 V : sur une broche FT, les tirages internes doivent etre
   *    desactives au-dela de VDD + 0,3 V (datasheet, "I/O static
   *    characteristics"). */
  GPIO_ConfigAF(I2C_GPIO, I2C_PIN_SCL, I2C_AF, GPIO_OPEN_DRAIN, GPIO_NO_PULL);
  GPIO_ConfigAF(I2C_GPIO, I2C_PIN_SDA, I2C_AF, GPIO_OPEN_DRAIN, GPIO_NO_PULL);

  /* 4. Peripherique I2C1 a 100 kHz */
  I2C1_Configure();
}

int I2C1_Write(uint8_t addr, const uint8_t *data, uint32_t len)
{
  uint32_t start = Tick_Get();
  uint32_t sr1;
  uint32_t i;

  /* 1. Bus libre (BUSY = 0) */
  while ((I2C1->SR2 & I2C_SR2_BUSY) != 0U)
  {
    if (Tick_Elapsed(start) > I2C_TIMEOUT_MS)
    {
      I2C1_Configure();
      return I2C_ERR_BUSY;
    }
  }

  /* 2. Condition START, puis SB = 1 (EV5) */
  I2C1->CR1 |= I2C_CR1_START;
  if (I2C1_WaitSr1(I2C_SR1_SB, start) == 0U)
  {
    return I2C1_Fail(I2C_ERR_TIMEOUT);
  }

  /* 3. Adresse + bit W (0) ; ADDR = 1 si l'esclave acquitte (EV6), AF = 1 sinon */
  I2C1->DR = (uint32_t)addr << 1;
  sr1 = I2C1_WaitSr1(I2C_SR1_ADDR | I2C_SR1_AF, start);
  if (sr1 == 0U)
  {
    return I2C1_Fail(I2C_ERR_TIMEOUT);
  }
  if ((sr1 & I2C_SR1_AF) != 0U)
  {
    return I2C1_Fail(I2C_ERR_NACK);
  }
  (void)I2C1->SR1;                          /* lecture de SR1 puis de SR2 : efface ADDR */
  (void)I2C1->SR2;

  /* 4. Donnees : un octet chaque fois que DR est vide (TXE, EV8) */
  for (i = 0U; i < len; i++)
  {
    sr1 = I2C1_WaitSr1(I2C_SR1_TXE | I2C_SR1_AF, start);
    if (sr1 == 0U)
    {
      return I2C1_Fail(I2C_ERR_TIMEOUT);
    }
    if ((sr1 & I2C_SR1_AF) != 0U)
    {
      return I2C1_Fail(I2C_ERR_NACK);
    }
    I2C1->DR = data[i];
  }

  /* 5. Fin du dernier octet (BTF, EV8_2), puis condition STOP */
  if (len > 0U)
  {
    sr1 = I2C1_WaitSr1(I2C_SR1_BTF | I2C_SR1_AF, start);
    if (sr1 == 0U)
    {
      return I2C1_Fail(I2C_ERR_TIMEOUT);
    }
    if ((sr1 & I2C_SR1_AF) != 0U)
    {
      return I2C1_Fail(I2C_ERR_NACK);
    }
  }
  I2C1->CR1 |= I2C_CR1_STOP;
  return I2C_OK;
}

uint8_t I2C1_Probe(uint8_t addr)
{
  return (I2C1_Write(addr, NULL, 0U) == I2C_OK) ? 1U : 0U;
}

int I2C1_WriteRead(uint8_t addr, const uint8_t *wdata, uint32_t wlen,
                   uint8_t *rdata, uint32_t rlen)
{
  uint32_t start = Tick_Get();
  uint32_t sr1;
  uint32_t primask;
  uint32_t i;

  if ((wlen == 0U) || (rlen == 0U) || (rlen > 2U))
  {
    return I2C_ERR_PARAM;
  }

  /* 1. Bus libre (BUSY = 0) : la condition STOP du transfert precedent est
   *    terminee et le bit STOP est retombe, CR1 peut etre ecrit */
  while ((I2C1->SR2 & I2C_SR2_BUSY) != 0U)
  {
    if (Tick_Elapsed(start) > I2C_TIMEOUT_MS)
    {
      I2C1_Configure();
      return I2C_ERR_BUSY;
    }
  }
  I2C1->CR1 &= ~(I2C_CR1_POS | I2C_CR1_ACK);  /* etat de depart de la reception */

  /* 2. Phase d'ecriture : START (EV5), adresse + W (EV6), octets (EV8) */
  I2C1->CR1 |= I2C_CR1_START;
  if (I2C1_WaitSr1(I2C_SR1_SB, start) == 0U)
  {
    return I2C1_Fail(I2C_ERR_TIMEOUT);
  }
  I2C1->DR = (uint32_t)addr << 1;
  sr1 = I2C1_WaitSr1(I2C_SR1_ADDR | I2C_SR1_AF, start);
  if (sr1 == 0U)
  {
    return I2C1_Fail(I2C_ERR_TIMEOUT);
  }
  if ((sr1 & I2C_SR1_AF) != 0U)
  {
    return I2C1_Fail(I2C_ERR_NACK);
  }
  (void)I2C1->SR1;                          /* lecture de SR1 puis de SR2 : efface ADDR */
  (void)I2C1->SR2;

  for (i = 0U; i < wlen; i++)
  {
    sr1 = I2C1_WaitSr1(I2C_SR1_TXE | I2C_SR1_AF, start);
    if (sr1 == 0U)
    {
      return I2C1_Fail(I2C_ERR_TIMEOUT);
    }
    if ((sr1 & I2C_SR1_AF) != 0U)
    {
      return I2C1_Fail(I2C_ERR_NACK);
    }
    I2C1->DR = wdata[i];
  }

  /* Dernier octet emis et acquitte (BTF) avant le START repete */
  sr1 = I2C1_WaitSr1(I2C_SR1_BTF | I2C_SR1_AF, start);
  if (sr1 == 0U)
  {
    return I2C1_Fail(I2C_ERR_TIMEOUT);
  }
  if ((sr1 & I2C_SR1_AF) != 0U)
  {
    return I2C1_Fail(I2C_ERR_NACK);
  }

  /* 3. START repete (EV5), adresse + R, attente de ADDR (EV6) */
  I2C1->CR1 |= I2C_CR1_START;
  if (I2C1_WaitSr1(I2C_SR1_SB, start) == 0U)
  {
    return I2C1_Fail(I2C_ERR_TIMEOUT);
  }
  I2C1->DR = ((uint32_t)addr << 1) | 1U;
  sr1 = I2C1_WaitSr1(I2C_SR1_ADDR | I2C_SR1_AF, start);
  if (sr1 == 0U)
  {
    return I2C1_Fail(I2C_ERR_TIMEOUT);
  }
  if ((sr1 & I2C_SR1_AF) != 0U)
  {
    return I2C1_Fail(I2C_ERR_NACK);
  }

  if (rlen == 1U)
  {
    /* 4a. Un octet (EV6_1) : ACK = 0 avant d'effacer ADDR (non-acquittement
     *     de l'octet), puis STOP aussitot apres. Les interruptions sont
     *     masquees entre les deux : la sequence doit se terminer avant la
     *     fin de la reception de l'octet. */
    I2C1->CR1 &= ~I2C_CR1_ACK;
    primask = __get_PRIMASK();
    __disable_irq();
    (void)I2C1->SR1;                        /* efface ADDR */
    (void)I2C1->SR2;
    I2C1->CR1 |= I2C_CR1_STOP;
    __set_PRIMASK(primask);

    if (I2C1_WaitSr1(I2C_SR1_RXNE, start) == 0U)
    {
      return I2C1_Fail(I2C_ERR_TIMEOUT);
    }
    rdata[0] = (uint8_t)I2C1->DR;
  }
  else
  {
    /* 4b. Deux octets (RM0090, reception de 2 octets) : ACK = 0 et
     *     POS = 1 (le non-acquittement portera sur le 2e octet), effacement
     *     de ADDR, attente de BTF (octet 1 dans DR, octet 2 dans le registre
     *     a decalage, SCL maintenue basse), STOP, puis lecture des 2 octets */
    I2C1->CR1 &= ~I2C_CR1_ACK;
    I2C1->CR1 |= I2C_CR1_POS;
    (void)I2C1->SR1;                        /* efface ADDR */
    (void)I2C1->SR2;

    if (I2C1_WaitSr1(I2C_SR1_BTF, start) == 0U)
    {
      return I2C1_Fail(I2C_ERR_TIMEOUT);
    }
    I2C1->CR1 |= I2C_CR1_STOP;
    rdata[0] = (uint8_t)I2C1->DR;
    rdata[1] = (uint8_t)I2C1->DR;
  }

  /* 5. Fin de la condition STOP (bit STOP remis a 0 par le materiel) avant
   *    d'ecrire CR1 : sinon, risque d'une seconde demande de STOP (RM0090,
   *    note du registre I2C_CR1). Puis POS remis a 0 : laisse a 1, il
   *    fausserait une lecture d'un octet qui suivrait. */
  while ((I2C1->CR1 & I2C_CR1_STOP) != 0U)
  {
    if (Tick_Elapsed(start) > I2C_TIMEOUT_MS)
    {
      return I2C1_Fail(I2C_ERR_TIMEOUT);    /* reset logiciel : POS remis a 0 */
    }
  }
  I2C1->CR1 &= ~I2C_CR1_POS;
  return I2C_OK;
}
