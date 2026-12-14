# Nœud 2 — Température (DS1621)

Firmware du nœud 2 (STM32F407VG, carte STM32F4 Discovery, Keil µVision / Arm Compiler 6).
Mêmes contraintes que les autres nœuds : accès registre uniquement (CMSIS `stm32f4xx.h`), HSI 16 MHz, pas de float
ni de `sprintf`, fichiers sources en ASCII, tous les paramètres dans `config.h`.

Le nœud 2 lit la température d'un DS1621 sur I2C1. Il la renvoie au nœud central quand celui-ci la demande par CAN,
puis s'endort entre deux cycles, comme le nœud 1.

---

## 1. Fonctionnement

```
 reset ── horloge HSI 16 MHz, SysTick, LED
   │      DS1621 : déblocage du bus I2C, conversion continue (1SHOT = 0, écrit seulement si besoin),
   │               Start Convert, attente de la première conversion (1 s au plus)
   │      (autotest CAN en silent loopback si CAN_SELFTEST = 1)
   │      CAN1 : filtre du nœud 2 (0x580 à 0x59F : 0x590 et commandes du nœud 1), interruption FIFO0
   ▼
 boucle ── trame reçue (CAN1_RX0_IRQHandler → file) ?
   │         0x590, DLC 0 : lecture du DS1621 (AAh), contrôle de la valeur
   │                        → réponse 0x6A3 (DLC 2, les 2 octets du DS1621 tels quels)
   │         DS1621 absent ou valeur incohérente : pas de réponse, erreur comptée,
   │                        réinitialisation du DS1621 à la commande suivante
   │         commandes du nœud 1 (0x58C à 0x58E), trame de requête, DLC ≠ 0 : ignorées
   │
   └── aucune trame depuis CAN_NODE_IDLE_MS (500 ms), et pas de première conversion en cours ?
          → sommeil (même routine que le nœud 1), réveil par l'interruption CAN1_RX0
            (dès la commande 0x58C du début de cycle), puis éveillé au moins 500 ms
```

- **Le DS1621 est préparé avant le CAN** : s'il répond, la première mesure est disponible avant la première
  commande. Le nœud 2 attend donc environ 1 s avant d'initialiser son CAN. Si toutes les cartes sont mises sous
  tension en même temps, la température du tout premier cycle du nœud central peut être invalide (`--`).
- **Réponse** : la lecture du DS1621 (5 octets sur l'I2C à 100 kHz) et la mise en émission prennent environ 0,5 ms,
  bien en dessous du délai d'attente du nœud central (`CAN_TEMP_RESPONSE_TIMEOUT_MS`, 100 ms).
- **Délai d'inactivité** : `CAN_NODE_IDLE_MS` (500 ms, dans `can_protocol.h`) court dès le démarrage. Il est relancé
  à chaque réveil et à chaque trame reçue, commande 0x590 ou commande du nœud 1 : le nœud reste éveillé pendant tout
  le cycle du nœud central (V1, V2, V3 puis Temp).

---

## 2. Modules (`Sources/`)

| Fichier | Rôle |
|---|---|
| `main.c` | Horloge, SysTick, puis `Node2_Run()` |
| `config.h` | **Tous les paramètres** : modes de test, horloges, priorités, CAN, I2C, DS1621, sommeil, LED |
| `node2.c/.h` | Traitement des commandes, gestion du DS1621, sommeil, autotest CAN, test du DS1621, diagnostic `Node2_Diag`, LED |
| `ds1621.c/.h` | Commandes du DS1621 (AAh, ACh, EEh), conversion en demi-degrés, contrôle de plausibilité |
| `i2c.c/.h` | **Commun au nœud central et au nœud 2** — I2C1 maître 100 kHz : écriture, test de présence, et écriture puis lecture avec START répété (`I2C1_WriteRead`) |
| `can.c/.h` | **Commun aux 3 nœuds** — pilote CAN1 (filtre en paramètre, réception par interruption FIFO0, Sleep/réveil) |
| `gpio.c/.h` | **Commun aux 3 nœuds** — broche en fonction alternative |
| `systick.c/.h` | **Commun aux 3 nœuds** — base de temps 1 ms, arrêt avant le sommeil |
| `clock.c/.h` | **Commun aux 3 nœuds** — SYSCLK = HSI 16 MHz sans PLL, Flash 0 WS |
| `can_protocol.h` | **Commun aux 3 nœuds** — identifiants, filtres, codage des données, `CAN_NODE_IDLE_MS` |

Les fichiers communs sont des copies identiques. `config.h` leur fournit les mêmes définitions, avec les mêmes
valeurs que sur les autres nœuds (dont `CAN_RX_PULLUP = 0`). Une modification d'un fichier commun doit être reportée
dans tous les projets qui l'utilisent.

`i2c.c/.h` sont communs au nœud central, qui pilote son LCD par un module PCF8574 sur I2C1, et au nœud 2. Les
deux copies sont identiques, et les définitions I2C de `config.h` (broches, 100 kHz, délai maximal) ont les mêmes
valeurs dans les deux projets. Une modification de ces fichiers ou de ces définitions doit être reportée dans les deux
projets.

Handlers d'interruption (noms du `startup_stm32f407xx.s`) : `CAN1_RX0_IRQHandler` (dans `can.c`) et `SysTick_Handler`.

---

## 3. Brochage

| Fonction | Broche STM32 | Mode | Relié à |
|---|---|---|---|
| CAN1_RX | PD0 | AF9 | MCP2551 broche 4 (RXD) |
| CAN1_TX | PD1 | AF9 | MCP2551 broche 1 (TXD) |
| I2C1_SCL | PB8 | AF4, open-drain, sans tirage interne | DS1621 broche 2 (SCL) |
| I2C1_SDA | PB7 | AF4, open-drain, sans tirage interne | DS1621 broche 1 (SDA) |
| LED « éveillé » | PD12 | sortie | LD4 verte, sur la carte |
| Masse | GND | — | GND du MCP2551 et du DS1621 |

**DS1621** (boîtier DIP-8 ou SO-8, brochage de la datasheet) :

| Broche | Nom | Raccordement |
|---|---|---|
| 1 | SDA | PB7, et 4,7 kΩ vers le 3 V |
| 2 | SCL | PB8, et 4,7 kΩ vers le 3 V |
| 3 | TOUT | non connectée (sortie thermostat inutilisée) |
| 4 | GND | masse |
| 5, 6, 7 | A2, A1, A0 | masse : adresse 1001 000 = **0x48** (`DS1621_ADDR`) |
| 8 | VDD | **broche 3V** de la Discovery, découplée par 100 nF entre VDD et GND, au plus près du boîtier |

- **Alimentation** : la broche 3V donne environ 3 V, dans la plage du DS1621 (2,7 à 5,5 V). Les pull-ups vont au
  même 3 V.
- **Pull-ups** : les deux résistances de 4,7 kΩ vers le 3 V sont indispensables, car PB7 et PB8 n'ont pas de tirage
  interne (`i2c.c`).
- **SCL est sur PB8, et non sur PB6.** Sur la Discovery, PB6 (SCL) et PB9 (SDA) forment le bus I2C du DAC audio
  CS43L22 (adresse 0x4A, notée 0x94 en 8 bits sur le schéma de la carte). Le nœud 2 n'utilise aucune de ces deux
  broches : le bus du DS1621 (PB7, PB8) est entièrement séparé de celui du CS43L22.
  - Le nœud central fait le même choix : sinon, le 5 V des pull-ups de son module LCD arriverait sur le CS43L22,
    alimenté en 3 V. Sur PB7 et PB8, broches FT configurées sans tirage interne, ce 5 V est admis. `config.h`
    (définitions I2C) et `i2c.c` restent ainsi identiques sur les deux cartes.
  - PB8 n'a aucune fonction sur la carte (tableau des broches de UM1472). Elle se trouve sur le connecteur P2, nom
    sérigraphié sur la carte.
- **MCP2551**, câblé comme sur les autres nœuds : broche 3 = VDD 5 V, 2 = VSS, 8 = Rs à la masse (high speed),
  7 = CANH, 6 = CANL. **Résistance de 120 Ω entre CANH et CANL seulement si le nœud est à une extrémité du bus.**
- **Modules MCP2551 tout faits** : beaucoup ont déjà une résistance de 120 Ω, souvent mise en service par un
  cavalier. Avec trois nœuds, la retirer sur le module du milieu. Contrôle à l'ohmmètre entre CANH et CANL, toutes
  les cartes hors tension : environ 60 Ω.
- PD0 et PD1 tolèrent le 5 V du MCP2551 (broches FT) **à condition que leurs tirages internes soient désactivés**
  (`CAN_RX_PULLUP = 0`, PD1 sans tirage). PB7 et PB8 ne voient ici que du 3 V.
- Comme sur les autres nœuds, si le bus reste en erreur avec un câblage correct, mettre `CAN_TX_OPEN_DRAIN` à 1 et
  ajouter 4,7 kΩ entre PD1 et le 5 V : le MCP2551 demande au moins 3,5 V sur TXD.

---

## 4. DS1621

Toutes les valeurs ci-dessous viennent de la datasheet du DS1621 (document 030598).

| Commande | Code | Utilisation |
|---|---|---|
| Read Temperature | AAh | lecture de la dernière conversion : 2 octets (START répété) |
| Access Config | ACh | lecture (1 octet, START répété) ou écriture (1 octet) du registre de configuration |
| Start Convert T | EEh | en mode continu, lance les conversions continues |
| Stop Convert T | 22h | non utilisée |

**Registre de configuration** : `DONE THF TLF NVB 1 0 POL 1SHOT`.
- `1SHOT` (bit 0, en EEPROM) : 0 pour la conversion continue, 1 pour une seule conversion.
- `NVB` (bit 4) : vaut 1 pendant une écriture en EEPROM.
- `DONE` (bit 7) : vaut 1 quand une conversion est terminée.

**Durées et courants** :
- conversion tTC : 0,4 s typique, **1 s maximum** (`DS1621_CONV_TIME_MS`) ;
- écriture EEPROM tWR : 10 ms typique, **50 ms maximum** (`DS1621_NVB_TIMEOUT_MS`). La description du bit NVB annonce
  « jusqu'à 10 ms », mais le tableau des caractéristiques AC donne 50 ms au maximum : c'est cette valeur qui sert de
  délai maximal, l'attente s'arrêtant de toute façon dès que NVB repasse à 0 ;
- courant d'alimentation (maximums donnés sous 5 V) : 1 mA pendant une conversion, 400 µA pendant une écriture en
  EEPROM, 1 µA en veille. En conversion continue, le DS1621 convertit en permanence ;
- alimentation de 2,7 à 5,5 V ; SCL jusqu'à 100 kHz (mode standard) ou 400 kHz (mode rapide). I2C1 tourne ici à
  100 kHz.

**Format** : 9 bits en complément à 2. L'octet 0 est la partie entière signée, l'octet 1 vaut 0x80 pour +0,5 °C. Les
2 octets sont renvoyés **tels quels** au nœud central, qui les décode avec `CAN_DecodeTemperature()`.

**Initialisation** (`Node2_SensorStart`), au démarrage puis après une erreur :
1. déblocage du bus et I2C1 (`I2C1_Init`) ;
2. lecture du registre de configuration (ACh). Si `1SHOT = 1`, écriture de `1SHOT = 0` en gardant les autres bits,
   puis attente de `NVB = 0`. Ce registre est en EEPROM : il n'est écrit que si besoin, donc normalement une seule
   fois dans la vie du composant ;
3. Start Convert (EEh) : conversion continue.

Au démarrage, le nœud attend ensuite la fin de la première conversion (`DS1621_CONV_TIME_MS`, 1 s), en vérifiant la
présence du DS1621 toutes les 100 ms. Si le DS1621 ne répond pas, l'attente s'arrête aussitôt : pas de blocage.

**À chaque commande** : lecture de la température (AAh), puis contrôle de plausibilité : les 7 bits de poids faible
du 2e octet doivent être à 0, et la valeur comprise entre -55 et +125 °C.

**Erreur** (DS1621 qui ne répond pas, ou valeur incohérente) :
1. pas de réponse sur le CAN, si bien que le nœud central marque Temp invalide ;
2. l'erreur est comptée (`i2c_errors` ou `bad_values`) ;
3. à la commande suivante, l'initialisation est refaite (déblocage du bus, configuration, Start Convert). Le nœud ne
   répond pas encore à cette commande : la première conversion n'est pas terminée. Il reste éveillé jusqu'à sa fin
   (1 s), puis s'endort normalement ;
4. au cycle d'après, la température est de nouveau valide.

**Séquences I2C** (dans `i2c.c`, `I2C1_WriteRead`) :
1. attente du bus libre (BUSY = 0), POS et ACK remis à 0, puis START, adresse + W, commande ;
2. attente de BTF, puis START répété et adresse + R ;
3. selon le nombre d'octets à lire, séquence du manuel de référence RM0090 :
   - **1 octet** (configuration) : ACK = 0 avant d'effacer ADDR, puis STOP aussitôt après, et lecture de l'octet
     quand RXNE passe à 1. L'effacement de ADDR et le STOP se font interruptions masquées : le STOP doit être demandé
     avant la fin de la réception de l'octet ;
   - **2 octets** (température) : ACK = 0 et POS = 1, effacement de ADDR, attente de BTF (octet 1 dans DR, octet 2 dans
     le registre à décalage, SCL maintenue basse), STOP, puis lecture des deux octets ;
4. attente de la fin de la condition STOP (bit STOP remis à 0 par le matériel), puis POS remis à 0. Laissé à 1, POS
   fausserait une lecture d'un octet qui suivrait.

`I2C_CR1` n'est jamais écrit tant qu'un bit START ou STOP attend d'être remis à 0 par le matériel. Le RM0090
l'interdit dans la description de ce registre, sous peine d'une seconde demande de START ou de STOP.

---

## 5. CAN et sommeil

| Trame | ID | Rôle |
|---|---|---|
| Commande reçue | 0x590 | lire Temp (trame de données, DLC 0) |
| Réponse émise | 0x6A3 | DLC 2 : octets du DS1621 recopiés tels quels |

- **Filtre** `CAN_FILTER_NODE2_FR1/FR2` (0xB0000000 / 0xFC000004) : mode masque, 32 bits, IDE vérifié, accepte
  0x580 à 0x59F. Seule 0x590 est une commande ; les commandes du nœud 1 (0x58C à 0x58E) ne servent qu'à réveiller le
  nœud 2 au début du cycle (voir « Réveil »). Les réponses 0x6A0 à 0x6A3 sont rejetées.
- **Réception** : interruption FIFO0 (`FMPIE0`, `CAN1_RX0_IRQHandler`). Les trames de requête et celles dont le DLC
  n'est pas 0 sont ignorées.
- **Options `CAN_MCR`** identiques sur les 3 cartes : ABOM = 1, AWUM = 1, NART = 0, TTCM = 0, RFLM = 0, TXFP = 0.
  Débit de 500 kbit/s (`CAN_BTR` = 0x033A0001).

**Mise en sommeil** (`Node2_Sleep`, même routine que le nœud 1 sans l'ADC), après `CAN_NODE_IDLE_MS` sans commande,
si `USE_SLEEP = 1` :
1. attente de la fin de l'émission en cours. Après `CAN_TX_DONE_TIMEOUT_MS` (20 ms), une réponse jamais acquittée
   est abandonnée (ABRQ) ;
2. contrôleur CAN en Sleep : `SLEEP`, puis attente de `SLAK`. AWUM = 1 le réveillera sur activité du bus.
   Si la demande échoue (délai dépassé), les étapes 3 à 6 sont sautées ;
3. LED éteinte ;
4. horloges coupées pendant le Sleep, sauf celles de CAN1 et de son port GPIO :
   - `RCC_AHB1LPENR` = GPIOD seulement (Flash, SRAM, GPIOB et DMA coupés pendant le sommeil) ;
   - `RCC_APB1LPENR` = CAN1 seulement (I2C1 coupé) ;
   - `RCC_AHB2LPENR`, `RCC_AHB3LPENR` et `RCC_APB2LPENR` = 0 ;
5. SysTick arrêté, sinon il réveillerait le processeur chaque milliseconde ;
6. `WFI` avec `SLEEPDEEP = 0` (mode Sleep), interruptions masquées pendant le dernier test de la file :
   - si une commande est arrivée entre la fin du délai d'inactivité et l'entrée en Sleep du contrôleur, elle est
     gardée et le `WFI` est sauté ;
   - sinon, `WFI` est suivi de `__ISB()`, par précaution
     ([cliffle.com/blog/stm32-wfi-bug](https://cliffle.com/blog/stm32-wfi-bug/), voir le README du nœud 1) ;
7. **sortie unique**, que le `WFI` ait été exécuté ou non, et même si la demande de Sleep a échoué, avant tout
   traitement de commande :
   - SysTick relancé en premier, parce que les délais maximaux en dépendent ;
   - contrôleur CAN réveillé par logiciel avec `CAN1_WakeUp()` : `SLEEP = 0`, puis attente de `SLAK = 0` pendant au
     plus `CAN_INIT_TIMEOUT_MS`. Si le réveil échoue, `can_status` passe à 2 et CAN1 est réinitialisé par la boucle
     principale ;
   - I2C1 reconfiguré (`I2C1_Init` : déblocage du bus, reset logiciel, 100 kHz), car ses horloges et celle de GPIOB
     ont été coupées pendant le Sleep. Environ 0,1 ms, sans effet sur la configuration du DS1621 ;
   - LED rallumée.

Au retour, la boucle principale relance le délai d'inactivité : le nœud reste éveillé au moins `CAN_NODE_IDLE_MS`
après chaque réveil.

**Réveil** : comme sur le nœud 1, par l'interruption de réception CAN1_RX0, et non par WKUI.
1. Au début du cycle, les deux nœuds dorment. La première commande du nœud central (0x58C, pour le nœud 1) réveille
   les deux contrôleurs (AWUM), mais elle est perdue pour eux.
2. Personne ne l'a acquittée : le nœud central la retransmet (NART = 0).
3. La retransmission passe le filtre des deux nœuds : elle arrive dans leur FIFO0, et l'interruption CAN1_RX0
   réveille les deux processeurs. Le nœud 2 ignore cette commande, mais reste éveillé.
4. Quand la commande 0x590 arrive, quelques millisecondes plus tard, le nœud 2 est éveillé, comme en mode test.

Pourquoi le filtre accepte les commandes du nœud 1 : avec un filtre limité à 0x590, le nœud 2 était réveillé par
la commande 0x590 alors que le nœud 1, encore éveillé, l'acquittait. Elle n'était donc pas retransmise, et le nœud 2
devait compter sur le contrôleur réveillé plus tôt par AWUM. Sur la carte, la température n'arrivait plus avec
`USE_SLEEP = 1`, alors que le nœud 1, réveillé par une trame que personne n'acquittait, répondait. Le nœud 2 utilise
désormais exactement le même chemin de réveil que le nœud 1.

**Le DS1621 pendant le sommeil** : il continue ses conversions, et le bus I2C reste au repos (niveau haut) grâce
aux pull-ups externes. Après une réinitialisation, le nœud ne s'endort pas pendant la première conversion : sa
durée est comptée par le SysTick, qui s'arrête pendant le sommeil.

---

## 6. Réglages Keil

Le projet `noued2.uvprojx` est configuré comme celui du nœud 1. Les 17 fichiers de `Sources/` sont dans
« Source Group 1 ».

| Réglage | Valeur |
|---|---|
| Device | STM32F407VGTx (pack Keil STM32F4xx_DFP 2.16.0) |
| RTE | CMSIS::CORE et Device::Startup (identiques aux autres nœuds : `SystemInit()` ne touche pas au RCC) |
| Compilateur | Arm Compiler 6, langage C99 |
| Include Paths (C/C++) | `.\Sources` |
| Define | rien à ajouter : `STM32F407xx` est fourni par le pack |
| Debug | ST-Link Debugger |
| Flash Download | Erase Sectors, Program, Verify et **Reset and Run** |

- **Build** : 0 erreur, 0 avertissement.
- **Taille avec la configuration par défaut** : 4 964 octets de Flash (code 4 506, constantes 454, données
  initialisées 4) et 1 816 octets de RAM (pile de 1 Ko et tas de 512 octets du startup compris).
- **Pile** : la pile maximale mesurée est de 104 octets.
- **Variantes** : toutes les combinaisons d'options (`CAN_SELFTEST`, `NODE2_TEMP_TEST`, `USE_SLEEP`, `USE_LEDS`,
  `CAN_TX_OPEN_DRAIN`, `CAN_RX_PULLUP`) compilent sans avertissement.
- **Débogage pendant le sommeil** : le fichier `DebugConfig\Target_1_STM32F407VGTx.dbgconf` écrit
  `DbgMCU_CR = 0x7`, dont DBG_SLEEP, à chaque session : la sonde reste connectée pendant le sommeil. L'horloge de la
  SRAM est coupée pendant le Sleep : la fenêtre Watch peut ne pas se rafraîchir tant que le nœud dort. Arrêter le
  programme pour lire les valeurs. `DBGMCU_CR` n'est remis à 0 que par une coupure d'alimentation.

---

## 7. Diagnostic : `Node2_Diag` (fenêtre Watch, View → Periodic Window Update)

| Champ | Signification |
|---|---|
| `state` | 1 = éveillé, 0 = endormi |
| `can_status` | 0 = OK, 1 = mode initialisation refusé, 2 = PD0 ne voit pas 11 bits récessifs (nouvel essai toutes les `CAN_INIT_RETRY_MS`) |
| `can_selftest` | 0 = non lancé, 1 = OK, 2 = 0x590 non reçue, 3 = 0x6A0 acceptée à tort, 4 = autotest impossible |
| `ds_state` | 0 = DS1621 absent ou en erreur (réinitialisation à la commande suivante), 1 = première conversion en cours, 2 = OK |
| `ds_config` | dernier registre de configuration lu : `1SHOT` (bit 0) et `NVB` (bit 4) doivent être à 0 |
| `raw[0..1]` | derniers octets lus (Read Temperature) |
| `temp_half_deg` | dernière température cohérente, en demi-degrés (51 = 25,5 °C) |
| `i2c_errors` | échecs de communication ou de configuration du DS1621 |
| `bad_values` | valeurs incohérentes rejetées |
| `last_id` | dernier identifiant reçu (STID de `CAN_RI0R`) |
| `commands`, `responses`, `wakeups` | commandes 0x590 reçues, réponses mises en émission, réveils du processeur |
| `ignored` | trames ignorées : commandes du nœud 1 (3 par cycle en fonctionnement normal), requête, DLC non nul |
| `can_errors` | erreurs CAN : échec de `CAN1_Init`, de la mise en Sleep ou du réveil du contrôleur, réponse sans boîte libre ou abandonnée faute d'acquittement, contrôleur error-passive ou bus-off |

**Sans débogueur** (`USE_ERROR_LED = 1` dans `config.h`, 0 par défaut) : la LED rouge PD14 s'allume à la première
erreur (erreur CAN ci-dessus, ou DS1621 qui ne répond pas ou valeur incohérente). Elle s'éteint à la réponse
suivante mise en émission.

---

## 8. Procédure de test, étape par étape

### Étape 1 — Horloge
- Peripherals → System Viewer → RCC : `CFGR.SWS = 0` (HSI), `HPRE = PPRE1 = PPRE2 = 0`, `CR.PLLON = 0`.
- FLASH : `ACR.LATENCY = 0`.
- Watch : `SystemCoreClock = 16000000`.
- SysTick : `LOAD = 0x3E7F` (15999).

### Étape 2 — DS1621 seul
- Mettre `NODE2_TEMP_TEST = 1` : le programme lit la température toutes les secondes, sans CAN ni sommeil, et la LED
  verte clignote.
- Watch :
  - `ds_state` passe à 2 environ 1 s après le démarrage ;
  - `ds_config` a ses bits 0 (1SHOT) et 4 (NVB) à 0 ;
  - `temp_half_deg` vaut environ deux fois la température ambiante, par exemple 44 pour 22 °C ;
  - `raw[1]` vaut 0x00 ou 0x80, et `i2c_errors = bad_values = 0`.
- Pincer le DS1621 entre deux doigts : la température monte de quelques degrés en quelques secondes.
- Débrancher SDA : `i2c_errors` augmente et `ds_state` passe à 0. Au rebranchement, le nœud réinitialise le DS1621
  et repasse à 2.
- Remettre `NODE2_TEMP_TEST = 0`.

### Étape 3 — Autotest CAN (sans transceiver)
- Le DS1621 n'est pas nécessaire pour cette étape : s'il ne répond pas, le nœud passe directement au CAN.
- Mettre `CAN_SELFTEST = 1`. Au démarrage, CAN1 est initialisé en silent loopback : il reçoit ses propres trames, et
  la broche CAN_TX reste récessive.
  1. Une trame 0x590 (DLC 0) est envoyée. Elle doit passer le filtre et arriver dans le FIFO0 par
     `CAN1_RX0_IRQHandler`.
  2. Une trame 0x6A0 (DLC 2) est envoyée. Elle est bien émise, mais le filtre doit la rejeter.
- On attend `can_selftest = 1`. CAN1 est ensuite réinitialisé en mode normal. Pour sortir du mode initialisation, il
  doit voir 11 bits récessifs sur PD0 (CAN1_RX), et `can_status` dépend donc de PD0 :
  - **sans transceiver, avec `CAN_RX_PULLUP = 1`** : le pull-up interne maintient PD0 au niveau récessif, et
    `can_status = 0` ;
  - **sans transceiver, avec `CAN_RX_PULLUP = 0`** (valeur par défaut) : PD0 n'est reliée à rien sur la Discovery et
    reste en l'air. Le résultat est indéterminé (0 ou 2) ;
  - **avec un MCP2551 branché mais non alimenté** : sa sortie RXD peut maintenir PD0 à 0, et `can_status = 2` ;
  - **avec le MCP2551 alimenté et le bus au repos** : `can_status = 0` (étape 4).

  Si `can_status = 2`, le nœud reste éveillé et réessaie toutes les `CAN_INIT_RETRY_MS` (1 s).
- Le pull-up interne ne sert qu'aux essais sans transceiver. **Remettre `CAN_RX_PULLUP = 0` avant de brancher le
  MCP2551** : celui-ci sort environ 5 V sur RXD, et une broche FT ne doit pas avoir de tirage interne au-delà de
  VDD + 0,3 V.
- Le test peut rester actif : il ne dure que quelques millisecondes à chaque démarrage.

### Étape 4 — Essai avec le nœud central
- Relier les MCP2551 (CANH-CANH, CANL-CANL, 120 Ω seulement aux deux extrémités, masses communes). Prendre
  `USE_SLEEP = 0` pour commencer.
- À chaque cycle du nœud central (30 s) :
  - `commands` et `responses` augmentent de 1, et `last_id = 0x590` ;
  - le LCD du nœud central affiche `T:+xx.x`, avec la valeur de `temp_half_deg / 2` ;
  - la température est publiée en MQTT sur le topic `Temp`.

### Étape 5 — Sommeil et réveil
- `USE_SLEEP = 1`. À chaque cycle du nœud central (toutes les 30 s), la LED verte s'allume au début du cycle, en
  même temps que celle du nœud 1, reste allumée environ 0,5 s, puis s'éteint : le nœud dort, et `state = 0` si on
  arrête le programme pendant le sommeil.
- `wakeups` augmente de 1 à chaque cycle, `ignored` de 3 (les commandes V1, V2, V3) et `commands` de 1. La
  température reste valide sur le nœud central.
- Débrancher SDA pendant un cycle, puis le rebrancher :
  - au cycle de la panne : Temp à `--`, et `i2c_errors` augmente ;
  - au cycle suivant : réinitialisation du DS1621, sans réponse, donc encore `--`. Le nœud reste éveillé environ 1 s ;
  - au cycle d'après : température de nouveau valide.

### Étape 6 — Consommation
- **Préparation** : `USE_LEDS = 0`. Programmer la carte, débrancher puis rebrancher l'USB, et mesurer sans session de
  débogage. DBG_SLEEP, sinon resté à 1, maintiendrait HCLK pendant le Sleep.
- Ampèremètre à la place du cavalier JP1 (IDD).
- **Le DS1621 n'est pas compté dans cette mesure.** D'après le manuel de la Discovery (UM1472), JP1 alimente le
  VDD du STM32 à partir du rail 3V, et les broches 3V des connecteurs P1/P2 sont des sorties de ce rail, en amont de
  JP1. Le DS1621, alimenté par une broche 3V, ne passe donc pas par l'ampèremètre, alors qu'en conversion continue il
  consomme en permanence (1 mA au plus). Deux cas changeraient la mesure :
  - DS1621 branché sur une broche **VDD** des connecteurs (côté STM32, après JP1) : il serait compté ;
  - pont de soudure **SB17** fermé : il relie VDD au 3V en permanence, JP1 n'a plus d'effet et la mesure n'a plus de
    sens.
- Les pull-ups de 4,7 kΩ ne consomment rien quand le bus I2C est au repos (pendant le sommeil). Le MCP2551, en 5 V,
  consomme aussi à part.
- Comparer `USE_SLEEP = 0` et `USE_SLEEP = 1` (pendant le sommeil) : en mode Sleep, le HSI et le régulateur restent
  actifs, mais le cœur, la Flash, la SRAM, I2C1 et les autres périphériques sauf CAN1 et GPIOD sont arrêtés.

---

## 9. Dépannage

| Symptôme | Piste |
|---|---|
| `ds_state = 0` dès le démarrage, `i2c_errors` > 0 | DS1621 non alimenté (broche 8 sur le 3V), SDA et SCL inversés (broche 1 = SDA sur PB7, broche 2 = SCL sur PB8), fil SCL resté sur PB6, pull-ups de 4,7 kΩ absents, A0 à A2 non reliées à la masse (adresse différente de 0x48) |
| `bad_values` augmente | Valeurs incohérentes : parasites sur le bus, câbles trop longs, découplage de 100 nF absent ; vérifier `raw[0..1]` |
| `ds_config` garde 1SHOT = 1 ou NVB = 1 | L'écriture en EEPROM n'aboutit pas : alimentation du DS1621, `i2c_errors` |
| Temp à `--` au tout premier cycle après la mise sous tension | Normal : le nœud 2 attend la première conversion (1 s) avant d'initialiser le CAN |
| Temp à `--` pendant un ou deux cycles après une erreur I2C | Normal : la réinitialisation se fait à la commande suivante (nouvel essai du même cycle, ou cycle suivant si le DS1621 ne répondait toujours pas), et le nœud ne répond qu'après la première conversion (1 s) |
| `can_status = 2` | PD0 (CAN_RX) ne voit pas 11 bits récessifs : MCP2551 non alimenté en 5 V, CANH/CANL inversés ou en court-circuit, ou transceiver absent avec `CAN_RX_PULLUP = 0` (PD0 en l'air : résultat indéterminé ; pour un essai sans transceiver, mettre `CAN_RX_PULLUP = 1`, puis revenir à 0 avant de brancher le MCP2551) |
| `can_selftest = 2` ou `3` | Filtre ou interruption : vérifier que les fichiers communs sont identiques à ceux des autres nœuds |
| `commands = 0` alors que le nœud central tourne | Aucune commande reçue : câblage du bus, résistances de 120 Ω (environ 60 Ω entre CANH et CANL), débit (même `config.h` CAN sur toutes les cartes) |
| `commands` augmente mais pas `responses` | Le DS1621 est en erreur (`ds_state`, `i2c_errors`, `bad_values`) |
| `responses` augmente mais le nœud central reste à `--` | Réponse non reçue par le nœud central : bus en erreur (essayer `CAN_TX_OPEN_DRAIN = 1`) |
| Fonctionne avec `USE_SLEEP = 0` mais pas avec 1 | Réveil : vérifier `wakeups` et `ignored` (+3 par cycle) ; le nœud central doit faire ses nouvelles tentatives (`CAN_MAX_ATTEMPTS` = 3). Avec `USE_ERROR_LED = 1`, la LED rouge indique une erreur CAN ou DS1621 |
| LED verte jamais allumée avec `USE_SLEEP = 1` | Le nœud ne se réveille pas : `can_protocol.h` identique dans les 3 projets (filtre du nœud 2), bus (même pistes que `commands = 0`) |
| LED toujours allumée | `USE_SLEEP = 0`, `can_status` différent de 0 (le nœud reste éveillé), ou commandes reçues sans arrêt |
| Doute sur le DAC audio CS43L22 | Aucun lien : son bus I2C est sur PB6 et PB9, que le nœud 2 n'utilise pas (SCL sur PB8, SDA sur PB7) |
| Watch figée pendant le sommeil | Normal : l'horloge de la SRAM est coupée en Sleep. Arrêter le programme pour lire |
| Consommation en sommeil plus forte que prévu | DBG_SLEEP resté à 1 après un débogage : débrancher puis rebrancher l'USB et mesurer sans session de débogage ; mettre `USE_LEDS = 0` |
| Bus en erreur avec trois nœuds | Résistance de 120 Ω du module MCP2551 du milieu restée en service (40 Ω entre CANH et CANL au lieu de 60 Ω) |
| Keil ne se connecte plus | Maintenir RESET au lancement du chargement, ou « Connect: under Reset » dans ST-Link Settings |
