/**
  ******************************************************************************
  * @file    usart.c
  * @brief   USART2 vers l'ESP32 : 115200 bauds 8N1 (PA2 = TX, PA3 = RX).
  ******************************************************************************
  */

#include "usart.h"
#include "gpio.h"

/* Tampon circulaire de reception, rempli par USART2_IRQHandler */
static volatile uint8_t  s_rx_buf[USART_RX_BUFFER_SIZE];
static volatile uint16_t s_rx_head = 0U;    /* prochaine case ecrite (interruption) */
static volatile uint16_t s_rx_tail = 0U;    /* prochaine case lue (programme)       */
static volatile uint32_t s_rx_lost = 0U;

void USART2_Init(void)
{
  /* 1. Horloges du port A (AHB1) et d'USART2 (APB1) */
  RCC->AHB1ENR |= USART_GPIO_CLK;
  RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
  (void)RCC->APB1ENR;                       /* delai apres activation d'horloge (errata) */

  /* 2. PA2 = TX, PA3 = RX en AF7 ; pull-up sur RX : ligne au repos (1) si
   *    l'ESP32 n'est pas branche */
  GPIO_ConfigAF(USART_GPIO, USART_PIN_TX, USART_AF, GPIO_PUSH_PULL, GPIO_NO_PULL);
  GPIO_ConfigAF(USART_GPIO, USART_PIN_RX, USART_AF, GPIO_PUSH_PULL, GPIO_PULL_UP);

  /* 3. Format : USART arrete pendant la configuration ; M = 0 (8 bits),
   *    PCE = 0 (pas de parite), OVER8 = 0 ; STOP = 00 (1 bit de stop) ;
   *    pas de controle de flux materiel */
  USART2->CR1 = 0U;
  USART2->CR2 = 0U;
  USART2->CR3 = 0U;
  USART2->BRR = USART_BRR_VALUE;            /* 0x8B : 115200 bauds a 16 MHz */

  /* 4. Tampon vide, puis activation : UE, TE, RE et interruption RXNE */
  s_rx_head = 0U;
  s_rx_tail = 0U;
  USART2->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE;
  NVIC_SetPriority(USART2_IRQn, PRIO_USART2);
  NVIC_EnableIRQ(USART2_IRQn);
}

void USART2_SendByte(uint8_t c)
{
  while ((USART2->SR & USART_SR_TXE) == 0U)  /* registre de donnees vide */
  {
  }
  USART2->DR = c;
}

void USART2_SendString(const char *s)
{
  while (*s != '\0')
  {
    USART2_SendByte((uint8_t)*s);
    s++;
  }
}

uint8_t USART2_ReadByte(uint8_t *c)
{
  if (s_rx_tail == s_rx_head)
  {
    return 0U;                              /* tampon vide */
  }
  *c = s_rx_buf[s_rx_tail];
  s_rx_tail = (uint16_t)((s_rx_tail + 1U) % USART_RX_BUFFER_SIZE);
  return 1U;
}

void USART2_FlushRx(void)
{
  s_rx_tail = s_rx_head;
}

uint32_t USART2_LostBytes(void)
{
  return s_rx_lost;
}

/* Handler du fichier startup_stm32f407xx.s : octet recu (RXNE) ou
 * debordement (ORE). La lecture de SR puis de DR efface RXNE, ORE, NE, FE. */
void USART2_IRQHandler(void)
{
  uint32_t sr = USART2->SR;

  if ((sr & (USART_SR_RXNE | USART_SR_ORE)) != 0U)
  {
    uint8_t  c    = (uint8_t)USART2->DR;
    uint16_t next = (uint16_t)((s_rx_head + 1U) % USART_RX_BUFFER_SIZE);

    if (next != s_rx_tail)
    {
      s_rx_buf[s_rx_head] = c;
      s_rx_head = next;
    }
    else
    {
      s_rx_lost++;                          /* tampon plein */
    }
    if ((sr & USART_SR_ORE) != 0U)
    {
      s_rx_lost++;                          /* un octet ecrase dans le registre */
    }
  }
}
