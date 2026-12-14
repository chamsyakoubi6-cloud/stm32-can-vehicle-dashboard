# Nœud central — Supervision en ligne d'un tableau de bord de véhicule

Firmware du nœud central (STM32F407VG, carte STM32F4 Discovery, Keil µVision / Arm Compiler 6).
Accès registre uniquement (CMSIS `stm32f4xx.h`), sans HAL ni CubeMX.

Le nœud central interroge par CAN le **nœud 1** (tensions V1, V2, V3) et le **nœud 2**
(température DS1621). Il sauvegarde les 4 valeurs en Backup SRAM et les affiche sur un LCD 16x2 (HD44780 avec module I2C PCF8574).
Il les publie ensuite en MQTT par un ESP32-S3 (firmware Arduino compatible ESP-AT) : Wi-Fi → box 4G → broker Mosquitto → Node-RED.
Il passe enfin 30 s en Standby.

---

## 1. Cycle de fonctionnement

```
 reset (démarrage à froid ou sortie de Standby)
   │
   ▼
 STARTUP ── PWR, DBP, LSI, Backup SRAM, I2C1, LCD (réinitialisé à chaque reset, réveil compris),
   │         RTC (démarrage à froid), autotest CAN en silent loopback (si CAN_SELFTEST = 1), CAN1, USART2
   │
 READ_V1 ─► READ_V2 ─► READ_V3 ─► READ_TEMP     commande CAN → réponse (timeout, nouvelles tentatives, ABRQ)
   │
 SAVE ───── 4 valeurs + validité en Backup SRAM
   │
 DISPLAY ── LCD : "V1:xxxx V2:xxxx" / "V3:xxxx T:+xx.x"   ("--" si invalide)
   │
 CONNECT ── ESP32 : ("ready" si deep sleep), AT, état Wi-Fi (reconnexion), état MQTT (reconnexion)
   │            └─ échec : pas de publication ce cycle
 PUBLISH ── AT+MQTTPUB des valeurs valides, attente du OK de chacune
   │
 ESP_SLEEP ─ veille de l'ESP32 : AT+SLEEP=1 (modem sleep) ou AT+GSLP (deep sleep), selon ESP_SLEEP_MODE
   │
 STANDBY ── wakeup timer RTC 30 s, Standby  ──►  (le réveil est un reset)
```

La machine d'états est dans `app.c` (`App_Run`). Avec `USE_STANDBY = 0`, une attente de 30 s remplace le Standby
et le cycle repart de `READ_V1` sans reset.

Durée typique d'un cycle actif : < 1 s si tout répond. Au démarrage à froid, la connexion Wi-Fi peut prendre
5 à 15 s. Au pire, si aucun nœud CAN ne répond : 4 × 3 × 100 ms = 1,2 s.

---

## 2. Modules (`Sources/`)

| Fichier | Rôle |
|---|---|
| `main.c` | Horloge, SysTick, puis `App_Run()` |
| `config.h` | **Tous les paramètres** : réseau à renseigner, MQTT, Standby, horloges, broches, CAN, I2C, LCD, USART, RTC |
| `can_protocol.h` | Protocole CAN commun aux 3 nœuds : identifiants, filtres, codage des données |
| `app.c/.h` | Machine d'états du cycle, autotest CAN, diagnostic `App_Diag` |
| `clock.c/.h` | SYSCLK = HSI 16 MHz sans PLL, AHB/APB1/APB2 /1, Flash 0 WS |
| `systick.c/.h` | Base de temps 1 ms (rechargement 15999), délais, timeouts |
| `gpio.c/.h` | Configuration d'une broche en fonction alternative |
| `can.c/.h` | Pilote CAN1 réutilisable (filtre en paramètre), réception par interruption FIFO0 |
| `i2c.c/.h` | **Commun avec le nœud 2** — I2C1 maître 100 kHz, scrutation avec timeouts, déblocage du bus ; `I2C1_WriteRead` (écriture puis lecture avec START répété) sert au DS1621 du nœud 2 |
| `lcd.c/.h` | LCD HD44780 4 bits via PCF8574, détection de l'adresse 0x27 / 0x3F |
| `usart.c/.h` | USART2 115200 8N1, réception par interruption (tampon circulaire) |
| `esp_at.c/.h` | Commandes AT : lecture ligne par ligne, contrôle de flux, Wi-Fi, MQTT, publication, veille |
| `format.c/.h` | Conversion des valeurs en texte, sans `sprintf` ni float |
| `backup.c/.h` | Backup SRAM : marqueur, V1..V3, Temp, validité, compteur de cycles |
| `rtc.c/.h` | RTC sur LSI, wakeup timer 30 s |
| `power.c/.h` | PWR : DBP, LSI, détection SBF, entrée en Standby |

`i2c.c/.h` est une copie identique dans le projet du nœud 2, dont `config.h` reprend les mêmes définitions I2C
(broches, 100 kHz, délai maximal). Une modification de ces fichiers ou de ces définitions doit être reportée dans les
deux projets.

Handlers d'interruption (noms du `startup_stm32f407xx.s`) : `SysTick_Handler`, `CAN1_RX0_IRQHandler`, `USART2_IRQHandler`.
Le réveil RTC n'utilise pas d'interruption : la sortie de Standby est un reset.

Pas de float : tensions en mV (`uint16_t`), température en demi-degrés (`int16_t`, 51 = 25,5 °C).

---

## 3. Brochage

| Fonction | Broche STM32 | AF | Relié à |
|---|---|---|---|
| CAN1_RX | PD0 | AF9 | MCP2551 broche 4 (RXD) |
| CAN1_TX | PD1 | AF9 | MCP2551 broche 1 (TXD) |
| I2C1_SCL | PB8 | AF4 (open-drain) | module LCD, broche SCL |
| I2C1_SDA | PB7 | AF4 (open-drain) | module LCD, broche SDA |
| USART2_TX | PA2 | AF7 | ESP32-S3 GPIO18 (RX) |
| USART2_RX | PA3 | AF7 | ESP32-S3 GPIO17 (TX) |
| Masse | GND | — | GND MCP2551, module LCD, ESP32-S3 (masse commune) |

**MCP2551** (5 V) : broche 3 = VDD 5 V, 2 = VSS, 8 = Rs à la masse (mode high speed), 7 = CANH, 6 = CANL.
Le bus doit avoir une résistance de **120 Ω à chaque extrémité**, et seulement là.

**Modules MCP2551 tout faits** : beaucoup ont déjà une résistance de 120 Ω entre CANH et CANL, souvent mise en
service par un cavalier. Avec trois nœuds, **la retirer (cavalier ouvert) sur le module du milieu**, sinon le bus voit
trois 120 Ω en parallèle, soit 40 Ω au lieu de 60 Ω. Contrôle à l'ohmmètre entre CANH et CANL, toutes les cartes hors
tension : environ 60 Ω.

**LCD 16x2 (HD44780, 5 V) avec module I2C PCF8574 soudé au dos** : seules les 4 broches du module sont câblées.

| Broche du module | Relié à |
|---|---|
| GND | GND (masse commune) |
| VCC | 5 V |
| SDA | PB7 |
| SCL | PB8 |

- **PCF8574 → LCD** : P0 = RS, P1 = RW, P2 = E, P3 = rétroéclairage, P4 à P7 = D4 à D7 (mode 4 bits).
  L'adresse 0x27 (PCF8574T) ou 0x3F (PCF8574AT) est détectée automatiquement à chaque démarrage.
- **Contraste** : potentiomètre bleu au dos du module, à régler à l'essai.
- **Rétroéclairage** : cavalier au dos du module (2 broches, souvent marqué LED). Cavalier en place : rétroéclairage
  commandé par P3, allumé par le firmware. Cavalier retiré : rétroéclairage éteint.
- **Pull-ups** : le module a ses propres résistances de tirage sur SDA et SCL, vers son VCC, donc vers le 5 V. Il n'en
  faut pas d'autres (voir les remarques ci-dessous).

**ESP32-S3** : liaison série PA2 (USART2_TX) → GPIO18 (RX de l'ESP32-S3) et PA3 (USART2_RX) ← GPIO17 (TX de
l'ESP32-S3), masse commune, 115200 bauds 8N1, sans contrôle de flux. L'ESP32-S3 exécute le firmware Arduino
`esp32s3_at_firmware.ino` (voir § 6).

Remarques matérielles :
- PB7, PB8, PD0 et PD1 tolèrent le 5 V (broches FT), **à condition que leurs pull-ups et pull-downs internes soient
  désactivés** : la datasheet l'impose au-delà de VDD + 0,3 V (tableau « I/O static characteristics »). C'est le cas
  dans ce firmware, si bien qu'on peut relier directement le module LCD (pull-ups vers 5 V) et le MCP2551 (RXD à
  environ 5 V) :
  - PB7 et PB8 sont configurées sans tirage interne (`i2c.c`) ;
  - PD0 est sans tirage interne tant que `CAN_RX_PULLUP = 0` (valeur par défaut) ;
  - PD1 n'a jamais de tirage interne, même avec `CAN_TX_OPEN_DRAIN = 1` et son pull-up externe vers le 5 V.
- Le MCP2551 demande au moins 3,5 V sur TXD à l'état haut ; le STM32 sort 3,3 V. Cela fonctionne en général.
  En cas d'erreurs CAN avec un câblage correct, mettre `CAN_TX_OPEN_DRAIN` à 1 dans `config.h`
  et ajouter 4,7 kΩ entre PD1 et le 5 V.
- **SCL est sur PB8, et non sur PB6.** Sur la Discovery, PB6 (SCL) et PB9 (SDA) forment le bus I2C du DAC audio
  CS43L22 (adresse 0x4A). Ce composant est alimenté en 3 V, et ses entrées ne supportent pas le 5 V que les pull-ups
  du module LCD mettent sur le bus. Avec SDA sur PB7 et SCL sur PB8 :
  - le bus I2C du nœud central ne touche pas le CS43L22 ;
  - le 5 V n'arrive que sur des broches FT sans tirage interne.

  PB8 n'a aucune fonction sur la carte : la colonne « Board function » du tableau des broches de UM1472 est vide pour
  elle. Elle se trouve sur le connecteur P2, nom sérigraphié sur la carte. Le nœud 2 utilise les mêmes broches.
- Alimenter l'ESP32-S3 par son propre USB ou par du 5 V : les pics de courant du Wi-Fi (~500 mA)
  dépassent ce que fournit la sortie 3 V de la Discovery.

---

## 4. Horloges

- `SystemInit()` (`RTE/Device/STM32F407VGTx/system_stm32f4xx.c`) active seulement le FPU. Il ne touche pas au RCC,
  il n'y a donc **rien à modifier** : après un reset, le STM32 tourne déjà sur le HSI 16 MHz.
  `Clock_Init()` impose malgré tout explicitement cet état : HSI, prédiviseurs /1, PLL et HSE arrêtés, Flash 0 WS.
- Fréquences : SYSCLK = HCLK = PCLK1 = PCLK2 = 16 MHz.
- SysTick : `LOAD = 15999`, horloge HCLK, une interruption par milliseconde.

---

## 5. CAN

**Débit de 500 kbit/s** avec PCLK1 = 16 MHz :
- prescaler 2, d'où tq = 125 ns ;
- 1 + BS1 (11) + BS2 (4) = 16 tq = 2 µs, échantillonnage à 75 %, SJW = 4 ;
- valeur de `CAN_BTR` : `0x033A0001` (BRP = 1, TS1 = 10, TS2 = 3, SJW = 3).

**Options de `CAN_MCR`**, identiques sur les 3 cartes : ABOM = 1, AWUM = 1, NART = 0, TTCM = 0, RFLM = 0, TXFP = 0.

| Trame | ID | Contenu |
|---|---|---|
| Lire V1, V2, V3 (vers nœud 1) | 0x58C, 0x58D, 0x58E | données, DLC = 0 |
| Réservé (ne jamais utiliser) | 0x58F | passe les filtres des nœuds 1 et 2 |
| Lire Temp (vers nœud 2) | 0x590 | données, DLC = 0 |
| Réponses V1, V2, V3 | 0x6A0, 0x6A1, 0x6A2 | DLC = 2, mV, octet 0 = poids fort |
| Réponse Temp | 0x6A3 | DLC = 2, format DS1621 (octet 0 = entier signé, octet 1 = 0x80 si +0,5 °C) |

**Filtres** (banc 0, mode masque/ID, échelle 32 bits, IDE vérifié, RTR libre, vers le FIFO0) :

| Nœud | FR1 (ID) | FR2 (masque) | Accepte |
|---|---|---|---|
| Central | 0xD4000000 | 0xFF800004 | 0x6A0 à 0x6A3 |
| Nœud 1 | 0xB1800000 | 0xFF800004 | 0x58C à 0x58F |
| Nœud 2 | 0xB0000000 | 0xFC000004 | 0x580 à 0x59F (0x590, et les commandes du nœud 1 pour le réveil) |

**Requête d'une valeur** (`App_CanRequest`) :
1. Le nœud central envoie la commande et attend la réponse pendant `CAN_RESPONSE_TIMEOUT_MS` pour V1, V2 et V3,
   et pendant `CAN_TEMP_RESPONSE_TIMEOUT_MS` pour Temp (100 ms chacun par défaut).
2. S'il n'y a pas de réponse et que l'émission est encore en attente (aucun acquittement), il l'abandonne (ABRQ).
3. Il renvoie la commande, jusqu'à `CAN_MAX_ATTEMPTS` envois (3) ; sans réponse, la valeur est marquée invalide.

Un nœud endormi (Sleep + AWUM) se réveille sur la trame mais la perd. Si personne ne l'a acquittée, le contrôleur
du nœud central la retransmet seul (NART = 0).

Au début de chaque cycle, les deux nœuds dorment. La commande 0x58C n'est acquittée par personne et elle est
retransmise jusqu'à ce que les deux contrôleurs soient resynchronisés. Elle passe alors le filtre des deux nœuds et
réveille leurs deux processeurs par l'interruption de réception CAN1_RX0 (le nœud 2 l'ignore). Chaque nœud reste
ensuite éveillé au moins `CAN_NODE_IDLE_MS` (500 ms) : le nœud 2 est déjà éveillé quand 0x590 arrive. Avec un
filtre limité à 0x590, le nœud 2 recevait sa commande alors que le nœud 1, encore éveillé, l'acquittait, et la
température n'arrivait plus avec les nœuds en sommeil.

### Contraintes pour les nœuds 1 et 2 (à respecter dans leur firmware)
- Reprendre `can.c/.h`, `gpio.c/.h`, `systick.c/.h` et `can_protocol.h` sans modification. Seul change le filtre passé
  à `CAN1_Init()` : `CAN_FILTER_NODE1_FR1/FR2` pour le nœud 1, `CAN_FILTER_NODE2_FR1/FR2` pour le nœud 2.
- Répondre par une trame de données de DLC 2, en moins de `CAN_RESPONSE_TIMEOUT_MS` (nœud 1) ou de
  `CAN_TEMP_RESPONSE_TIMEOUT_MS` (nœud 2), soit 100 ms par défaut :
  - nœud 1 : `CAN_EncodeVoltage()` ;
  - nœud 2 : recopier les 2 octets lus dans le DS1621, ou utiliser `CAN_EncodeTemperature()`.
- **Nœud 2 : laisser le DS1621 en conversion continue** (bit 1SHOT = 0, commande Start Convert 0xEE envoyée une fois
  au démarrage) et renvoyer la dernière valeur lue. Une conversion lancée à la demande peut durer jusqu'à environ 1 s
  et dépasserait le délai d'attente.
- **Mise en sommeil par délai d'inactivité** : le nœud se rendort quand il n'a reçu aucune commande pendant
  `CAN_NODE_IDLE_MS` (500 ms, dans `can_protocol.h`), et ce délai est relancé à chaque commande reçue. Cette valeur
  dépasse `CAN_MAX_ATTEMPTS × CAN_RESPONSE_TIMEOUT_MS` (300 ms) et `CAN_TEMP_RESPONSE_TIMEOUT_MS` (100 ms) ;
  le nœud central refuse de compiler si ce n'est plus le cas. Ce délai est nécessaire parce que la trame qui réveille
  un nœud est perdue pour lui. Si l'autre nœud, déjà éveillé, l'acquitte, elle n'est pas retransmise : seule la
  nouvelle tentative du nœud central atteint le nœud visé, et il doit être encore éveillé à ce moment-là.

---

## 6. ESP32-S3 (firmware compatible ESP-AT) et MQTT

L'ESP32-S3 n'utilise pas le firmware ESP-AT d'Espressif, mais un firmware Arduino compatible ESP-AT :
`esp32s3_at_firmware.ino`, version `ESP32S3-AT-v2.0.0-STM32Bridge` (la version se lit avec `AT+GMR`).
Il accepte les commandes utilisées par le nœud central : `AT`, `ATE0`, `AT+UART_CUR`, `AT+CWMODE=1`, `AT+CWSTATE?`, `AT+CWJAP`,
`AT+MQTTUSERCFG`, `AT+MQTTCONN`, `AT+MQTTCONN?`, `AT+MQTTCLEAN`, `AT+MQTTPUB` (avec retain), `AT+SLEEP` et
`AT+GSLP`. La syntaxe reste celle de la documentation ESP-AT. Les commandes se terminent par `\r\n`. Dans les
chaînes, `,` `"` et `\` sont échappés par `\`.

À chaque cycle (`ESP_CheckConnection`) :
1. Si `ESP_FORCE_NO_FLOW_CONTROL = 1` (par défaut) : `AT+UART_CUR=115200,8,1,0,0` (sans contrôle de flux),
   réponse ignorée. Ce firmware n'a pas de contrôle de flux matériel : la commande est sans effet, mais sans
   danger.
2. `AT` jusqu'à obtenir `OK` (10 essais de 0,5 s ; `AT+UART_CUR` est renvoyé chaque fois que `AT` ne répond pas),
   puis `ATE0`.
3. `AT+CWSTATE?` : 2 = connecté avec IP. Le firmware ancien utilise `AT+CWJAP?` à la place.
   Sinon : `AT+CWMODE=1` puis `AT+CWJAP="ssid","mot de passe"` (20 s max).
4. `AT+MQTTCONN?` : états 4 à 6 = connecté. Sinon : `AT+MQTTCLEAN=0`,
   puis `AT+MQTTUSERCFG=0,1,"client_id","user","pass",0,0,""`, puis `AT+MQTTCONN=0,"broker",1883,0`.
5. `AT+MQTTPUB=0,"topic","valeur",0,1` pour chaque valeur valide, avec attente du `OK` (2 essais).

**À renseigner dans `config.h`** : `WIFI_SSID`, `WIFI_PASSWORD`, `MQTT_BROKER`, `MQTT_CLIENT_ID`, et
`MQTT_USERNAME`/`MQTT_PASSWORD` (vides si le broker est anonyme). Mettre ensuite `CONFIG_NETWORK_TO_FILL` à 0 :
jusque-là, la compilation affiche un avertissement de rappel.

**Topics** : `V1`, `V2`, `V3` et `Temp`, comme dans le sujet. Les nœuds « mqtt in » de Node-RED doivent utiliser
les mêmes noms.

**Valeurs publiées** :
- tensions en mV (`"3300"`), ou en V (`"3.300"`) si `MQTT_VOLTAGE_IN_VOLTS = 1` ;
- température `"25.5"`, `"-0.5"` ;
- valeur invalide : rien n'est publié (`MQTT_PUBLISH_INVALID = 0`), ou `"--"` (`MQTT_INVALID_TEXT`) si
  `MQTT_PUBLISH_INVALID = 1` ;
- QoS 0 ; **retain 1** : le broker garde la dernière valeur de chaque topic, et un abonné qui se connecte
  (Node-RED au démarrage) la reçoit tout de suite.

**Veille de l'ESP32** en fin de cycle (`ESP_SLEEP_MODE`), d'après la documentation ESP-AT :

| Mode | Commande | Effet |
|---|---|---|
| 0 | — | pas de veille |
| 1 (défaut) | `AT+SLEEP=1` | modem sleep : radio coupée entre les balises du point d'accès, connexions Wi-Fi et MQTT conservées. Mode station connecté requis ; l'ESP32 repart en mode actif après chaque redémarrage, d'où l'envoi à chaque cycle. |
| 2 | `AT+GSLP=25000` | deep sleep de `ESP_DEEP_SLEEP_MS` = 30 s − `ESP_WAKE_ADVANCE_MS` (5 s). L'ESP32 répond `25000` puis `OK`, s'arrête, puis redémarre seul et envoie `ready`. Au cycle suivant, le nœud central attend `ready` ou une réponse à `AT` (au plus `ESP_READY_TIMEOUT_MS` = 10 s), puis refait les connexions Wi-Fi et MQTT. |

En mode 2, l'ESP32 se réveille 5 s avant le nœud central, ce qui lui laisse le temps de redémarrer et de se
reconnecter au Wi-Fi. L'attente de 10 s couvre aussi un Standby du nœud central plus court que prévu,
à cause de l'imprécision du LSI (avec un LSI à 47 kHz, 30 s deviennent environ 20 s).

---

## 7. Backup SRAM, RTC et Standby

**Après chaque reset**, y compris la sortie de Standby :
- horloge PWR, `DBP` et LSI (`Power_Init`) ;
- `BKPSRAMEN`, régulateur de sauvegarde `BRE`, puis attente de `BRR` (`Backup_Init`) ;
- lecture puis effacement de `SBF` (`CSBF`), qui indique un réveil.

**I2C1 et LCD, après chaque reset, réveil compris** : en Standby, PB7 et PB8 passent en haute impédance, mais les
pull-ups du module les maintiennent à 1. Le bus I2C reste donc au repos, le PCF8574 garde ses sorties (E = 0) et le
LCD, toujours alimenté, ne reçoit rien : pas de caractères parasites. `LCD_Init` refait quand même, à chaque reset,
la détection de l'adresse et toute la séquence d'initialisation du HD44780 :
1. attente de 50 ms ;
2. trois fois le quartet 0x3, puis 0x2 (passage en 4 bits) ;
3. Function set 0x28, Display off, Clear, Entry mode 0x06, Display on 0x0C.

Pourquoi ne pas se contenter de retrouver l'adresse (ancien `LCD_Resume`) : la séquence 0x3, 0x3, 0x3, 0x2 remet le
HD44780 en mode 4 bits quel que soit son état. Elle corrige ainsi le cas où un reset (bouton RESET, chargement
d'un programme) est arrivé entre les deux quartets d'un octet : sans elle, le contrôleur resterait décalé d'un quartet
et n'afficherait que des caractères faux jusqu'à la coupure d'alimentation. Le coût est d'environ 60 ms par cycle de
30 s, et d'un bref effacement de l'écran au réveil. Les valeurs du cycle précédent, lues en Backup SRAM, sont
réaffichées tout de suite, puis remplacées par les nouvelles mesures dans l'état DISPLAY.

**Démarrage à froid seulement** : initialisation de la RTC. Elle continue de tourner sur le LSI pendant le Standby.

**Pilote LCD** : chaque écriture I2C dans le PCF8574 fixe ses 8 sorties. Un octet est envoyé en une seule
transaction de 5 octets I2C (quartet fort puis faible, avec E = 1 puis E = 0). À 100 kHz, une écriture dure 90 µs :
la largeur de E et le temps d'exécution des commandes (37 µs) sont respectés sans délai supplémentaire. Clear est
suivi de 2 ms (1,52 ms demandées). RW reste à 0 : le busy flag n'est jamais lu.

**RTC** :
- RTCCLK = LSI ;
- `PREDIV_A = 127`, `PREDIV_S = 249` : ck_spre ≈ 1 Hz. Le LSI est imprécis : 32 kHz typique, mais 17 à 47 kHz
  selon la fiche technique. La durée réelle du Standby doit donc être mesurée sur la carte, et corrigée si besoin
  avec `CYCLE_PERIOD_S` ou `RTC_PREDIV_S` ;
- wakeup timer sur ck_spre, `WUTR = 29`, soit 30 s.

**Entrée en Standby** (`Power_EnterStandby`) :
1. SysTick et interruptions coupés ;
2. wakeup timer rechargé et armé (`WUTE`, `WUTIE`), `WUTF` puis `WUF` effacés (`CWUF`) ;
3. `PDDS`, `SLEEPDEEP`, puis `WFI`.

**Backup SRAM** (adresse 0x40024000) : marqueur `0x4E43454E`, V1, V2, V3, Temp, 4 indicateurs de validité et un
compteur de cycles. Le contenu est perdu à la coupure d'alimentation.

**Débogage** :
- `USE_STANDBY = 0` remplace le Standby par une attente de 30 s ; la sonde reste connectée.
- Keil écrit déjà `DbgMCU_CR = 0x7` (dont DBG_STANDBY) à chaque session de débogage
  (`DebugConfig\Target_1_STM32F407VGTx.dbgconf`). On peut donc aussi déboguer avec `USE_STANDBY = 1`.
  Ce bit n'est remis à 0 que par une coupure d'alimentation : couper puis remettre l'alimentation avant de mesurer
  la consommation en Standby.
- `DEBUG_STANDBY = 1` force DBG_STANDBY depuis le firmware.

---

## 8. Réglages Keil

Le projet `noued_centrale.uvprojx` est déjà configuré. Les 29 fichiers de `Sources/` sont dans « Source Group 1 ».

| Réglage | Valeur |
|---|---|
| Device | STM32F407VGTx (pack Keil STM32F4xx_DFP 2.16.0) |
| RTE | CMSIS::CORE et Device::Startup (`startup_stm32f407xx.s`, `system_stm32f4xx.c`) |
| Compilateur | Arm Compiler 6, langage C99 |
| Include Paths (C/C++) | `.\Sources` |
| Define | rien à ajouter : `STM32F407xx` est fourni par le pack (visible dans « Compiler control string ») |
| Debug | ST-Link Debugger (sonde intégrée de la Discovery) |
| Flash Download | cocher « Reset and Run », sinon appuyer sur RESET après le chargement |

- Taille avec la configuration par défaut et les options du projet Keil (-O0) : 11 908 octets de Flash (code
  11 062 + constantes 842 + données initialisées 4) et 2 804 octets de RAM (pile et tas du startup compris), sous la
  limite de 32 Ko de MDK-Lite. Pile maximale (call graph de armlink) : 240 octets, la pile de 1 Ko du startup suffit.
- Build attendu : 0 erreur, 1 avertissement (le rappel `CONFIG_NETWORK_TO_FILL`) tant que le réseau n'est pas renseigné.
- Si le STM32 est en Standby, la sonde ne peut pas se connecter. Dans ST-Link Settings, choisir
  « Connect: under Reset », ou maintenir RESET appuyé au lancement du chargement.
- Les fichiers sources sont en ASCII (commentaires sans accents) pour un affichage correct dans l'éditeur Keil.

---

## 9. Procédure de test, étape par étape

Le diagnostic s'observe dans la fenêtre **Watch** de Keil, avec View → Periodic Window Update activé :
- `App_Diag` : état courant, `woke_up`, `lcd_addr`, `can_selftest`, `can_status`, `esp_state`, `published`,
  `cycle_count` ;
- `AT_LastLine` : dernière ligne d'information reçue de l'ESP32 ;
- `AT_LastFailedCmd` : dernière commande AT en échec.

`esp_state` : 0 = connecté, 1 = l'ESP32 ne répond pas, 2 = échec Wi-Fi, 3 = échec MQTT.
`can_status` : 0 = OK, 1 = mode initialisation refusé, 2 = PD0 ne voit pas 11 bits récessifs (causes à l'étape 2).
`can_selftest` : 0 = non lancé, 1 = OK, 2 = 0x6A0 non reçue (ou données fausses), 3 = 0x58C acceptée à tort,
4 = autotest impossible (initialisation en silent loopback ou émission en échec).

Pour les tests en débogage, mettre `USE_STANDBY = 0` (sauf à l'étape 6).

### Étape 1 — Horloge et SysTick
- Peripherals → System Viewer → RCC : `CFGR.SWS = 0` (HSI), `HPRE = PPRE1 = PPRE2 = 0`, `CR.PLLON = 0`.
- FLASH : `ACR.LATENCY = 0`.
- Watch : `SystemCoreClock = 16000000`.
- System Viewer → SysTick : `LOAD = 0x3E7F` (15999), bits ENABLE, TICKINT et CLKSOURCE de `CTRL` à 1.

### Étape 2 — CAN1
- **Autotest, carte seule** : mettre `CAN_SELFTEST = 1` dans `config.h`. Au démarrage, CAN1 est initialisé en
  silent loopback : il reçoit ses propres trames, et la broche CAN_TX reste récessive, donc le bus réel n'est pas
  perturbé. Le test se fait sans transceiver, puis CAN1 est réinitialisé dans le mode `CAN_OPERATING_MODE`.
  1. Une trame 0x6A0 (DLC 2, octets 0x0C 0xE4 = 3300 mV) est envoyée. Elle doit passer le filtre et arriver dans
     le FIFO0, par l'interruption `CAN1_RX0_IRQHandler`, avec les mêmes données.
  2. Une trame 0x58C est envoyée. En loopback l'absence d'acquittement est ignorée, donc elle est bien émise, mais le
     filtre doit la rejeter : rien ne doit arriver.
  3. Résultat attendu : `App_Diag.can_selftest = 1`. Les autres codes sont donnés plus haut. Ce test vérifie
     réellement la réception par interruption et le filtre, contrairement à un simple contrôle « toutes les valeurs
     sont invalides ».
  4. Après la réinitialisation en mode normal, `can_status` dépend de PD0, puisque le contrôleur doit y voir 11 bits
     récessifs :
     - sans transceiver et avec `CAN_RX_PULLUP = 1`, PD0 est maintenue au niveau récessif : `can_status = 0` ;
     - sans transceiver et avec `CAN_RX_PULLUP = 0` (valeur par défaut), PD0 est en l'air : le résultat est
       indéterminé (0 ou 2) ;
     - avec le MCP2551 alimenté et le bus au repos, `can_status = 0`.

     Remettre `CAN_RX_PULLUP = 0` avant de brancher le MCP2551.
  Remettre `CAN_SELFTEST = 0` ensuite, ou le laisser à 1 : il ne dure que quelques millisecondes à chaque démarrage.
- **Registres**, dans le System Viewer, CAN1 : `BTR = 0x033A0001` en mode normal, `F0R1 = 0xD4000000`,
  `F0R2 = 0xFF800004`.
- **Sur le bus**, avec `CAN_OPERATING_MODE = 0UL` :
  - sans aucun autre nœud, l'oscilloscope montre sur CANH/CANL la commande répétée (pas d'acquittement) pendant
    100 ms, puis abandonnée, 3 fois par valeur ;
  - avec les nœuds 1 et 2 (ou un adaptateur USB-CAN à 500 kbit/s qui répond 0x6A0..0x6A3), les valeurs s'affichent.
- `can_status = 2` signifie que CAN_RX (PD0) ne voit pas 11 bits récessifs. Causes possibles :
  - MCP2551 non alimenté en 5 V ;
  - CANH/CANL inversés ou en court-circuit ;
  - transceiver absent avec `CAN_RX_PULLUP = 0` : PD0 est en l'air et le résultat est indéterminé. Pour un essai
    sans transceiver, mettre `CAN_RX_PULLUP = 1`, puis revenir à 0.

### Étape 3 — I2C, PCF8574 et LCD
- Avant le programme : module alimenté seul (5 V, GND). La ligne du haut doit montrer 16 cases pleines, celle du bas
  rien : c'est l'état d'un HD44780 non initialisé. Si rien n'apparaît, tourner le potentiomètre de contraste.
- Au démarrage à froid, le LCD affiche « Noeud central / Demarrage... », puis les valeurs.
- `App_Diag.lcd_addr` vaut `0x27` ou `0x3F`. S'il vaut 0, aucun PCF8574 ne répond : vérifier SDA (PB7) et SCL
  (PB8, et non PB6), l'alimentation du module et ses pull-ups. Ces pull-ups sont indispensables, car PB7 et PB8
  n'ont pas de tirage interne.
- Écran allumé mais vide : régler le potentiomètre de contraste du module.
- Réveil (étape 6) : l'écran est réinitialisé et montre aussitôt les valeurs du cycle précédent, puis les nouvelles.

### Étape 4 — USART2 et ESP32
- Renseigner le réseau dans `config.h`.
- Watch : `esp_state = 0` et `published = 4` (nombre de valeurs valides publiées).
- En cas d'échec, `AT_LastLine` et `AT_LastFailedCmd` indiquent la cause : par exemple `+CWJAP:2` = mauvais
  mot de passe, `+CWJAP:3` = réseau introuvable. Avec ce firmware, `+CWJAP:4` peut aussi signifier
  « réseau introuvable ».
- Sur un PC du réseau : `mosquitto_sub -h <broker> -t V1 -t V2 -t V3 -t Temp -v` affiche les valeurs à chaque cycle.
  Grâce au retain, la dernière valeur de chaque topic s'affiche dès l'abonnement. Dans Node-RED, un nœud « debug »
  sur chaque topic les montre aussi.
- Un `AT_LastFailedCmd` égal à `"AT+MQTTCLEAN=0"` (pas de connexion à libérer) ou à `"AT+UART_CUR=..."`
  (réponse ignorée) est normal.
- Veille de l'ESP32 :
  - mode 1 : après le cycle, `AT+SLEEP?` envoyé depuis un terminal répond `+SLEEP:1` ;
  - mode 2 : l'ESP32 s'éteint après la publication, et au cycle suivant on retrouve `esp_state = 0`
    après la reconnexion.

### Étape 5 — Backup SRAM
- Fenêtre Memory à l'adresse `0x40024000` : marqueur `4E 45 43 4E` (0x4E43454E), puis V1, V2, V3, Temp et la validité.
- `App_Diag.cycle_count` augmente de 1 à chaque cycle.
- Après un appui sur RESET, le compteur continue. Après une coupure d'alimentation, il repart à 1.

### Étape 6 — RTC, Standby et réveil
- `USE_STANDBY = 1`, programme chargé et lancé.
- Un cycle a lieu toutes les 30 s environ. Mesurer la période au chronomètre : l'écart vient du LSI
  (voir § 7) et se corrige avec `CYCLE_PERIOD_S`. À chaque réveil, le LCD est réinitialisé puis réécrit (voir § 7).
- Réveil détecté : `App_Diag.woke_up = 1` (avec la sonde, grâce à DBG_STANDBY) ; il vaut 0 après un appui sur RESET
  ou une mise sous tension.
- Consommation : ampèremètre à la place du cavalier JP1 (IDD) de la Discovery. On mesure quelques mA pendant le cycle
  actif et environ quelques µA en Standby, après une coupure d'alimentation pour effacer DBG_STANDBY.
  Le LCD, le MCP2551 et l'ESP32 consomment à part.

### Étape 7 — Cycle complet
- Avec les 3 nœuds, l'ESP32 et le broker : les 4 valeurs s'affichent et sont publiées toutes les 30 s.
- Débrancher le nœud 1 : V1, V2 et V3 passent à `--` sur le LCD, et rien n'est publié pour ces topics
  (`published = 1`). Le broker garde la dernière valeur valide (retain). Temp reste valide.
  Au rebranchement, les valeurs reviennent au cycle suivant.
- Couper le Wi-Fi de la box : `esp_state = 2`, mais l'affichage et la sauvegarde continuent.
  Au retour du Wi-Fi, la reconnexion Wi-Fi puis MQTT est automatique.
- Arrêter Mosquitto : `esp_state = 3`. Au redémarrage du broker, la reconnexion se fait au cycle suivant.

---

## 10. Dépannage rapide

| Symptôme | Piste |
|---|---|
| Keil ne se connecte plus à la carte | Le STM32 est en Standby : « Connect: under Reset » ou RESET maintenu |
| LCD vide, rétroéclairage allumé | Contraste (potentiomètre au dos du module) ; `lcd_addr` = 0 : câblage I2C |
| LCD : une ligne de cases pleines, rien d'autre | `lcd_addr` = 0 : SDA/SCL inversés ou non câblés, masse commune ; sinon contraste trop fort |
| LCD sans rétroéclairage | Cavalier de rétroéclairage au dos du module absent |
| Toutes les valeurs `--` | `can_status`, alimentation 5 V du MCP2551, résistances de 120 Ω, `CAN_OPERATING_MODE = 0UL` |
| Valeurs d'un seul nœud `--` | Le nœud ne répond pas en 100 ms ou ne respecte pas DLC = 2 / l'identifiant de réponse |
| `esp_state = 1` | TX/RX croisés (PA2 → GPIO18, PA3 ← GPIO17), masse commune, firmware `esp32s3_at_firmware.ino` absent (vérifier avec `AT+GMR`), 115200 bauds 8N1 |
| `esp_state = 1`, câblage correct | Pas de contrôle de flux matériel avec ce firmware : la cause est ailleurs (alimentation de l'ESP32-S3, firmware). `ESP_FORCE_NO_FLOW_CONTROL = 1` peut rester (sans danger). |
| `esp_state = 2` | SSID ou mot de passe (`AT_LastLine` : `+CWJAP:<code>`). Avec ce firmware, `+CWJAP:4` peut aussi signifier « réseau introuvable ». |
| `esp_state = 3` | Adresse du broker, port 1883, broker joignable depuis le réseau Wi-Fi |
| Le cycle ne se relance pas après le Standby | RTC non démarrée (LSI) : vérifier `RCC_BDCR` (RTCEN = 1, RTCSEL = 10) |
| Période nettement différente de 30 s | Fréquence réelle du LSI (17 à 47 kHz) : ajuster `CYCLE_PERIOD_S` |
