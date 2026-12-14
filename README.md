# Supervision en ligne d'un tableau de bord de véhicule – Projet ETA 2026-2027, ENSIT

Trois cartes **STM32F407 Discovery** échangent sur un **bus CAN à 500 kbit/s**. Le nœud central interroge
périodiquement deux nœuds capteurs. Il affiche les mesures sur un **LCD 16x2** et les publie en **MQTT** par un
**ESP32-S3**, jusqu'à un tableau de bord **Node-RED**.

Firmware en C99, accès direct aux registres (CMSIS, sans HAL), compilé avec Keil MDK-ARM (Arm Compiler 6),
horloge HSI 16 MHz, sans `float` ni `sprintf`.

---

## Architecture

```
  Nœud 1 (STM32F407)          Nœud 2 (STM32F407)
  V1, V2, V3 (ADC1)           Température (DS1621, I2C1)
  Sleep, réveil CAN           Sleep, réveil CAN
        │ MCP2551                   │ MCP2551
  ══════╪═══════════ bus CAN 500 kbit/s ═══════╪══════   (120 Ω à chaque extrémité)
                          │ MCP2551
                 Nœud central (STM32F407)
                 Standby 30 s, réveil RTC, Backup SRAM
                  │ I2C1                 │ USART2 115200 8N1
          LCD 16x2 (PCF8574)      ESP32-S3 (commandes AT)
                                         │ Wi-Fi
                                  Broker MQTT Mosquitto
                                         │
                                  Tableau de bord Node-RED
```

Cycle du nœud central, toutes les 30 s :
1. Au réveil (reset de sortie de Standby), il initialise le CAN, le LCD et l'USART2.
2. Il lit V1, V2 et V3 (nœud 1), puis Temp (nœud 2) : une commande CAN par valeur, avec délai de réponse et
   nouvelles tentatives.
3. Il sauvegarde les 4 valeurs en Backup SRAM.
4. Il les affiche : `V1:xxxx V2:xxxx` / `V3:xxxx T:+xx.x`, ou `--` si la valeur est invalide.
5. Il vérifie la connexion Wi-Fi et MQTT de l'ESP32-S3, puis publie les topics `V1`, `V2`, `V3` et `Temp`.
6. Il met l'ESP32-S3 en veille, programme le wake-up timer de la RTC sur 30 s, puis passe en Standby.

## Contenu du dépôt

| Dossier | Contenu | Documentation |
|---|---|---|
| `project_embarqué_avancée_noued_centrale/` | Nœud central : CAN, LCD I2C, ESP32 (AT/MQTT), RTC, Backup SRAM, Standby | [README du nœud central](project_embarqu%C3%A9_avanc%C3%A9e_noued_centrale/README.md) |
| `project_embarqué_avancée_noued1/` | Nœud 1 : mesure de V1, V2, V3 sur l'ADC | [README du nœud 1](project_embarqu%C3%A9_avanc%C3%A9e_noued1/README_node1.md) |
| `project_embarqué_avancée_noued2/` | Nœud 2 : température par le DS1621 | [README du nœud 2](project_embarqu%C3%A9_avanc%C3%A9e_noued2/README_node2.md) |
| `esp32s3_at_firmware/` | Firmware Arduino de l'ESP32-S3, compatible avec les commandes ESP-AT (Wi-Fi + MQTT) | voir § 6 du README du nœud central |

Les fichiers `can.c/.h`, `can_protocol.h`, `gpio.c/.h`, `systick.c/.h` et `clock.c/.h` sont communs aux 3 projets ;
`i2c.c/.h` est commun au nœud central et au nœud 2. Ils doivent rester identiques dans chaque projet.

---

## Câblage

### Nœud central

| Fonction | Broche STM32 | Relié à |
|---|---|---|
| CAN1_RX | PD0 (AF9) | MCP2551 broche 4 (RXD) |
| CAN1_TX | PD1 (AF9) | MCP2551 broche 1 (TXD) |
| I2C1_SCL | PB8 (AF4, open-drain) | module PCF8574 du LCD, SCL |
| I2C1_SDA | PB7 (AF4, open-drain) | module PCF8574 du LCD, SDA |
| USART2_TX | PA2 (AF7) | ESP32-S3 GPIO18 (RX) |
| USART2_RX | PA3 (AF7) | ESP32-S3 GPIO17 (TX) |
| Masse | GND | MCP2551, module LCD, ESP32-S3 (masse commune) |

Module LCD : VCC sur 5 V, GND à la masse ; adresse 0x27 ou 0x3F détectée automatiquement.

### Nœud 1

| Fonction | Broche STM32 | Relié à |
|---|---|---|
| CAN1_RX / CAN1_TX | PD0 / PD1 (AF9) | MCP2551 RXD / TXD |
| V1 | PA1 (ADC1_IN1) | curseur du potentiomètre 1 |
| V2 | PA2 (ADC1_IN2) | curseur du potentiomètre 2 |
| V3 | PA3 (ADC1_IN3) | curseur du potentiomètre 3 |
| LED « éveillé » | PD12 | LD4 verte (sur la carte) |
| LED « erreur » (option) | PD14 | LD5 rouge (sur la carte) |

Potentiomètres entre GND et la broche **3V** de la Discovery, jamais le 5 V.

### Nœud 2

| Fonction | Broche STM32 | Relié à |
|---|---|---|
| CAN1_RX / CAN1_TX | PD0 / PD1 (AF9) | MCP2551 RXD / TXD |
| I2C1_SCL | PB8 (AF4, open-drain) | DS1621 broche 2, et 4,7 kΩ vers le 3 V |
| I2C1_SDA | PB7 (AF4, open-drain) | DS1621 broche 1, et 4,7 kΩ vers le 3 V |
| LED « éveillé » | PD12 | LD4 verte (sur la carte) |
| LED « erreur » (option) | PD14 | LD5 rouge (sur la carte) |

DS1621 : VDD (broche 8) sur la broche 3V, découplage de 100 nF ; GND (4) et A0 à A2 (5 à 7) à la masse, d'où
l'adresse 0x48.

### MCP2551 (identique sur les 3 cartes)

| Broche MCP2551 | Raccordement |
|---|---|
| 1 TXD / 4 RXD | PD1 / PD0 du STM32 |
| 2 VSS | masse |
| 3 VDD | 5 V |
| 8 Rs | masse (mode high speed) |
| 7 CANH / 6 CANL | bus CAN (paire torsadée) |

Le bus a une résistance de **120 Ω à chaque extrémité**, et seulement là : environ 60 Ω entre CANH et CANL, toutes
les cartes hors tension. Sur un module MCP2551 tout fait placé au milieu du bus, retirer le cavalier de sa
résistance de 120 Ω.

### ESP32-S3

| Broche ESP32-S3 | Raccordement |
|---|---|
| GPIO18 (RX de `Serial1`) | PA2 du nœud central |
| GPIO17 (TX de `Serial1`) | PA3 du nœud central |
| GND | masse commune |
| Alimentation | son propre USB ou un 5 V externe : les pics du Wi-Fi dépassent ce que fournit la Discovery |

Liaison série : 115200 bauds, 8N1, sans contrôle de flux.

---

## Protocole CAN

Trames standard (11 bits), 500 kbit/s : `CAN_BTR = 0x033A0001` (PCLK1 = 16 MHz, 16 tq, échantillonnage à 75 %).
Options `CAN_MCR`, identiques sur les 3 cartes : ABOM = 1, AWUM = 1, NART = 0, TTCM = 0, RFLM = 0, TXFP = 0.

| Trame | Identifiant | Contenu |
|---|---|---|
| Commande « lire V1 / V2 / V3 » (vers nœud 1) | 0x58C / 0x58D / 0x58E | données, DLC = 0 |
| Commande « lire Temp » (vers nœud 2) | 0x590 | données, DLC = 0 |
| Réservé (ne jamais utiliser) | 0x58F | — |
| Réponse V1 / V2 / V3 | 0x6A0 / 0x6A1 / 0x6A2 | DLC = 2, tension en mV, octet 0 = poids fort |
| Réponse Temp | 0x6A3 | DLC = 2, format DS1621 (octet 0 = degrés signés, octet 1 = 0x80 pour +0,5 °C) |

**Filtres** : banc 0, mode masque/ID, échelle 32 bits, IDE vérifié, RTR libre, vers le FIFO0. Le registre FR1
contient l'identifiant (`id << 21`), et FR2 le masque (`masque << 21 | IDE`).

| Nœud | FR1 (identifiant) | FR2 (masque) | Identifiants acceptés |
|---|---|---|---|
| Central | 0xD4000000 (0x6A0) | 0xFF800004 (0x7FC) | 0x6A0 à 0x6A3 |
| Nœud 1 | 0xB1800000 (0x58C) | 0xFF800004 (0x7FC) | 0x58C à 0x58F |
| Nœud 2 | 0xB0000000 (0x580) | 0xFC000004 (0x7E0) | 0x580 à 0x59F |

**Requête d'une valeur** : le nœud central envoie la commande et attend la réponse 100 ms
(`CAN_RESPONSE_TIMEOUT_MS`, `CAN_TEMP_RESPONSE_TIMEOUT_MS`). S'il n'en reçoit pas, il abandonne l'émission encore
en attente (ABRQ) et recommence, jusqu'à 3 envois (`CAN_MAX_ATTEMPTS`). Sans réponse, la valeur est marquée
invalide (`--`).

---

## Modes basse consommation

### Nœud central : Standby 30 s, réveil par la RTC

- **Fin de cycle** : le wake-up timer de la RTC (horloge LSI, `RTC_WUTR = 29`, base de 1 Hz) est programmé pour
  30 s. Le STM32 passe ensuite en **Standby** (`SLEEPDEEP = 1`, `PDDS = 1`, `WFI`).
- **Réveil** : le réveil est un reset. `App_Startup` réinitialise tout : CAN1, LCD, USART2.
- **Backup SRAM** : les dernières mesures y sont conservées pendant le Standby (domaine de sauvegarde, régulateur
  de backup activé).
- **Mode test** : `USE_STANDBY = 0` remplace le Standby par une attente de 30 s.

### Nœuds 1 et 2 : Sleep, réveil par l'interruption de réception CAN

Après `CAN_NODE_IDLE_MS` (500 ms) sans commande, un nœud :
1. termine son émission en cours ;
2. met son contrôleur bxCAN en Sleep (`SLEEP`, attente de `SLAK`) ;
3. éteint sa LED, réduit les horloges actives en Sleep (`RCC_xxxLPENR`) et arrête le SysTick ;
4. exécute `WFI` (mode Sleep du Cortex-M4).

Le réveil se fait en deux temps :
1. **AWUM = 1** : la première trame vue sur le bus réveille le **contrôleur** CAN, mais elle est perdue pour lui.
   Si personne ne l'acquitte, le nœud central la retransmet automatiquement (NART = 0).
2. Cette retransmission passe le filtre, arrive dans le FIFO0 et déclenche l'interruption de réception
   **CAN1_RX0** (FMPIE0) : elle réveille le **processeur**.

Le nœud relance alors son SysTick et son contrôleur CAN (et l'I2C pour le nœud 2), rallume sa LED et traite la
commande. Il reste ensuite éveillé au moins 500 ms.

**Pourquoi le filtre du nœud 2 accepte 0x580 à 0x59F.** Au début de chaque cycle, les deux nœuds dorment :
- **Nœud 1** : la commande 0x58C n'est acquittée par personne, donc elle est retransmise, et la retransmission
  réveille le nœud 1 comme décrit plus haut.
- **Nœud 2, avec un filtre limité à 0x590** : il ne recevait sa commande qu'après V1, V2 et V3. À ce moment, le
  nœud 1 était encore éveillé et acquittait 0x590 (un nœud CAN acquitte toute trame valide, quel que soit son
  filtre). La trame qui réveillait le contrôleur du nœud 2 n'était donc pas retransmise. En mode final, la
  température n'arrivait plus.
- **Nœud 2, avec le filtre élargi à 0x580–0x59F** : il reçoit aussi les commandes du nœud 1. La retransmission de
  0x58C réveille donc les deux nœuds en même temps, par le même mécanisme. Le nœud 2 ignore les commandes 0x58C à
  0x58E, mais chaque trame reçue relance son délai d'inactivité. Quand 0x590 arrive, il est déjà éveillé.
- **Ce qui est exclu** : les réponses 0x6A0 à 0x6A3 restent hors du filtre.

### Diagnostic sans débogueur

Les deux nœuds ont une option `USE_ERROR_LED` dans leur `config.h`, à 0 par défaut. À 1, elle allume la LED rouge
PD14 en cas d'erreur :
- **CAN** : initialisation, Sleep ou réveil en échec, réponse non acquittée, error-passive ou bus-off ;
- **DS1621** : capteur absent ou valeur incohérente, sur le nœud 2.

Les structures `Node1_Diag` et `Node2_Diag` comptent les commandes, les réponses, les réveils et les erreurs, et se
lisent dans la fenêtre Watch de Keil.

---

## Mise en œuvre

### 1. Configurer le réseau (nœud central)

Dans `project_embarqué_avancée_noued_centrale/Sources/config.h`, renseigner :

```c
#define WIFI_SSID               "VOTRE_SSID"
#define WIFI_PASSWORD           "VOTRE_MOT_DE_PASSE"
#define MQTT_BROKER             "192.168.x.x"   /* adresse IP du PC qui exécute Mosquitto */
```

puis mettre `CONFIG_NETWORK_TO_FILL` à 0. Tant qu'il vaut 1, la compilation affiche un avertissement de rappel.
Les topics (`V1`, `V2`, `V3`, `Temp`) et le port (1883) sont dans le même fichier.

### 2. Programmer l'ESP32-S3

Ouvrir `esp32s3_at_firmware/esp32s3_at_firmware.ino` dans l'IDE Arduino (carte ESP32S3 Dev Module, paquet ESP32
d'Espressif), puis téléverser. L'ESP32-S3 répond aux commandes AT sur `Serial1` (GPIO17/18) et sur l'USB.

### 3. Compiler et charger les STM32 dans Keil

Pour chacun des 3 projets :
1. ouvrir le fichier `.uvprojx` dans Keil µVision (MDK-ARM, pack `STM32F4xx_DFP`) ;
2. lancer **Project → Rebuild all target files**. Résultat attendu : 0 erreur, et 0 avertissement une fois le
   réseau renseigné ;
3. charger la carte avec **Flash → Download** (cocher « Reset and Run » dans les options du ST-Link).

Modes de fonctionnement (dans chaque `config.h`) :

| Mode | Nœud central | Nœuds 1 et 2 |
|---|---|---|
| Test (sans basse consommation) | `USE_STANDBY = 0`, `CAN_SELFTEST = 1` | `USE_SLEEP = 0`, `CAN_SELFTEST = 1` |
| Final | `USE_STANDBY = 1`, `CAN_SELFTEST = 0` | `USE_SLEEP = 1`, `CAN_SELFTEST = 0` |

Après le chargement, **couper puis rétablir l'alimentation** des cartes : le débogueur laisse actifs les bits
`DBG_SLEEP`/`DBG_STANDBY`, qui faussent la basse consommation. Si le nœud central est en Standby, choisir
« Connect: under Reset » dans les réglages du ST-Link pour le reprogrammer.

### 4. Lancer Mosquitto

Sur le PC relié au même réseau Wi-Fi que l'ESP32-S3, créer un fichier `mosquitto.conf` :

```
listener 1883
allow_anonymous true
```

puis lancer le broker et vérifier la réception :

```
mosquitto -c mosquitto.conf -v
mosquitto_sub -h localhost -t "V1" -t "V2" -t "V3" -t "Temp" -v
```

Autoriser le port 1883 dans le pare-feu du PC.

### 5. Lancer Node-RED

```
node-red
```

Ouvrir `http://localhost:1880`, puis construire le tableau de bord :
1. ajouter quatre nœuds **mqtt in** (serveur `localhost:1883`, topics `V1`, `V2`, `V3` et `Temp`) ;
2. les relier à des jauges ou à des graphiques du module `@flowfuse/node-red-dashboard` ;
3. déployer. Le tableau de bord s'affiche sur `http://localhost:1880/dashboard`.

Les valeurs sont publiées avec retain : Node-RED reçoit la dernière mesure dès son démarrage.

### 6. Ce qu'on doit observer

| Où | Résultat attendu |
|---|---|
| **LED** | Toutes les 30 s, les LED vertes des nœuds 1 et 2 s'allument ensemble environ 0,5 s. Avec `USE_ERROR_LED = 1`, la LED rouge reste éteinte. |
| **LCD** | `V1:xxxx V2:xxxx` / `V3:xxxx T:+xx.x`, mis à jour à chaque cycle, sans `--`. |
| **MQTT** | Les topics `V1`, `V2`, `V3` (en mV) et `Temp` (en °C) arrivent toutes les 30 s dans `mosquitto_sub` et dans Node-RED. |
