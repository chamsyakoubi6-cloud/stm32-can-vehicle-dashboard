/**
  ******************************************************************************
  * @file    lcd.c
  * @brief   Afficheur LCD 16x2 (HD44780) en mode 4 bits via un PCF8574.
  *
  *          Chaque octet ecrit dans le PCF8574 fixe ses 8 sorties :
  *            P0 = RS, P1 = RW, P2 = E, P3 = retroeclairage, P4..P7 = D4..D7.
  *          Un quartet est transmis au HD44780 par 3 ecritures : donnees et
  *          RS stables, E = 1, puis E = 0 (le HD44780 lit sur le front
  *          descendant de E). A 100 kHz, une ecriture I2C dure 90 us :
  *          largeur de E et temps d'execution des commandes (37 us) sont
  *          donc respectes sans delai supplementaire.
  ******************************************************************************
  */

#include "lcd.h"
#include "i2c.h"
#include "systick.h"

/* Commandes HD44780 */
#define LCD_CMD_CLEAR           0x01U   /* effacement, curseur en haut a gauche (1,52 ms) */
#define LCD_CMD_ENTRY_MODE      0x06U   /* curseur incremente, pas de decalage */
#define LCD_CMD_DISPLAY_OFF     0x08U
#define LCD_CMD_DISPLAY_ON      0x0CU   /* afficheur allume, curseur invisible */
#define LCD_CMD_FUNCTION_SET    0x28U   /* interface 4 bits, 2 lignes, 5x8 points */
#define LCD_CMD_DDRAM_ADDR      0x80U   /* + adresse : ligne 1 = 0x00, ligne 2 = 0x40 */

static uint8_t s_addr = 0U;             /* adresse 7 bits du PCF8574, 0 = absent */

/* Recherche du PCF8574 aux deux adresses possibles */
static uint8_t LCD_Detect(void)
{
  if (I2C1_Probe(LCD_ADDR_1) != 0U)
  {
    s_addr = LCD_ADDR_1;
  }
  else if (I2C1_Probe(LCD_ADDR_2) != 0U)
  {
    s_addr = LCD_ADDR_2;
  }
  else
  {
    s_addr = 0U;
  }
  return s_addr;
}

/* Envoi d'un quartet seul (phase d'initialisation, RS = 0) */
static int LCD_WriteNibble(uint8_t nibble)
{
  uint8_t out = (uint8_t)(((uint32_t)nibble << 4) | LCD_BIT_BACKLIGHT);   /* RW = 0 : ecriture */
  uint8_t buf[3];

  buf[0] = out;                             /* donnees stables         */
  buf[1] = out | LCD_BIT_E;                 /* E = 1                   */
  buf[2] = out;                             /* E = 0 : lecture du quartet */
  return (I2C1_Write(s_addr, buf, 3U) == I2C_OK) ? LCD_OK : LCD_ERR_I2C;
}

/* Envoi d'un octet en deux quartets (poids fort d'abord) dans une seule
 * transaction I2C. rs = 0 : commande, rs = 1 : caractere.                  */
static int LCD_WriteByte(uint8_t value, uint8_t rs)
{
  uint8_t ctrl = LCD_BIT_BACKLIGHT | ((rs != 0U) ? LCD_BIT_RS : 0U);
  uint8_t high = (uint8_t)((value & 0xF0U) | ctrl);
  uint8_t low  = (uint8_t)(((uint8_t)(value << 4)) | ctrl);
  uint8_t buf[5];

  if (s_addr == 0U)
  {
    return LCD_ERR_ABSENT;
  }
  buf[0] = high;                            /* RS et donnees stables avant E */
  buf[1] = high | LCD_BIT_E;
  buf[2] = high;                            /* front descendant : D7..D4 */
  buf[3] = low | LCD_BIT_E;
  buf[4] = low;                             /* front descendant : D3..D0 */
  return (I2C1_Write(s_addr, buf, 5U) == I2C_OK) ? LCD_OK : LCD_ERR_I2C;
}

/* Commande (RS = 0) */
static int LCD_Command(uint8_t cmd)
{
  return LCD_WriteByte(cmd, 0U);
}

int LCD_Init(void)
{
  int err = LCD_OK;

  if (LCD_Detect() == 0U)
  {
    return LCD_ERR_ABSENT;
  }

  /* Sequence d'initialisation par instructions (datasheet HD44780,
   * interface 4 bits) : 3 x "8 bits" puis passage en 4 bits */
  Delay_ms(50U);                            /* > 40 ms apres la mise sous tension */
  err |= LCD_WriteNibble(0x3U);
  Delay_ms(5U);                             /* > 4,1 ms */
  err |= LCD_WriteNibble(0x3U);
  Delay_ms(1U);                             /* > 100 us */
  err |= LCD_WriteNibble(0x3U);
  Delay_ms(1U);
  err |= LCD_WriteNibble(0x2U);             /* interface 4 bits */
  Delay_ms(1U);

  err |= LCD_Command(LCD_CMD_FUNCTION_SET); /* 4 bits, 2 lignes, 5x8 */
  err |= LCD_Command(LCD_CMD_DISPLAY_OFF);
  err |= LCD_Command(LCD_CMD_CLEAR);
  Delay_ms(2U);
  err |= LCD_Command(LCD_CMD_ENTRY_MODE);
  err |= LCD_Command(LCD_CMD_DISPLAY_ON);

  return (err == LCD_OK) ? LCD_OK : LCD_ERR_I2C;
}

int LCD_WriteLine(uint8_t line, const char *text)
{
  uint32_t col;
  int      err;

  /* Curseur au debut de la ligne (adresse DDRAM 0x00 ou 0x40) */
  err = LCD_Command((uint8_t)(LCD_CMD_DDRAM_ADDR | ((line != 0U) ? 0x40U : 0x00U)));

  /* 16 caracteres : le texte, puis des espaces pour effacer la fin de la
   * ligne precedente (pas de LCD_Clear, donc pas de clignotement) */
  for (col = 0U; (col < LCD_COLUMNS) && (err == LCD_OK); col++)
  {
    uint8_t c = (uint8_t)' ';

    if (*text != '\0')
    {
      c = (uint8_t)*text;
      text++;
    }
    err = LCD_WriteByte(c, 1U);
  }
  return err;
}

int LCD_Clear(void)
{
  int err = LCD_Command(LCD_CMD_CLEAR);

  Delay_ms(2U);                             /* 1,52 ms d'execution */
  return err;
}

uint8_t LCD_Address(void)
{
  return s_addr;
}
