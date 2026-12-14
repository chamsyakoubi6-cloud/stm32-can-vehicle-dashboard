# Nœud 1 — Mesure des tensions V1, V2, V3

Firmware du nœud 1 (STM32F407VG, carte STM32F4 Discovery, Keil µVision / Arm Compiler 6).
Mêmes contraintes que le nœud central : accès registre uniquement (CMSIS `stm32f4xx.h`), HSI 16 MHz, pas de float
ni de `sprintf`, fichiers sources en ASCII, tous les paramètres dans `config.h`.

Le nœud 1 mesure trois tensions (potentiomètres) avec l'ADC1. Il les renvoie au nœud central quand celui-ci les
demande par CAN, puis s'endort entre deux cycles.

---

## 1. Fonctionnement

```
 reset ── horloge HSI 16 MHz, SysTick, LED, ADC1
   │      (autotest CAN en silent loopback si CAN_SELFTEST = 1)
   │      CAN1 : filtre du nœud 1 (0x58C à 0x58F), interruption FIFO0
   ▼
 boucle ── trame reçue (CAN1_RX0_IRQHandler → file) ?
   │         0x58C / 0x58D / 0x58E, DLC 0 : mesure de V1 / V2 / V3
   │                                       → réponse 0x6A0 / 0x6A1 / 0x6A2 (DLC 2, mV)
   │         0x58F (réservé), trame de requête, DLC ≠ 0 : ignorée
   │
   └── aucune commande depuis CAN_NODE_IDLE_MS (500 ms) ? → sommeil
          fin d'émission → CAN en Sleep → horloges coupées → SysTick arrêté → WFI (+ ISB)
          réveil par l'interruption CAN1_RX0 (ou WFI sauté si une commande attend)
          → SysTick relancé → CAN réveillé par logiciel → ADC en marche → commande traitée
```

- **Réponse** : la mesure (VDDA, puis 8 conversions du canal) et la mise en émission prennent environ 0,35 ms,
  bien en dessous du délai d'attente du nœud central (`CAN_RESPONSE_TIMEOUT_MS`, 100 ms).
- **Délai d'inactivité** : `CAN_NODE_IDLE_MS` (500 ms, dans `can_protocol.h`) court dès le démarrage. Il est relancé à
  chaque réveil et à chaque commande valide : après un réveil, le nœud reste éveillé au moins 500 ms, même si la
  trame qui l'a réveillé est perdue pour lui. Une trame ignorée (0x58F...) ne le relance pas.

---

## 2. Modules (`Sources/`)

| Fichier | Rôle |
|---|---|
| `main.c` | Horloge, SysTick, puis `Node1_Run()` |
| `config.h` | **Tous les paramètres** : modes de test, horloges, priorités, CAN, ADC, sommeil, LED |
| `node1.c/.h` | Traitement des commandes, mise en sommeil, autotest CAN, test de l'ADC, diagnostic `Node1_Diag`, LED |
| `adc.c/.h` | ADC1 12 bits : V1, V2, V3, VDDA par VREFINT et sa calibration d'usine |
| `can.c/.h` | **Commun** — pilote CAN1 (filtre en paramètre, réception par interruption FIFO0, Sleep/réveil) |
| `gpio.c/.h` | **Commun** — broche en fonction alternative |
| `systick.c/.h` | **Commun** — base de temps 1 ms, arrêt avant le sommeil |
| `clock.c/.h` | **Commun** — SYSCLK = HSI 16 MHz sans PLL, Flash 0 WS |
| `can_protocol.h` | **Commun** — identifiants, filtres, codage des données, `CAN_NODE_IDLE_MS` |

Les fichiers **communs** sont des copies identiques de ceux du nœud central. `config.h` leur fournit les mêmes
définitions avec les mêmes valeurs (broches CAN, bit timing, priorités, SysTick...). Une modification d'un fichier
commun doit être reportée dans les trois projets.

Handlers d'interruption (noms du `startup_stm32f407xx.s`) : `CAN1_RX0_IRQHandler` (dans `can.c`) et `SysTick_Handler`.

---

## 3. Brochage

| Fonction | Broche STM32 | Mode | Relié à |
|---|---|---|---|
| CAN1_RX | PD0 | AF9 | MCP2551 broche 4 (RXD) |
| CAN1_TX | PD1 | AF9 | MCP2551 broche 1 (TXD) |
| V1 | PA1 | analogique (ADC1_IN1) | curseur du potentiomètre 1 |
| V2 | PA2 | analogique (ADC1_IN2) | curseur du potentiomètre 2 |
| V3 | PA3 | analogique (ADC1_IN3) | curseur du potentiomètre 3 |
| LED « éveillé » | PD12 | sortie | LD4 verte, sur la carte |
| Masse | GND | — | GND du MCP2551 et des potentiomètres |

- **MCP2551**, câblé comme sur le nœud central : broche 3 = VDD 5 V, 2 = VSS, 8 = Rs à la masse (high speed),
  7 = CANH, 6 = CANL. **Résistance de 120 Ω entre CANH et CANL seulement si le nœud est à une extrémité du bus**
  (il en faut une à chaque extrémité, pas plus).
- **Modules MCP2551 tout faits** : beaucoup ont déjà une résistance de 120 Ω entre CANH et CANL, souvent mise en
  service par un cavalier. Avec trois nœuds, **la retirer (cavalier ouvert) sur le module du milieu**, sinon le bus
  voit trois 120 Ω en parallèle, soit 40 Ω au lieu de 60 Ω. On peut vérifier à l'ohmmètre entre CANH et CANL, toutes
  les cartes hors tension : environ 60 Ω.
- **Potentiomètres** : extrémités entre **GND et la broche 3V** de la Discovery, **jamais le 5 V**. En mode
  analogique, les broches ne tolèrent pas le 5 V, et l'ADC ne mesure que jusqu'à VDDA (environ 3 V).
- **PA1, PA2, PA3 sont libres sur la Discovery** :
  - aucune n'a de fonction de carte dans la description CubeMX de la STM32F407G-DISC1 (pack Keil
    STM32F407G-DISC1_BSP) ;
  - le port COM virtuel du ST-LINK/V2-A n'est pas relié à PA2/PA3 par défaut
    ([forum ST](https://community.st.com/t5/stm32-mcus-boards-and-hardware/stm32f407g-disc1-does-not-support-virtual-com-i-cannot-send-data/td-p/622523)).
  Elles sont accessibles sur le connecteur P1 (nom de la broche sérigraphié sur la carte).
- Comme sur le nœud central, si le bus reste en erreur avec un câblage correct, mettre `CAN_TX_OPEN_DRAIN` à 1 et
  ajouter 4,7 kΩ entre PD1 et le 5 V : le MCP2551 demande au moins 3,5 V sur TXD.

---

## 4. Mesure des tensions (ADC1)

- ADC1 12 bits, ADCCLK = PCLK2 / 2 = 8 MHz.
- Temps d'échantillonnage de 144 cycles, soit 18 µs : adapté aux potentiomètres, et supérieur aux 10 µs exigés
  pour VREFINT.
- Une conversion est déclenchée par logiciel (`SWSTART`) à chaque commande ; la valeur retenue est la moyenne de
  8 conversions.
- **VDDA mesuré** : sur la Discovery, le STM32 est alimenté sous environ 3 V et non 3,3 V. À chaque commande :
  - VREFINT (canal 17, activé par le bit `TSVREFE` de `ADC_CCR`) est converti ;
  - **VDDA = 3300 mV × VREFINT_CAL / VREFINT**, où VREFINT_CAL est la conversion faite en usine à 30 °C sous 3,3 V,
    stockée à l'adresse **0x1FFF7A2A** (valeur confirmée par `stm32f4xx_ll_adc.h` du pack ST) ;
  - si VREFINT_CAL sort de 1300 à 1700, ou si le résultat sort de 1,8 à 3,6 V, la valeur de secours `VDDA_MV`
    (3000 mV) est utilisée, et `Node1_Diag.vdda_from_cal` vaut alors 0.
- **V = VDDA × brut / 4095**, arrondi au mV (entiers 32 bits, pas de float).
- L'ADC (`ADON`) et VREFINT (`TSVREFE`) sont arrêtés pendant le sommeil et remis en marche au réveil.

---

## 5. CAN et sommeil

| Trame | ID | Rôle |
|---|---|---|
| Commandes reçues | 0x58C, 0x58D, 0x58E | lire V1, V2, V3 (trames de données, DLC 0) |
| Réservé | 0x58F | passe le filtre, ignoré |
| Réponses émises | 0x6A0, 0x6A1, 0x6A2 | DLC 2, mV, octet 0 = poids fort (`CAN_EncodeVoltage`) |

- **Filtre** `CAN_FILTER_NODE1_FR1/FR2` (0xB1800000 / 0xFF800004) : mode masque, 32 bits, IDE vérifié, accepte
  0x58C à 0x58F.
- **Réception** : interruption FIFO0 (`FMPIE0`, `CAN1_RX0_IRQHandler`). La tension à mesurer est choisie d'après
  l'identifiant reçu (STID de `CAN_RI0R`).
- **Options `CAN_MCR`** identiques sur les 3 cartes : ABOM = 1, AWUM = 1, NART = 0, TTCM = 0, RFLM = 0, TXFP = 0.
  Le débit est de 500 kbit/s (`CAN_BTR` = 0x033A0001).

**Mise en sommeil** (`Node1_Sleep`), après `CAN_NODE_IDLE_MS` sans commande, si `USE_SLEEP = 1` :
1. attente de la fin de l'émission en cours (boîtes d'émission vides). Après `CAN_TX_DONE_TIMEOUT_MS` (20 ms),
   une réponse jamais acquittée est abandonnée (ABRQ) ;
2. contrôleur CAN en Sleep : `SLEEP`, puis attente de `SLAK`. AWUM = 1 le réveillera sur activité du bus.
   Si la demande échoue (délai dépassé), les étapes 3 à 6 sont sautées ;
3. ADC arrêté, LED éteinte ;
4. horloges coupées pendant le Sleep, sauf celles de CAN1 et de son port GPIO :
   - `RCC_AHB1LPENR` = GPIOD seulement (Flash, SRAM et DMA coupés pendant le sommeil) ;
   - `RCC_APB1LPENR` = CAN1 seulement ;
   - `RCC_AHB2LPENR`, `RCC_AHB3LPENR` et `RCC_APB2LPENR` = 0 ;
5. SysTick arrêté, sinon il réveillerait le processeur chaque milliseconde ;
6. `WFI` avec `SLEEPDEEP = 0` (mode Sleep), interruptions masquées pendant le dernier test de la file :
   - si une commande est arrivée entre la fin du délai d'inactivité et l'entrée en Sleep du contrôleur, elle est
     gardée et le `WFI` est sauté ;
   - sinon, `WFI` est suivi de `__ISB()`. C'est une précaution : le `WFI` est exécuté interruptions masquées, avec
     DBG_SLEEP actif en débogage, conditions dans lesquelles un défaut non répertorié par ST a été observé sur des
     STM32L4 ([cliffle.com/blog/stm32-wfi-bug](https://cliffle.com/blog/stm32-wfi-bug/)) ;
7. **sortie unique**, que le `WFI` ait été exécuté ou non, et même si la demande de Sleep a échoué, avant tout
   traitement de commande :
   - SysTick relancé en premier, parce que les délais maximaux en dépendent ;
   - contrôleur CAN réveillé par logiciel avec `CAN1_WakeUp()` : `SLEEP = 0`, puis attente de `SLAK = 0` pendant au
     plus `CAN_INIT_TIMEOUT_MS`. Sans cela, une demande de Sleep restée en attente ferait entrer le contrôleur en
     Sleep à la fin de la réception en cours. Si le réveil échoue, `can_status` passe à 2 et CAN1 est réinitialisé
     par la boucle principale ;
   - ADC remis en marche, LED rallumée.

Au retour, la boucle principale relance le délai d'inactivité : le nœud reste éveillé au moins `CAN_NODE_IDLE_MS`
après chaque réveil. Avant, un réveil sans commande valide (trame perdue, ou réveil du contrôleur qui échoue et
vide la file) renvoyait aussitôt le nœud en sommeil : la LED ne s'allumait que quelques microsecondes.

**Réveil** : par l'interruption de réception CAN1_RX0, et non par WKUI.
1. La première trame du bus réveille le contrôleur (AWUM) mais elle est perdue pour lui.
2. Si personne ne l'a acquittée, le nœud central la retransmet (NART = 0). Sinon, il renvoie la commande 100 ms
   plus tard.
3. Cette trame-là arrive dans le FIFO0 et l'interruption réveille le processeur.
4. Sortie de la routine (étape 7), puis traitement de la commande.

---

## 6. Réglages Keil

Le projet `noued1.uvprojx` est configuré comme celui du nœud central. Les 15 fichiers de `Sources/` sont dans
« Source Group 1 ».

| Réglage | Valeur |
|---|---|
| Device | STM32F407VGTx (pack Keil STM32F4xx_DFP 2.16.0) |
| RTE | CMSIS::CORE et Device::Startup (identiques au nœud central : `SystemInit()` ne touche pas au RCC) |
| Compilateur | Arm Compiler 6, langage C99 |
| Include Paths (C/C++) | `.\Sources` |
| Define | rien à ajouter : `STM32F407xx` est fourni par le pack |
| Debug | ST-Link Debugger |
| Flash Download | Erase Sectors, Program, Verify et **Reset and Run** |

- **Build** : 0 erreur, 0 avertissement.
- **Taille avec la configuration par défaut** : 3 688 octets de Flash (code 3 226, constantes 458, données
  initialisées 4) et 1 808 octets de RAM (pile de 1 Ko et tas de 512 octets du startup compris).
- **Pile** : la pile maximale mesurée est de 72 octets.
- **Variantes** : toutes les combinaisons d'options (`CAN_SELFTEST`, `NODE1_ADC_TEST`, `USE_SLEEP`, `USE_LEDS`,
  `CAN_TX_OPEN_DRAIN`, `CAN_RX_PULLUP`) compilent sans avertissement.
- **Débogage pendant le sommeil** : le fichier `DebugConfig\Target_1_STM32F407VGTx.dbgconf` écrit
  `DbgMCU_CR = 0x7`, dont DBG_SLEEP, à chaque session : la sonde reste connectée pendant le sommeil. En revanche,
  l'horloge de la SRAM est coupée pendant le Sleep : la fenêtre Watch peut ne pas se rafraîchir tant que le nœud
  dort. Arrêter le programme (Stop) pour lire les valeurs. `DBGMCU_CR` n'est remis à 0 que par une coupure
  d'alimentation, pas par RESET : DBG_SLEEP reste actif après la session (voir l'étape 6).

---

## 7. Diagnostic : `Node1_Diag` (fenêtre Watch, View → Periodic Window Update)

| Champ | Signification |
|---|---|
| `state` | 1 = éveillé, 0 = endormi |
| `can_status` | 0 = OK, 1 = mode initialisation refusé, 2 = bus non récessif (nouvel essai toutes les `CAN_INIT_RETRY_MS`) |
| `can_selftest` | 0 = non lancé, 1 = OK, 2 = 0x58C non reçue, 3 = 0x6A0 acceptée à tort, 4 = autotest impossible |
| `last_id` | dernier identifiant reçu (STID de `CAN_RI0R`) |
| `v_mv[0..2]` | dernière mesure de V1, V2, V3 en mV |
| `vdda_mv`, `vdda_from_cal` | VDDA mesuré ; 1 si calculé avec VREFINT_CAL, 0 si valeur de secours |
| `commands`, `responses`, `wakeups` | commandes valides reçues, réponses mises en émission, réveils du processeur |
| `ignored` | trames ignorées (0x58F, requête, DLC non nul) |
| `can_errors` | erreurs CAN : échec de `CAN1_Init`, de la mise en Sleep ou du réveil du contrôleur, réponse sans boîte libre ou abandonnée faute d'acquittement, contrôleur error-passive ou bus-off |

**Sans débogueur** (`USE_ERROR_LED = 1` dans `config.h`, 0 par défaut) : la LED rouge PD14 s'allume à la première
erreur CAN (voir `can_errors`) et s'éteint à la réponse suivante mise en émission.

---

## 8. Procédure de test, étape par étape

### Étape 1 — Horloge
- Peripherals → System Viewer → RCC : `CFGR.SWS = 0` (HSI), `HPRE = PPRE1 = PPRE2 = 0`, `CR.PLLON = 0`.
- FLASH : `ACR.LATENCY = 0`.
- Watch : `SystemCoreClock = 16000000`.
- SysTick : `LOAD = 0x3E7F` (15999).

### Étape 2 — ADC seul
- Mettre `NODE1_ADC_TEST = 1` : le programme mesure V1, V2, V3 et VDDA toutes les 200 ms, sans CAN ni sommeil,
  et la LED verte clignote.
- Watch : `Node1_Diag.v_mv[0..2]` suit les potentiomètres, de 0 à environ 3000 mV.
  `vdda_mv` vaut environ 2900 à 3000 mV, avec `vdda_from_cal = 1`.
- Comparer au multimètre entre chaque curseur et GND : on attend un écart de quelques dizaines de mV au plus.
- Remettre `NODE1_ADC_TEST = 0`.

### Étape 3 — Autotest CAN (sans transceiver)
- Mettre `CAN_SELFTEST = 1`. Au démarrage, CAN1 est initialisé en silent loopback : il reçoit ses propres trames et
  la broche CAN_TX reste récessive.
  1. Une trame 0x58C (DLC 0) est envoyée. Elle doit passer le filtre et arriver dans le FIFO0 par
     `CAN1_RX0_IRQHandler`.
  2. Une trame 0x6A0 (DLC 2) est envoyée. Elle est bien émise, mais le filtre doit la rejeter.
- On attend `can_selftest = 1`. CAN1 est ensuite réinitialisé en mode normal. Pour en sortir, il doit voir 11 bits
  récessifs sur PD0 (CAN1_RX), et `can_status` dépend donc de PD0 :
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
- Relier les deux MCP2551 (CANH-CANH, CANL-CANL, 120 Ω à chaque extrémité, masses communes). Prendre
  `USE_SLEEP = 0` pour commencer.
- À chaque cycle du nœud central (30 s) :
  - `commands` et `responses` augmentent de 3, et `last_id = 0x58E` ;
  - le LCD du nœud central affiche les mêmes valeurs que `v_mv[0..2]` ;
  - V1, V2 et V3 sont publiées en MQTT.
- Tourner un potentiomètre : la valeur change au cycle suivant.

### Étape 5 — Sommeil et réveil
- `USE_SLEEP = 1`. À chaque cycle du nœud central (toutes les 30 s), la LED verte s'allume au début du cycle, en
  même temps que celle du nœud 2, reste allumée environ 0,5 s, puis s'éteint : le nœud dort, et `state = 0` si on
  arrête le programme pendant le sommeil.
- `wakeups` augmente de 1 à chaque cycle. V1, V2 et V3 restent valides sur le nœud central, même si la trame qui
  réveille le nœud est perdue (retransmission ou nouvel essai du nœud central).
- À l'oscilloscope sur CANH/CANL, on peut voir la première commande répétée (pas d'acquittement) lorsque les deux
  nœuds dorment.

### Étape 6 — Consommation
- **Préparation** :
  - mettre `USE_LEDS = 0`. Sinon le courant de la LED, qui sort de PD12, passe par JP1 et gonfle la mesure en mode
    éveillé ;
  - programmer la carte, **débrancher puis rebrancher l'USB**, et mesurer **sans lancer de session de débogage**.
    `DBGMCU_CR` n'est remis à 0 que par une coupure d'alimentation, pas par RESET. Après une session de débogage,
    DBG_SLEEP reste à 1 et maintient HCLK pendant le Sleep, ce qui fausse la mesure.
- Ampèremètre à la place du cavalier JP1 (IDD) de la Discovery : il mesure la consommation du STM32.
- Comparer `USE_SLEEP = 0` (toujours éveillé) et `USE_SLEEP = 1` (pendant le sommeil). En mode Sleep, le HSI et le
  régulateur restent actifs, mais le cœur, la Flash, la SRAM et les périphériques autres que CAN1 et GPIOD sont
  arrêtés : la consommation baisse nettement.
- **Non comptés dans la mesure** : le MCP2551, alimenté en 5 V, et les potentiomètres. Ceux-ci sont alimentés par la
  broche 3V, en amont de JP1 (manuel de la Discovery, UM1472) : leur courant ne passe pas par l'ampèremètre, et on
  peut les laisser branchés. Ils seraient comptés s'ils étaient reliés à une broche VDD des connecteurs, côté STM32,
  après JP1.
- **Compté** : le courant de la LED. Il sort de PD12, donc du VDD du STM32, qui passe par JP1 : d'où
  `USE_LEDS = 0` (voir la préparation).

---

## 9. Dépannage

| Symptôme | Piste |
|---|---|
| `can_status = 2` | PD0 (CAN_RX) ne voit pas 11 bits récessifs : MCP2551 non alimenté en 5 V, CANH/CANL inversés ou en court-circuit, ou transceiver absent avec `CAN_RX_PULLUP = 0` (PD0 en l'air : résultat indéterminé ; pour un essai sans transceiver, mettre `CAN_RX_PULLUP = 1`, puis revenir à 0 avant de brancher le MCP2551) |
| `can_selftest = 2` ou `3` | Filtre ou interruption : vérifier que les fichiers communs sont identiques à ceux du nœud central |
| Le nœud central affiche `--` pour V1 à V3, `commands = 0` | Aucune commande reçue : câblage du bus, résistances de 120 Ω, débit (même `config.h` CAN sur les 2 cartes) |
| `commands` augmente mais le nœud central reste à `--` | Réponse non reçue par le nœud central : `responses`, bus en erreur (essayer `CAN_TX_OPEN_DRAIN = 1`) |
| Fonctionne avec `USE_SLEEP = 0` mais pas avec 1 | Réveil : vérifier `wakeups` ; le nœud central doit faire ses nouvelles tentatives (`CAN_MAX_ATTEMPTS` = 3) |
| `v_mv` bloqué vers 3000 mV ou à 0 | Curseur non relié, potentiomètre mal câblé, ou broche erronée (PA1, PA2, PA3) |
| Valeurs qui fluctuent | Ajouter 100 nF entre chaque entrée et GND ; potentiomètre de valeur trop élevée (> 50 kΩ) |
| `vdda_from_cal = 0` | Calibration absente ou incohérente : régler `VDDA_MV` sur la tension mesurée au multimètre |
| LED toujours allumée | `USE_SLEEP = 0`, `can_status` différent de 0 (le nœud reste éveillé), ou commandes reçues sans arrêt |
| Watch figée pendant le sommeil | Normal : l'horloge de la SRAM est coupée en Sleep. Arrêter le programme pour lire |
| Consommation en sommeil plus forte que prévu | DBG_SLEEP resté à 1 après un débogage : débrancher puis rebrancher l'USB et mesurer sans session de débogage ; mettre `USE_LEDS = 0` |
| Bus en erreur avec trois nœuds | Résistance de 120 Ω du module MCP2551 du milieu restée en service (40 Ω entre CANH et CANL au lieu de 60 Ω) |
| Keil ne se connecte plus | Maintenir RESET au lancement du chargement, ou « Connect: under Reset » dans ST-Link Settings |
