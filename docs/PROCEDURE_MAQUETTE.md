# Procédure maquette moteur — BeagleBone Black + PREEMPT_RT

Ce guide sert à préparer **à la maison**, puis à faire fonctionner **au laboratoire**, la maquette moteur (moteur Pittman, encodeur(s), potentiomètre, pont en H, FTDI) avec ta BeagleBone Black. Il faut le suivre **dans l'ordre, sans sauter d'étape**.

---

## Comment utiliser ce guide

**Où taper chaque commande ?** Chaque commande indique le terminal à utiliser :
- 🖥️ **PC** : ton Ubuntu. L'invite affiche `utilisateur@pc` (ton nom d'utilisateur et le nom de ton PC).
- 🟦 **BBB** : la BeagleBone, après `ssh debian@192.168.7.2`. L'invite affiche `debian@BeagleBone`.

👉 **Regarde l'invite avant chaque Entrée.** La moitié des erreurs de cette session venaient de commandes tapées dans le mauvais terminal.

**Dans quelle phase ?**
- 🏠 **MAISON** : faisable sans la maquette.
- 🔬 **LABO** : nécessite la maquette.

**Format de chaque étape** : *Objectif* → *Où* → *Commande* → *Attendu* → *Vérification*. **Ne passe pas à l'étape suivante tant que la vérification n'est pas bonne.** Si le résultat diffère, arrête-toi et note la sortie complète.

**Sur la fiabilité des informations**, ce guide distingue toujours trois cas :
- ✅ **Confirmé** : vérifié sur ta carte pendant cette session, ou lu dans le code de l'an dernier.
- 🔶 **Hypothèse** : vu sur les photos ou plausible, mais pas vérifié.
- ❓ **Inconnu** : à mesurer ou à lire au laboratoire.

---

## Ce qu'on sait déjà (récapitulatif)

### Ta carte (✅ vérifié dans cette session)

| Élément | Valeur |
|---|---|
| Accès | `ssh debian@192.168.7.2` par le câble USB |
| Noyau | `6.12.111-bone-rt-r73`, `PREEMPT_RT` (`CONFIG_PREEMPT_RT=y`, compilé avec GCC 12.2.0) |
| Deuxième noyau installé | `6.12.111-bone73` (standard, sert au benchmark) |
| libgpiod | Système : v1.6.3 (outils `gpioinfo`, `gpioget`, `gpioset`, `gpiofind`). Nos programmes utilisent la **v2**, avec `~/lib/libgpiod.so.3` |
| Banques GPIO | gpiochip0 = GPIO1, gpiochip1 = GPIO2, gpiochip3 = GPIO0. Lignes confirmées : P9_11 = `gpiochip3 30`, P9_12 = `gpiochip0 28`, P9_14 = `gpiochip0 18`, P8_10 = `gpiochip1 4`. ⚠️ `gpiofind P9_11` **échoue** : la ligne s'appelle `"P9_11 [uart4_rxd]"`. Vérifier un nom avec `gpioinfo \| grep P9_xx` |
| PWM | `pwmchip0` = EHRPWM1 (48302200). `pwm0` = **P9_14**, `pwm1` = P9_16. Overlay `BB-EHRPWM1-P9_14-P9_16.dtbo` (uEnv `addr0`) |
| ADC | `iio:device0`, 12 bits (0–4095), **1,8 V maximum**. AIN3 = **P9_38**, VDD_ADC = P9_32, GNDA_ADC = P9_34 |
| Overlay du module | `SpeedMmeas.dtbo` (uEnv `addr1`) : entrée **P9_11** (GPIO0_30, IRQ 64), sortie **P8_10** (GPIO2_4). Installé **uniquement** pour le noyau RT |
| Modules noyau | `~/ker_mod_speedMM/speed_measure.ko` (période → `/proc/SpeedM_dev`) et `~/ker_mod_pwm_duty/pwm_duty.ko`. Ils utilisent le **même overlay** : **un seul chargé à la fois** |
| En-têtes noyau | Installés pour le noyau RT (compilation des modules sur la carte) |
| Pièges déjà rencontrés | La veille `mpu_gate` (130 µs) retarde les IRQ. Le thread d'IRQ a la priorité 50 par défaut. Pas d'Internet sur la carte. Horloge fausse (pas de pile) |

### Le projet de l'an dernier (✅ lu dans les fichiers)

| Élément | Ce que dit le code | Fichier |
|---|---|---|
| Commande moteur | PWM sur **P9_14**, période **10 ms** | `PWM_26/PWM.c` (an dernier, non inclus dans le livrable), tables de `annee_derniere/customlib` |
| Mesure de vitesse | Impulsions de l'encodeur sur **P9_11** → module → `/proc/SpeedM_dev` = **période entre deux fronts montants, en ns** | `ker_mod_speedMM/` |
| Consigne | Potentiomètre sur **AIN3 (P9_38)** | `pwm/pwm.c`, `pthread_TIM_FF.c` (an dernier, non inclus dans le livrable) |
| Régulation | `customlib` : `pid_update(consigne, mesure, dt_ns)`, `inter_lin(T)`, `setMotorSpeed(val, min, max)`. Le dernier ne fait que **borner** la valeur (vérifié au désassemblage) | `~/beaglebone-rt-motor-control/annee_derniere/customlib/` |
| Table vitesse → PWM | 50 points : **T = 47854 → 11613** (période de l'encodeur, unité à confirmer) ↔ **rapport cyclique = 2 160 000 → 10 000 000 ns** (21,6 % → 100 % d'une période de 10 ms) | `x_tab` / `y_tab` dans `libcustomlib.a` |
| Consigne → vitesse | `Speed = (((minS - maxS) * adc) >> 12) + maxS`, avec `maxS = 47854`, `minS = 11613` | `in_main_code_put.txt` |
| Gains PID notés | `KP = 61000`, `KI = 19000`, `KD = 2190`. Les commentaires (« 2.0 », « 0.1 », « 0.3 ») ne sont **pas cohérents entre eux** : l'échelle est inconnue | `in_main_code_put.txt` |
| **Absent du code** | ❌ Aucune broche de **sens** pour le pont en H. ❌ Aucune liaison **série / FTDI**. ❌ Le **programme principal** de régulation n'a pas été retrouvé | — |

---

## ✅ Ce qui a été trouvé au labo (30/11/2026) — à lire en premier

Les hypothèses des sections suivantes ont été vérifiées. **Ce tableau fait foi.**

| Élément | Résultat |
|---|---|
| Carte d'interface | Plaque marron enfichée sur **P9_1 à P9_16** (connecteur 2 × 8), avec un connecteur femelle de recopie sur le dessus. **On ne débranche rien** : tout s'identifie par la mesure |
| Potentiomètre | **AIN3 (P9_38)**, plage 5 → 4094 sur toute la course, alimenté par la carte |
| Encodeur | **Deux voies : P9_11 (A) et P9_13 (B)**, alimenté par la BeagleBone, niveaux 3,3 V corrects (adaptés par la carte d'interface). Nappe blanche à 4 fils du moteur → connecteur 4 broches de la carte d'interface |
| Résolution | Signal très divisé : **≈ 0,8 impulsion par tour moteur** (mesure à la main, imprécise). La vitesse est donc exprimée en **impulsions/s (Hz)** |
| Pont en H | **La PWM seule (P9_14) suffit** : le sens est câblé. Les broches P9_12 et P9_15 sont lues à 1 et ne sont pas utilisées |
| Table de l'an dernier | `x_tab` est en **µs** : 47 854 → 11 613 µs, soit **20,9 → 86,1 Hz** ; PWM 2,16 → 10 ms |
| LED de `pthread_TIM_ADC_PWM_FF_10ms` | Déplacée sur **P8_7** (P9_12 passe par la carte d'interface) |
| FTDI | Absent de la maquette lors de la séance : non testé |
| Freinage au doigt sur la grande roue | Sans effet mesurable. **Freiner la petite poulie** avec un chiffon, à consigne basse (25 Hz), ou utiliser la perturbation simulée `-P` |

### Lancer la régulation (version finale)

1. **Sur la carte**, après chaque démarrage, charge le module de mesure :
   ```bash
   sudo insmod ~/ker_mod_pwm_duty/pwm_duty.ko && cat /proc/pwm_duty
   ```
2. **Sur la carte**, avec l'alimentation du moteur allumée, lance la régulation PI au potentiomètre :
   ```bash
   cd ~ && sudo ./regul_pid
   ```
   `q` arrête le programme et coupe la PWM. Options utiles : `-p 0 -i 0` (boucle ouverte), `-c 40` (consigne fixe), `-P -1000000:5:10` (perturbation simulée), `-N` (boucle non temps réel), `-T 20` (durée), `-o fichier.csv`.

Le binaire se compile sur le PC avec `make` dans `regul_pid/`, puis se copie sur la carte : `scp ~/beaglebone-rt-motor-control/regul_pid/build/regul_pid debian@192.168.7.2:~/`. Les résultats sont dans `regul_pid/rapport/rapport_regulation.pdf`.

Les sections 1 à 14 ci-dessous sont **le guide de préparation d'origine**, rédigé avant la séance. Il est conservé pour la démarche, mais le tableau ci-dessus le remplace pour le câblage.

---

# PARTIE 🏠 MAISON

Prérequis : **le benchmark cyclictest est terminé**, et la carte est **revenue sur le noyau RT** (étape 7 de `benchmark_rt/PROCEDURE.md`).

## 1. Inventaire et identification des composants

**Photos de la maquette** (dossier `images/`) :

| Vue de dessus | Vue avant | Vue de côté |
|---|---|---|
| ![Maquette, vue de dessus](images/maquette_dessus.jpg) | ![Maquette, vue avant](images/maquette_avant.jpg) | ![Maquette, vue de côté](images/maquette_cote.jpg) |
| BBB en haut ; moteur PITTMAN en bas ; courroie S2M180 et grand disque à gauche ; pont en H (carte rouge) à droite | Potentiomètre au centre ; plaque marron (DIP-16) ; fourche optique en haut | Moteur, circuit vert et nappe à l'arrière du moteur ; plaques empilées |

**Objectif** : lister ce qui est sûr, ce qui est supposé, et ce qu'il faudra relever au labo. Rien à exécuter dans cette étape.

| # | Composant | Identification | Statut | À relever au labo |
|---|---|---|---|---|
| 1 | Carte de commande | BeagleBone Black (photo 3 : « AM335x », « beagleboard.org ») | ✅ | — |
| 2 | Moteur | Marque **PITTMAN** lisible sur l'étiquette. Tension (« … VDC ») et référence complète illisibles | ✅ marque / ❓ modèle | Référence complète et **tension nominale** sur l'étiquette |
| 3 | Encodeur A | **Grand disque noir gradué + fourche optique** (capteur noir en U sur une bande de circuit marron) | 🔶 | Référence du capteur, nombre de fentes du disque, tension d'alimentation, type de sortie |
| 4 | Encodeur B | **Circuit vert à l'arrière du moteur + nappe blanche à 5 fils** (disposition typique d'un encodeur intégré : A, B, index, Vcc, GND) | 🔶 | Brochage de la nappe, nombre de canaux, impulsions par tour |
| 5 | Transmission | **Courroie crantée marquée S2M180**, du moteur au grand disque | ✅ (marquage lisible) | Nombre de dents des deux poulies (rapport de réduction) |
| 6 | Potentiomètre | Gros bouton sur la plaque à trous | ✅ présence / ❓ valeur | Valeur en kΩ, broches reliées à la BBB (doit être alimenté en **1,8 V**, P9_32) |
| 7 | Pont en H | **Carte rouge** avec 2 condensateurs **220 µF 35 V**, borniers bleus, sérigraphie `5V+ / GND` (aspect d'un module L298N) | 🔶 | **Référence du circuit intégré**, entrées utilisées (ENA / IN1 / IN2 ou PWM / DIR), alimentation |
| 8 | **FTDI** | Convertisseur USB ↔ série. **Il est présent sur la maquette (confirmé par toi)**, mais pas identifiable sur les photos. Ce n'est **pas** la LED bleue : celle-ci est sur la prise **Ethernet** de la BBB (`LINK-PP`) | ✅ présence / ❓ référence | Référence (FT232RL…), **côté USB relié à quoi** (PC ? port USB Host de la BBB ?), **côté TTL relié à quoi** (broches UART de la BBB ? J1 ? autre carte ?), **niveau logique 3,3 V ou 5 V** (cavalier) |
| 9 | Carte de conditionnement | Plaque marron avec **un circuit DIP 16 broches**, des résistances et 2 petits composants noirs | 🔶 | Référence du DIP-16, rôle (adaptation de niveau des encodeurs ?) |
| 10 | Petit module rouge avec bobine | Près du port USB Host de la BBB | 🔶 convertisseur de tension, ou peut-être le FTDI | Référence, tensions d'entrée et de sortie |
| 11 | Alimentation | Bornier vert/orange côté moteur, boîtier noir sous la BBB, jack 5 V de la BBB | 🔶 | Tension et courant de chaque alimentation |

**Vérification** : imprime ce tableau. Au labo, remplis la colonne « À relever » **avant** l'étape 7.

---

## 2. Vérification de l'environnement Linux et du noyau PREEMPT_RT

### 2.1 La carte répond

- **Objectif** : vérifier que la liaison USB-réseau fonctionne.
- **Où** : 🖥️ PC
```bash
ping -c 3 192.168.7.2
```
- **Attendu** : `3 packets transmitted, 3 received, 0% packet loss`.
- **Vérification** : si le résultat est `100% packet loss`, rebranche le câble USB et attends 1 minute.

### 2.2 Connexion

- **Où** : 🖥️ PC
```bash
ssh debian@192.168.7.2
```
- **Attendu** : l'invite devient `debian@BeagleBone:~$`.
- **Vérification** : si un message `REMOTE HOST IDENTIFICATION HAS CHANGED` apparaît, lance **sur le PC** `ssh-keygen -f ~/.ssh/known_hosts -R 192.168.7.2`, puis reconnecte-toi.

### 2.3 Le bon noyau tourne

- **Objectif** : vérifier qu'on est sur le noyau RT, le seul qui a l'overlay et les modules.
- **Où** : 🟦 BBB
```bash
uname -r; uname -v | grep -o PREEMPT_RT
```
- **Attendu** : `6.12.111-bone-rt-r73`, puis `PREEMPT_RT`.
- **Vérification** : si c'est `6.12.111-bone73`, reviens sur le noyau RT avec `cd ~/benchmark_rt && sudo ./switch_kernel.sh 6.12.111-bone-rt-r73 && sudo reboot`, puis recommence à 2.2.

### 2.4 L'option RT est bien compilée dans le noyau

- **Où** : 🟦 BBB
```bash
grep -E '^CONFIG_PREEMPT_RT=' /boot/config-$(uname -r)
```
- **Attendu** : `CONFIG_PREEMPT_RT=y`.

### 2.5 Mettre la carte à l'heure (facultatif, utile pour les journaux)

- **Objectif** : la carte n'a pas de pile, son horloge repart d'une ancienne date à chaque démarrage. La commande envoie l'heure du PC à la carte.
- **Où** : 🖥️ PC (**pas** dans le terminal de la carte)
```bash
ssh -t debian@192.168.7.2 "sudo date -u -s @$(date -u +%s)"
```
- **Attendu** : la date du jour s'affiche, en UTC.
- **Vérification** : 🟦 BBB : `date` donne la même heure que le PC, à une heure près (fuseau horaire).

---

## 3. Vérification des GPIO, PWM, ADC, UART, FTDI et interruptions

Toutes ces commandes **ne font que lire**.

### 3.1 GPIO : les puces existent et tu as les droits

- **Où** : 🟦 BBB
```bash
ls -l /dev/gpiochip*; id | grep -o '(gpio)'
```
- **Attendu** : `gpiochip0` à `gpiochip3` (`root gpio`), puis `(gpio)`.

### 3.2 GPIO : les broches utilisées par l'an dernier sont libres

- **Où** : 🟦 BBB
```bash
gpioinfo | grep -E '"P9_11|"P9_12|"P9_14|"P8_10'
```
- **Attendu** :
  - une ligne pour chaque broche : P9_11, P9_12, P8_10 ;
  - toutes les lignes `unused`, et P9_14 porte `[ehrpwm1a]`.
- **Vérification** : si une ligne est `[used]`, un module ou un programme la tient encore. Vérifie avec `lsmod | grep -E 'speed_measure|pwm_duty'`.

### 3.3 PWM : le bon contrôleur est en place

- **Où** : 🟦 BBB
```bash
readlink -f /sys/class/pwm/pwmchip0; ls /sys/class/pwm/pwmchip0/
```
- **Attendu** : un chemin qui contient **`48302200.pwm`**, puis `export npwm …` (et `pwm0 pwm1` s'ils sont déjà exportés).

### 3.4 ADC : le convertisseur répond

- **Où** : 🟦 BBB
```bash
cat /sys/bus/iio/devices/iio:device0/name; cat /sys/bus/iio/devices/iio:device0/in_voltage3_raw
```
- **Attendu** : le nom du convertisseur (de la forme `TI-am335x-adc…`), puis un nombre entre 0 et 4095. Sans potentiomètre branché, la broche est « en l'air » et la valeur ne veut rien dire.

### 3.5 Interruptions : celles des GPIO existent

- **Où** : 🟦 BBB
```bash
grep -E 'gpio' /proc/interrupts | head
```
- **Attendu** : des lignes `…gpio`. Si `speed_measure` est chargé, la ligne `64: … 44e07000.gpio 30 Edge SpeedM_irq` apparaît.

### 3.6 UART : les ports série présents

- **Où** : 🟦 BBB
```bash
ls -l /dev/ttyS* /dev/ttyUSB* 2>&1 | head; ls /dev/bone/uart/ 2>&1
```
- **Attendu** : au moins `/dev/ttyS0`, la console UART0 sur le connecteur **J1**. `/dev/ttyUSB*` est normalement **absent** tant qu'aucun FTDI n'est branché sur la BBB.
- **Note** : `/dev/bone/uart/` peut ne pas exister sur cette image. Ce n'est pas une erreur.

### 3.7 UART : les overlays disponibles (pour un FTDI relié aux broches série de la BBB)

- **Où** : 🟦 BBB
```bash
ls /boot/dtbs/$(uname -r)/overlays/ | grep -iE 'uart'
```
- **Attendu** : des fichiers du type `BB-UART1-00A0.dtbo`, `BB-UART2-…`, `BB-UART4-…`. **Note leurs noms exacts.**
- **Rappel des broches UART sur les connecteurs** :

| UART | TX | RX | Remarque |
|---|---|---|---|
| UART0 | J1 broche 5 | J1 broche 4 | Console Linux, J1 est le connecteur 6 broches près de P9 |
| UART1 | P9_24 | P9_26 | |
| UART2 | P9_21 | P9_22 | |
| UART4 | P9_13 | **P9_11** | ⚠️ **P9_11 est l'entrée de l'encodeur** : conflit si la maquette utilise UART4 |

### 3.8 FTDI : le pilote existe dans le noyau

- **Objectif** : savoir si la BBB peut reconnaître un FTDI branché sur son port USB Host.
- **Où** : 🟦 BBB
```bash
grep -E '^CONFIG_USB_SERIAL=|^CONFIG_USB_SERIAL_FTDI_SIO=' /boot/config-$(uname -r); /sbin/modinfo ftdi_sio 2>&1 | head -3
```
- **Attendu** : `=m` ou `=y` pour les deux options, puis la fiche du module `ftdi_sio` (`filename: …ftdi_sio.ko…`).
- **Vérification** : si les deux options sont **absentes**, le FTDI **ne pourra pas** être branché sur la BBB. Il faudra le brancher sur le PC. **On ne recompile pas le noyau.**

### 3.9 Outils série disponibles

- **Où** : 🟦 BBB, puis 🖥️ PC (la même commande dans chacun)
```bash
which stty picocom minicom screen
```
- **Attendu** : `stty` est toujours présent, et il suffit côté BBB. Pour le PC, l'outil manquant éventuel s'installe à l'étape 5.

### 3.10 Sur le PC : droits sur les ports série

- **Où** : 🖥️ PC
```bash
groups | grep -o dialout
```
- **Attendu** : `dialout`. Si rien ne s'affiche, voir l'étape 5.3.

---

## 4. Vérification des pilotes, bibliothèques, modules et overlays

### 4.1 Bibliothèque libgpiod v2

- **Où** : 🟦 BBB
```bash
ls -l ~/lib/libgpiod.so.3*
```
- **Attendu** : le fichier `libgpiod.so.3…` existe.

### 4.2 Overlay du module appliqué

- **Où** : 🟦 BBB
```bash
cat /proc/device-tree/SpeedM_device/compatible; echo; grep -n 'uboot_overlay_addr[01]' /boot/uEnv.txt
```
- **Attendu** : `MP_emb,sm-pulse`, puis `uboot_overlay_addr0=BB-EHRPWM1-P9_14-P9_16.dtbo` et `uboot_overlay_addr1=SpeedMmeas.dtbo`.

### 4.3 Module speed_measure prêt pour ce noyau

- **Où** : 🟦 BBB
```bash
ls -l ~/ker_mod_speedMM/speed_measure.ko && /sbin/modinfo ~/ker_mod_speedMM/speed_measure.ko | grep vermagic
```
- **Attendu** : `vermagic: 6.12.111-bone-rt-r73 preempt mod_unload ARMv7 …`.
- **Vérification** : si le fichier manque, recompile-le **sur la carte** : `cd ~/ker_mod_speedMM && make`.

### 4.4 Aucun module de mesure chargé pour l'instant

- **Où** : 🟦 BBB
```bash
lsmod | grep -E 'speed_measure|pwm_duty' || echo "aucun module de mesure charge"
```
- **Attendu** : `aucun module de mesure charge`.
- **Vérification** : sinon, décharge-le avec `sudo rmmod pwm_duty` ou `sudo rmmod speed_measure`.

### 4.5 La bibliothèque customlib de l'an dernier est utilisable

- **Objectif** : vérifier qu'elle se lie avec notre chaîne de compilation. Elle est compilée en ARMv7 hard-float, comme nos programmes : c'est confirmé.
- **Où** : 🖥️ PC
```bash
ls -l ~/beaglebone-rt-motor-control/annee_derniere/customlib/lib/libcustomlib.a ~/beaglebone-rt-motor-control/annee_derniere/customlib/include/customlib.h
```
- **Attendu** : les deux fichiers existent. On ne s'en servira qu'à l'étape 13.

### 4.6 Préparer les programmes de test (déjà fait, à vérifier)

- **Objectif** : `pthread_TIM_ADC_PWM_FF` se compile en deux versions. La version normale (`make`) a une PWM à 1 kHz. **La version maquette (`make maquette`) a une PWM de période 10 ms** et sa LED sur P8_7.
- **Où** : 🖥️ PC
```bash
ls -l ~/beaglebone-rt-motor-control/pthread_TIM_ADC_PWM_FF/build/
```
- **Attendu** : `pthread_TIM_ADC_PWM_FF` et `pthread_TIM_ADC_PWM_FF_10ms`.
- **Si elles manquent** (elles ne sont pas livrées compilées), compile-les **sur le PC** :
  ```bash
  cd ~/beaglebone-rt-motor-control/pthread_TIM_ADC_PWM_FF && make && make maquette
  ```

### 4.7 Copier la version 10 ms sur la carte

- **Où** : 🖥️ PC
```bash
scp ~/beaglebone-rt-motor-control/pthread_TIM_ADC_PWM_FF/build/pthread_TIM_ADC_PWM_FF_10ms debian@192.168.7.2:~/
```
- **Vérification** : 🟦 BBB : `ls -l ~/pthread_TIM_ADC_PWM_FF_10ms`.

---

## 5. Installation des éléments manquants (seulement si une vérification a échoué)

**Règle : on n'installe rien qui ne soit justifié par un échec des étapes 3 et 4. On ne modifie pas le noyau.**

| Échec constaté | Action | Où |
|---|---|---|
| 4.3 : `speed_measure.ko` manque | `cd ~/ker_mod_speedMM && make` | 🟦 BBB |
| 4.1 : `libgpiod.so.3` manque | `scp ~/beaglebone-rt-motor-control/libgpiod-arm/lib/libgpiod.so.3 debian@192.168.7.2:~/lib/` | 🖥️ PC |
| 3.9 : pas d'outil série **sur le PC** (et le FTDI sera branché sur le PC) | Étape 5.2 | 🖥️ PC |
| 3.10 : pas dans le groupe `dialout` | Étape 5.3 | 🖥️ PC |
| 3.8 : pas de pilote FTDI dans le noyau | **Rien à installer** : brancher le FTDI côté PC | — |
| Outil série **sur la BBB** | **Inutile** : `stty` + `cat` suffisent, voir l'étape 10 | — |

### 5.2 Installer picocom sur le PC (seulement si 3.9 a échoué côté PC)

- **Où** : 🖥️ PC
```bash
sudo apt install -y picocom
```
- **Vérification** : `which picocom` affiche `/usr/bin/picocom`.

### 5.3 Ajouter ton utilisateur au groupe dialout (seulement si 3.10 a échoué)

- **Où** : 🖥️ PC
```bash
sudo usermod -aG dialout $USER
```
- **Vérification** : **ferme ta session Ubuntu et rouvre-la**, puis `groups | grep -o dialout`.

**Fin de la partie MAISON.** Avant de partir au labo, emporte :
- ce guide ;
- un **multimètre** ;
- des fils Dupont ;
- le câble USB de la BBB ;
- si possible, une résistance de 1 kΩ et la fiche technique du pont en H une fois identifié.

---

# PARTIE 🔬 LABO

## 6. Identification des broches et préparation du câblage

### 6.1 Tout éteint, photographier

- **Objectif** : garder une trace du câblage d'origine avant de toucher quoi que ce soit.
- **Action** :
  - **débranche l'alimentation du moteur et le câble USB de la BBB** ;
  - **retire le fil de test P9_14 → P9_11** de nos essais, s'il est encore là. Sinon, la PWM serait injectée dans l'entrée de l'encodeur ;
  - prends des photos nettes des connecteurs **P8** et **P9**, de la carte de conditionnement, du pont en H et du FTDI.
- **Vérification** : sur les photos, on doit pouvoir **compter les broches**. Les connecteurs sont marqués « P8 » et « P9 » sur la carte, et le numéro 1 de chacun est indiqué sur la sérigraphie. Les broches impaires sont sur une rangée, les paires sur l'autre.

### 6.2 Relever le câblage au multimètre (mode continuité, tout éteint)

- **Objectif** : remplir ce tableau **sans rien deviner**. Pour chaque fil branché sur P8 ou P9, suis-le jusqu'à sa destination en testant la continuité.

| Broche BBB | Fonction attendue (an dernier) | Destination réelle | Couleur du fil |
|---|---|---|---|
| P9_14 | PWM → pont en H (ENA ?) | | |
| P9_11 | ← sortie encodeur (laquelle ?) | | |
| P8_10 | LED témoin | | |
| P9_38 | ← curseur du potentiomètre (AIN3) | | |
| P9_32 | VDD_ADC 1,8 V → potentiomètre | | |
| P9_34 | GNDA → potentiomètre | | |
| P9_1 / P9_2 | GND commun | | |
| ? | Sens du pont en H (IN1 / IN2 ?) | | |
| ? | FTDI TX / RX (UART ? J1 ?) | | |
| ? | 2e canal d'encodeur (B) ? | | |
| P9_12 | ⚠️ utilisée par notre programme de test : **doit être libre** | | |

- **Vérification** : chaque ligne « ? » est **remplie** ou marquée « non utilisé ». **Si P9_12 est câblée sur la maquette**, il faudra recompiler le programme avec une autre broche (`-DGPIO_LINE_NAME='"P8_12"'`, par exemple).

### 6.3 Identifier le pont en H et le FTDI

- **Action** :
  - lis la **référence** du circuit du pont en H (par exemple `L298N`) et cherche sa fiche technique ;
  - pour le FTDI, note sa référence, la **position du cavalier 3,3 V / 5 V**, où va son **câble USB** et où vont ses **TX / RX**.
- **Vérification** : tu sais répondre à ces trois questions :
  1. Quelles entrées du pont en H viennent de la BBB ?
  2. Le FTDI est-il branché sur le **PC** ou sur la **BBB** ?
  3. Ses signaux TTL sont-ils en **3,3 V** ou en **5 V** ?

---

## 7. Vérifications électriques et sécurité

**⚠️ Règles absolues :**
- **Jamais plus de 3,3 V sur une broche GPIO.**
- **Jamais plus de 1,8 V sur une entrée ADC.**
- **Jamais le moteur branché directement sur la BBB.**
- **Masse commune** entre la BBB, le pont en H et les encodeurs.

**Arrêt d'urgence** :
1. couper l'**alimentation du moteur** (le plus rapide) ;
2. ou, sur la BBB : `echo 0 | sudo tee /sys/class/pwm/pwmchip0/pwm0/enable`.

### 7.1 Tension des encodeurs (BBB débranchée, alimentation de la maquette allumée, moteur à l'arrêt)

- **Objectif** : vérifier qu'aucune sortie d'encodeur ne dépasse 3,3 V.
- **Action** : multimètre en volts continus, entre la masse et la sortie de chaque encodeur, **à l'endroit où le fil arrive sur la BBB** (côté P9_11). Tourne le disque **à la main, lentement** : la tension doit basculer entre ~0 V et une valeur haute.
- **Attendu** : valeur haute **≤ 3,3 V**.
- **Vérification** : **si elle dépasse 3,3 V** (par exemple 5 V), **ne branche pas**. La carte de conditionnement doit alors être vérifiée ou corrigée (diviseur de tension, adaptateur de niveau).

### 7.2 Tension du potentiomètre

- **Action** : mesure entre le curseur et la masse en tournant le bouton d'une butée à l'autre.
- **Attendu** : de **0 à 1,8 V maximum**. Le potentiomètre doit être alimenté par **P9_32 (VDD_ADC)**, pas par 3,3 V.
- **Vérification** : **plus de 1,8 V = ne pas brancher sur P9_38.**

### 7.3 FTDI

- **Action** : vérifie que son cavalier est sur **3,3 V** si son TX arrive sur une broche RX de la BBB.
- **Vérification** : mesure le TX du FTDI au repos. Une liaison série au repos est à l'état haut : on attend **~3,3 V**, et **pas 5 V**.

### 7.4 Pont en H et moteur

- **Action** : mesure la tension d'alimentation du moteur et compare-la à l'étiquette du moteur (Pittman) et à la fiche du pont en H. Vérifie que l'entrée logique du pont accepte **3,3 V comme niveau haut** (voir la fiche technique).
- **Vérification** : la tension d'alimentation reste dans les limites du moteur **et** du pont en H.

---

## 8. Test individuel du potentiomètre

Prérequis : **7.2 validé**. Le potentiomètre est câblé sur P9_32 / P9_38 / P9_34. La BBB est allumée, le moteur est **non alimenté**.

### 8.1 Lecture répétée

- **Où** : 🟦 BBB
```bash
for i in $(seq 20); do v=$(cat /sys/bus/iio/devices/iio:device0/in_voltage3_raw); echo "$v  $(echo "scale=3; $v*1.8/4095" | bc) V"; sleep 0.5; done
```
- **Pendant les 10 secondes**, tourne le bouton d'une butée à l'autre.
- **Attendu** : des valeurs qui évoluent **régulièrement** de ~0 à ~4095 (0 → 1,8 V).
- **Vérification** :
  - si les valeurs **sautent au hasard**, le curseur n'est pas relié à P9_38 ;
  - si elles **plafonnent**, vérifie l'alimentation du potentiomètre ;
  - si `bc` manque, la colonne en volts reste vide, mais les valeurs brutes suffisent.

---

## 9. Test individuel de l'encodeur

Prérequis : **7.1 validé**, l'encodeur est relié à P9_11, le moteur est **non alimenté**.

### 9.1 Lecture du niveau logique à la main, sans module

- **Objectif** : prouver que le bon fil arrive sur P9_11.
- **Où** : 🟦 BBB
```bash
for i in $(seq 20); do gpioget gpiochip3 30; sleep 0.3; done
```
- **Pendant les 6 secondes**, tourne le disque **à la main, lentement**.
- **Attendu** : une suite de `0` et de `1` qui change quand le disque tourne.
- **Vérification** : si la valeur reste toujours la même, ce n'est pas le bon fil, ou l'encodeur n'est pas alimenté.

### 9.2 Charger le module de mesure

- **Où** : 🟦 BBB
```bash
sudo insmod ~/ker_mod_speedMM/speed_measure.ko && sudo dmesg | tail -2 && grep SpeedM /proc/interrupts
```
- **Attendu** : `SpeedM_meas: Le noyau a trouve le péripherique, lancement du probe.`, puis `64: … SpeedM_irq` avec un compteur.

### 9.3 Les impulsions sont comptées

- **Où** : 🟦 BBB
```bash
grep SpeedM /proc/interrupts; sleep 5; grep SpeedM /proc/interrupts
```
- **Pendant les 5 secondes**, tourne le disque à la main.
- **Attendu** : le compteur **augmente**. Une fois le disque immobile, il ne doit plus bouger.
- **Vérification** : si le compteur augmente **sans qu'on touche au disque**, le signal est bruité. Vérifie la masse commune.

### 9.4 Réglages temps réel pour la mesure (à refaire après chaque redémarrage)

- **Objectif** : appliquer les deux réglages qui ont rendu la mesure précise avec le module `pwm_duty`. On passe le thread d'IRQ en priorité 90, et on interdit la veille profonde `mpu_gate`.
- **Où** : 🟦 BBB
```bash
sudo chrt -f -p 90 $(pgrep '^irq/64-') && echo 1 | sudo tee /sys/devices/system/cpu/cpu0/cpuidle/state1/disable
```
- **Attendu** : aucune erreur, puis `1`.
- **Vérification** : `ps -o rtprio,comm -p $(pgrep '^irq/64-')` affiche `90 irq/64-SpeedM_irq`.

---

## 10. Test du FTDI et de la communication série

**Principe : on observe d'abord, on n'envoie rien.** Le rôle du FTDI n'apparaît nulle part dans le code de l'an dernier. Il faut le découvrir.

### 10.1 Le FTDI est branché en USB sur la BBB (cas A)

- **Où** : 🟦 BBB. Lance la commande, **puis** branche le câble USB du FTDI sur le port USB Host de la BBB.
```bash
sudo dmesg -w
```
- **Attendu** : `FTDI USB Serial Device converter now attached to ttyUSB0`. Arrête avec Ctrl-C.
- **Vérification** : `ls -l /dev/ttyUSB0`.

### 10.1 bis Le FTDI est branché en USB sur le PC (cas B)

- **Où** : 🖥️ PC. Lance la commande, **puis** branche le FTDI sur le PC.
```bash
sudo dmesg -w
```
- **Attendu** : la même ligne `… now attached to ttyUSB0`. Arrête avec Ctrl-C.

### 10.2 Observer ce qui arrive (cas A, BBB)

- **Où** : 🟦 BBB. Le débit est inconnu. Essaie **115200**, puis **9600**.
```bash
stty -F /dev/ttyUSB0 115200 raw -echo && timeout 10 cat /dev/ttyUSB0 | od -c | head -20
```
- **Attendu** : rien si l'autre côté ne parle pas, ou des caractères lisibles au bon débit.
- **Vérification** : des caractères illisibles indiquent probablement un mauvais débit. Essaie un autre débit.

### 10.2 bis Observer ce qui arrive (cas B, PC)

- **Où** : 🖥️ PC
```bash
picocom -b 115200 /dev/ttyUSB0
```
- **Pour quitter picocom** : Ctrl-A puis Ctrl-X.
- **Si le TX du FTDI est relié à J1** (UART0 de la BBB), tu dois voir la **console Linux** de la BBB : appuie sur Entrée, et `BeagleBone login:` s'affiche. C'est une seconde façon d'accéder à la carte, très utile en cas de problème réseau.

### 10.3 Test de bouclage du FTDI seul (s'il est démontable)

- **Objectif** : prouver que le FTDI fonctionne, indépendamment de la maquette.
- **Action** : débranche ses fils TX / RX de la maquette et relie **son propre TX à son propre RX**.
- **Où** : 🖥️ PC ou 🟦 BBB, selon où il est branché. Lance `picocom -b 115200 /dev/ttyUSB0` et tape des lettres.
- **Attendu** : chaque lettre tapée **s'affiche**, puisqu'elle revient par le bouclage.

### 10.4 Si le FTDI est relié aux broches UART1, UART2 ou UART4 de la BBB (cas C)

- **Il faut un overlay UART.** C'est une modification du démarrage. Ne la fais **que si 6.2 a confirmé les broches**, en utilisant le nom exact relevé en 3.7.
- **⚠️ Si c'est UART4**, il y a un **conflit avec P9_11** (l'encodeur). Ne pas l'activer, et en parler avant de continuer.
- **Où** : 🟦 BBB (exemple pour UART1 ; adapter le nom)
```bash
sudo cp /boot/uEnv.txt /boot/uEnv.txt.bak_avant_uart && sudo sed -i 's|^#uboot_overlay_addr2=<file2>.dtbo|uboot_overlay_addr2=BB-UART1-00A0.dtbo|' /boot/uEnv.txt && grep -n 'uboot_overlay_addr[0-2]' /boot/uEnv.txt
```
- **Attendu** : les lignes `addr0` (PWM), `addr1` (SpeedMmeas) et `addr2` (UART1). Ensuite `sudo reboot`. Après le redémarrage, vérifie avec `ls -l /dev/ttyS1`.
- **Pour annuler** : `sudo cp /boot/uEnv.txt.bak_avant_uart /boot/uEnv.txt && sudo reboot`.

---

## 11. Test du pont en H et du moteur

Prérequis :
- 6.3 et 7.4 sont validés : tu connais **les entrées du pont en H et les broches de la BBB correspondantes** ;
- **la main est sur l'interrupteur de l'alimentation du moteur** ;
- la roue peut tourner librement.

### 11.1 Fixer le sens de rotation (seulement si le pont a une broche de sens reliée à la BBB)

- **Où** : 🟦 BBB. Remplace `gpiochipN L` par la puce et la ligne de la broche relevée en 6.2 (lues avec `gpioinfo | grep P8_xx`). Ouvre **un second terminal SSH** pour cette commande, qui reste active.
```bash
gpioset --mode=signal gpiochipN L=1
```
- **Attendu** : la commande reste active, et la broche reste à 1 tant qu'elle tourne. Ctrl-C la relâche.
- **Vérification** : au multimètre, ~3,3 V sur la broche. **Ne lance jamais `gpioget` sur une broche de sens** : la commande la repasserait en entrée.
- Si le sens est fixé par des cavaliers ou des fils sur le pont, **cette étape ne sert pas**.

### 11.2 Préparer la PWM, toujours à l'arrêt

- **Où** : 🟦 BBB. Période de 10 ms, rapport cyclique **0**, PWM activée.
```bash
cd /sys/class/pwm/pwmchip0 && { [ -d pwm0 ] || echo 0 | sudo tee export; } && echo 0 | sudo tee pwm0/duty_cycle && echo 10000000 | sudo tee pwm0/period && echo 1 | sudo tee pwm0/enable
```
- **Attendu** : `0`, `10000000`, `1`. Le moteur ne tourne pas.

### 11.3 Alimenter le moteur, puis augmenter doucement

- **Action** : allume l'alimentation du moteur. Il doit rester **immobile**, puisque le rapport cyclique vaut 0.
- **Où** : 🟦 BBB. Passe à 20 % :
```bash
echo 2000000 | sudo tee /sys/class/pwm/pwmchip0/pwm0/duty_cycle
```
- **Attendu** : le moteur tourne **lentement**, ou pas du tout s'il a besoin de plus de force pour démarrer.
- **Vérification** :
  - augmente par paliers (`3000000`, puis `5000000`), **un à la fois** ;
  - un bruit anormal ou une odeur → **coupe l'alimentation du moteur** ;
  - l'an dernier, la table démarre à **21,6 %** (2 160 000 ns). En dessous, le moteur peut ne pas démarrer.

### 11.4 Mesurer la vitesse pour plusieurs rapports cycliques

- **Objectif** : relier la mesure à la table de l'an dernier, pour **déterminer l'unité de T** (µs ou autre).
- **Où** : 🟦 BBB. Pour un rapport cyclique donné, lit 5 fois la période mesurée.
```bash
for i in 1 2 3 4 5; do sudo cat /proc/SpeedM_dev; sleep 0.5; done
```
- **Fais-le pour 3 rapports cycliques** : 3 000 000, 6 000 000 et 9 000 000 ns, en changeant le rapport cyclique comme en 11.3. Note les valeurs dans le tableau :

| Rapport cyclique (ns) | Période /proc (ns) | Valeur de la table de l'an dernier pour ce rapport cyclique |
|---|---|---|
| 3 000 000 | | 36 007 |
| 6 000 000 | | 18 672 |
| 9 000 000 | | 12 702 |

Ces valeurs sont calculées exactement à partir des tables `x_tab` / `y_tab`, extraites de `libcustomlib.a` : 50 points, rapport cyclique de 2 160 000 à 10 000 000 ns par pas de 160 000, interpolation linéaire.

- **Vérification** :
  - plus le rapport cyclique est grand, plus la période est **courte** (le moteur tourne plus vite) ;
  - compare tes valeurs (en ns) à celles de la table. Si elles sont à peu près **1000 fois plus grandes**, la table est en **µs** ;
  - la table date de l'an dernier, avec peut-être une autre alimentation ou une autre charge mécanique. C'est l'**ordre de grandeur** qui compte pour identifier l'unité, pas l'égalité exacte.

### 11.5 Arrêt

- **Où** : 🟦 BBB
```bash
echo 0 | sudo tee /sys/class/pwm/pwmchip0/pwm0/duty_cycle && echo 0 | sudo tee /sys/class/pwm/pwmchip0/pwm0/enable
```
- **Puis** coupe l'alimentation du moteur, et fais Ctrl-C dans le terminal de 11.1 s'il est ouvert.

---

## 12. Intégration de tous les composants (boucle ouverte)

**Objectif** : potentiomètre → ADC → PWM → moteur, avec la mesure de vitesse en parallèle. Il n'y a **pas encore de régulation**.

Prérequis :
- étapes 8, 9 et 11 validées ;
- `speed_measure` chargé (9.2) et réglages 9.4 appliqués ;
- **P9_12 libre** (6.2).

### 12.1 Lancer la chaîne temps réel (version PWM 10 ms)

- **Où** : 🟦 BBB, terminal 1. Le sens est fixé si nécessaire (11.1), et l'alimentation du moteur est allumée.
```bash
sudo ~/pthread_TIM_ADC_PWM_FF_10ms 100
```
- **Attendu** : la ligne `PWM : …pwm0 (periode 10000000 ns)`. Ensuite, quand tu tournes le potentiomètre, le moteur accélère et ralentit. `q` arrête le programme et coupe la PWM.
- **Vérification** : la ligne d'état affiche `ADC=…` et `duty=…` qui suivent le bouton.

### 12.2 Mesurer la vitesse pendant ce temps

- **Où** : 🟦 BBB, terminal 2
```bash
for i in $(seq 10); do sudo cat /proc/SpeedM_dev; sleep 1; done
```
- **Attendu** : la période **diminue** quand tu augmentes la consigne au potentiomètre.

### 12.3 Arrêt

- Appuie sur `q` dans le terminal 1, puis coupe l'alimentation du moteur.

---

## 13. Implémentation et test de la régulation PID

**⚠️ Le programme de régulation n'existe pas encore** : celui de l'an dernier n'a pas été retrouvé. Il sera **écrit après les étapes 11 et 12**, quand on connaîtra :
1. **l'unité de mesure réelle** (11.4) ;
2. **les broches du pont en H** (6.2) ;
3. **la réponse du moteur** en boucle ouverte (12).

Écrire ce programme avant d'avoir ces informations reviendrait à improviser. **Cette section ne contient donc aucun code** : elle explique la démarche, pour que tu la comprennes et puisses la présenter.

### 13.0 Principe : d'abord sans PID, puis avec PID

![Boucle ouverte puis boucle fermée](images/schema_pid.png)

*Source LaTeX : `docs/schema_pid/schema_pid.tex` (à recompiler avec `pdflatex schema_pid.tex`).*

**(a) Boucle ouverte, étape 12.** Le potentiomètre donne une consigne. La table de l'an dernier la transforme en commande PWM, et le moteur tourne. La vitesse est **mesurée et affichée**, mais **pas utilisée** pour corriger la commande. Si la charge, le frottement ou la tension changent, la vitesse change, et rien ne la ramène à la consigne.

**Pourquoi commencer par là ?** Parce qu'un PID corrige un système **qu'on connaît**. La boucle ouverte permet de :
1. **vérifier le matériel** (câblage, sens, encodeur). Sinon, en cas de problème avec le PID, impossible de savoir si c'est le réglage ou le câblage ;
2. **déterminer l'unité de T** dans la table de l'an dernier (étape 11.4) ;
3. **trouver la zone morte** : en dessous d'environ 21,6 %, le moteur ne démarre pas ;
4. **mesurer la réponse** (vitesse obtenue pour chaque commande, temps de réaction du moteur). C'est la base du réglage des gains.

**(b) Boucle fermée, étape 13.** À chaque tour de boucle, toutes les 100 ms :
1. on lit la **consigne** `Tc` (potentiomètre) et la **mesure** `T` (`/proc/SpeedM_dev`) ;
2. on calcule l'**erreur** `e = Tc − T` ;
3. l'**anticipation** `inter_lin(Tc)` donne la commande de base `u0` ;
4. le **PID** calcule une correction `Δu` à partir de l'erreur ;
5. la commande `u = u0 + Δu` est **bornée** (`setMotorSpeed`, de 2,16 à 10 ms), puis appliquée à la PWM.

**Le rôle de chaque terme du PID :**

| Terme | Ce qu'il fait | Trop faible | Trop fort |
|---|---|---|---|
| **P** (`Kp · e`) | Corrige proportionnellement à l'erreur actuelle | Réaction molle, erreur qui reste | Oscillations |
| **I** (`Ki · ∫e`) | Accumule l'erreur passée → **supprime l'erreur statique** | L'erreur ne s'annule jamais | Dépassement, oscillations lentes |
| **D** (`Kd · de/dt`) | Freine si l'erreur varie vite → **réduit le dépassement** | Dépassement | Amplifie le bruit de mesure de l'encodeur |

**Pourquoi l'anticipation en plus du PID ?** La table donne déjà presque la bonne commande, puisqu'elle a été mesurée. Le PID ne corrige donc qu'un **petit écart**, et ses gains restent faibles. Le réglage est plus facile et plus stable qu'un PID seul, qui devrait produire toute la commande.

**Pourquoi 100 ms ?** L'encodeur peut mettre jusqu'à ~48 ms entre deux impulsions, à faible vitesse. En dessous de 100 ms, certains tours de boucle n'auraient **aucune nouvelle mesure**.

**Pourquoi SCHED_FIFO ?** Le benchmark cyclictest l'a montré : en SCHED_OTHER sous charge, un réveil peut arriver jusqu'à **74 ms** en retard. La boucle de régulation sauterait alors des corrections. En SCHED_FIFO, le retard reste sous ~100 µs, ce qui est négligeable devant 100 ms.

**Anti-emballement de l'intégrale.** Quand la commande atteint une borne (par exemple 100 %), le terme I ne doit plus s'accumuler. Sinon, à la sortie de la saturation, il provoque un gros dépassement.

### 13.0 bis Méthode de réglage des gains (au labo)

1. **P seul** (`Ki = Kd = 0`) : augmenter `Kp` jusqu'à ce que la vitesse réagisse vite, **sans osciller**. Il reste une petite erreur statique, c'est normal.
2. **Ajouter I** : augmenter `Ki` doucement jusqu'à ce que l'erreur statique disparaisse en quelques secondes.
3. **Ajouter D seulement en cas de dépassement** : `Kd` petit, car la mesure de l'encodeur est bruitée.
4. **À chaque essai**, ne changer qu'**un seul gain**, enregistrer le CSV et tracer la courbe.

**Critères de réussite**, mesurés sur la réponse à un échelon de consigne :

| Critère | Définition | Objectif indicatif |
|---|---|---|
| Erreur statique | Écart entre la consigne et la mesure une fois stabilisée | ≈ 0 (grâce au terme I) |
| Dépassement | Dépassement maximal de la consigne | < 10–20 % |
| Temps de réponse | Temps pour arriver à ±5 % de la consigne | Quelques secondes |
| Rejet de perturbation | Retour à la consigne après un freinage à la main | La vitesse revient d'elle-même |

### 13.1 Conception retenue (préparée)

| Élément | Choix | Raison |
|---|---|---|
| Consigne | Potentiomètre (AIN3), converti en période cible avec la formule de l'an dernier : `T_cible = (((11613 - 47854) * adc) >> 12) + 47854` | Garde la continuité avec l'an dernier |
| Mesure | `/proc/SpeedM_dev`, converti dans **l'unité de la table** (11.4) | |
| Commande | **Anticipation** : `inter_lin(T_cible)` donne le rapport cyclique de base, à partir de la table de l'an dernier. **+ correction PID** sur l'erreur de période | L'anticipation fait l'essentiel du travail, le PID corrige l'écart restant |
| Bornes | `setMotorSpeed(pwm, 2160000, 10000000)` | Plage de la table : le moteur ne décroche pas |
| Période de la boucle | 100 ms, avec un thread SCHED_FIFO et `clock_nanosleep` en temps absolu | La période de l'encodeur peut atteindre ~48 ms : il faut au moins 2 impulsions par période de boucle |
| PID | **Écrit par nous en C**, plutôt que `pid_update` de customlib | L'échelle des gains de customlib est inconnue (les commentaires se contredisent), et le code source n'est pas disponible |
| Gains de départ | KP, KI, KD de l'an dernier, convertis **après avoir compris leur échelle**. Sinon, réglage progressif : P seul, puis I, puis D | |
| Sécurités | Anti-emballement de l'intégrale, arrêt PWM sur `q`, Ctrl-C ou erreur de lecture | |
| Journal | Un fichier CSV : temps, consigne, mesure, rapport cyclique | Pour tracer les courbes avec gnuplot, comme pour `duty_sweep` |

### 13.2 Tests de la régulation (une fois le programme écrit)

1. **Échelon de consigne** : passer brusquement du potentiomètre à mi-course au potentiomètre aux 3/4. Relever le temps de montée, le dépassement et l'erreur statique à partir du CSV.
2. **Perturbation** : freiner légèrement la roue à la main. La vitesse doit revenir à la consigne.
3. **Courbes** : consigne et mesure en fonction du temps, et rapport cyclique en fonction du temps (gnuplot).

---

## 14. Validation finale sous PREEMPT_RT

### 14.1 Liste de vérification

| Vérification | Comment | OK ? |
|---|---|---|
| Noyau RT actif | `uname -v \| grep -o PREEMPT_RT` | |
| Overlays PWM et SpeedMmeas appliqués | 4.2 | |
| Réglages 9.4 appliqués (IRQ en priorité 90, `mpu_gate` désactivé) | `ps -o rtprio,comm -p $(pgrep '^irq/64-')` | |
| Potentiomètre 0–1,8 V | 8.1 | |
| Encodeur ≤ 3,3 V, impulsions comptées | 7.1 et 9.3 | |
| FTDI identifié et testé | 10 | |
| Moteur commandé en boucle ouverte | 12 | |
| Régulation stable, CSV enregistré | 13.2 | |

### 14.2 Régulation sous charge

- **Objectif** : montrer que la régulation tient quand le système est chargé, grâce à PREEMPT_RT et à SCHED_FIFO. C'est le lien avec le benchmark cyclictest.
- **Où** : 🟦 BBB, terminal 2, pendant que la régulation tourne dans le terminal 1.
```bash
timeout 60 bash -c 'while :; do hackbench -g 4 -l 2000 >/dev/null 2>&1; done'
```
- **Attendu** : pendant 60 secondes de charge, la vitesse reste régulée, et le CSV ne montre pas de décrochage.
- **Vérification** : compare les courbes avec charge et sans charge. Pour avoir le contraste avec un programme **non temps réel**, il faudra une option SCHED_OTHER dans le programme de régulation. On l'ajoutera en l'écrivant (étape 13). Lancer le programme sans `sudo` ne suffit pas : l'écriture dans la PWM exige les droits root.

### 14.3 Remise en état en fin de séance

- **Où** : 🟦 BBB
```bash
echo 0 | sudo tee /sys/class/pwm/pwmchip0/pwm0/enable; sudo rmmod speed_measure; echo 0 | sudo tee /sys/devices/system/cpu/cpu0/cpuidle/state1/disable
```
- **Puis** coupe l'alimentation du moteur, `sudo poweroff`, et débranche.

---

## Informations manquantes : à récupérer au labo

| Information | Pourquoi elle est nécessaire | Comment l'obtenir | Étape |
|---|---|---|---|
| Tension nominale du moteur Pittman | Ne pas l'endommager | Étiquette du moteur | 1 et 7.4 |
| Référence du pont en H et entrées utilisées | Le commander correctement (sens + PWM) | Lire le circuit, fiche technique, continuité | 6.2 et 6.3 |
| Broche(s) de sens | Elles n'apparaissent **nulle part** dans le code de l'an dernier | Continuité au multimètre | 6.2 |
| Type et tension des encodeurs | Protéger les GPIO (3,3 V maximum) | Multimètre, étiquettes | 7.1 |
| Quel encodeur arrive sur P9_11 | Interpréter la vitesse | Continuité, test 9.1 | 6.2 et 9.1 |
| Rapport de la courroie S2M180 | Convertir les impulsions en vitesse de sortie | Compter les dents des poulies | 1 |
| **FTDI : référence, cavalier, branchement USB et TTL, débit** | Connaître son rôle et le tester | Lire la puce, suivre les fils, `dmesg` | 6.3, 7.3 et 10 |
| Rôle de la carte DIP-16 | Savoir si les niveaux sont déjà adaptés | Lire la référence du circuit | 1 et 7.1 |
| Unité de la table `x_tab` (µs ?) | Utiliser la table pour la régulation | Mesures de l'étape 11.4 | 11.4 |
| Programme PID de l'an dernier | Le réutiliser au lieu de le réécrire | Demander à ton binôme | 13 |

---

## Fichiers utiles

| Fichier | Où |
|---|---|
| Module de mesure de période | 🟦 `~/ker_mod_speedMM/` (source : 🖥️ `~/beaglebone-rt-motor-control/ker_mod_speedMM/`) |
| Overlay | 🟦 `/boot/dtbs/6.12.111-bone-rt-r73/overlays/SpeedMmeas.dtbo` |
| Chaîne temps réel PWM 10 ms | 🟦 `~/pthread_TIM_ADC_PWM_FF_10ms` (source : 🖥️ `~/beaglebone-rt-motor-control/pthread_TIM_ADC_PWM_FF/`) |
| Bibliothèque de l'an dernier | 🖥️ `~/beaglebone-rt-motor-control/annee_derniere/customlib/` |
| Notes de l'an dernier | 🖥️ `~/beaglebone-rt-motor-control/annee_derniere/in_main_code_put.txt`, `data_mod_ok.pdf` |
| Benchmark temps réel | 🖥️ `~/beaglebone-rt-motor-control/benchmark_rt/PROCEDURE.md` |
