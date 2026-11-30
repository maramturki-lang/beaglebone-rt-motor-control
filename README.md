# Régulation de vitesse temps réel sur BeagleBone Black (Linux PREEMPT_RT)

![Plateforme](https://img.shields.io/badge/carte-BeagleBone%20Black-orange) ![Noyau](https://img.shields.io/badge/noyau-6.12%20PREEMPT__RT-blue) ![Langage](https://img.shields.io/badge/langage-C-lightgrey)

Projet de systèmes embarqués temps réel (ENIT, 2026). Il couvre quatre parties :

- un **benchmark de latence** comparant le noyau standard et le noyau PREEMPT_RT ;
- une **application multithread temps réel** (GPIO → ADC → PWM) ;
- un **module noyau** qui mesure la période et le rapport cyclique d'un signal ;
- la **régulation de vitesse (PI)** d'une maquette moteur.

| | |
|---|---|
| **Carte** | BeagleBone Black, Debian 12, noyau `6.12.111-bone-rt-r73` (PREEMPT_RT) |
| **Accès** | `ssh debian@192.168.7.2` (USB) |
| **Auteures** | Eya Badri, Maram Turki |
| **Vidéo de démonstration** | [`docs/video/demo_regulation_bbb.mp4`](docs/video/demo_regulation_bbb.mp4) (2 min 22) |
| **Chaîne de compilation** | GCC 15.2 `arm-none-linux-gnueabihf` (compilation croisée depuis un PC Linux x86_64) |

![Maquette moteur pilotée par la BeagleBone Black](docs/images/maquette_vue_ensemble.jpg)

---

## Par où commencer

| Je veux… | Lire |
|---|---|
| Voir la maquette fonctionner | la [vidéo de démonstration](docs/video/demo_regulation_bbb.mp4) |
| **Compiler et déployer** le projet | [Installation et compilation](#installation-et-compilation) ci-dessous |
| Les résultats du **benchmark temps réel** | [`benchmark_rt/rapport/rapport_benchmark.pdf`](benchmark_rt/rapport/rapport_benchmark.pdf) (2 pages) |
| Les résultats de la **régulation du moteur** | [`regul_pid/rapport/rapport_regulation.pdf`](regul_pid/rapport/rapport_regulation.pdf) (2 pages) |
| Le **principe de la régulation** (boucle ouverte → boucle fermée) | [`docs/schema_pid/schema_pid.pdf`](docs/schema_pid/schema_pid.pdf) |
| Le détail de **chaque essai** (fichier CSV, commande) | [`regul_pid/data/README.md`](regul_pid/data/README.md) |
| **Refaire le benchmark** | [`benchmark_rt/PROCEDURE.md`](benchmark_rt/PROCEDURE.md) |
| **Préparer et câbler la maquette** | [`docs/PROCEDURE_MAQUETTE.md`](docs/PROCEDURE_MAQUETTE.md) (commencer par « Ce qui a été trouvé au labo ») |

---

## Principe de la régulation

```
 potentiomètre (AIN3) ──► consigne f_c (Hz)
                               │
                               ▼
              ┌──── anticipation u0 = table(f_c) ────┐
              │                                       ▼
   f_c − f ──►│ PI : Kp·e + Ki·∫e dt ───────────► u = u0 + PI ──► PWM P9_14 ──► pont en H ──► moteur
              ▲                                                                              │
              │                                                                    encodeur  │
   mesure f = 1e9 / période  ◄── /proc/pwm_duty ◄── module noyau (IRQ sur P9_11) ◄───────────┘
```

- **Boucle** : un seul thread `SCHED_FIFO` de priorité 80, réveillé toutes les 100 ms par `clock_nanosleep` en temps absolu.
- **Commande** : PWM de période 10 ms ; la largeur d'impulsion est bornée entre 0 et 10 ms.
- **Vitesse** : elle est exprimée en **impulsions de l'encodeur par seconde (Hz)**, sur une plage utile de 20,9 à 86,1 Hz.
- **Anticipation** : elle reprend la table vitesse → PWM de l'an dernier, recopiée dans le code. Les valeurs sont des périodes en µs.
- **Pas d'écriture de fichier dans le thread temps réel** : les mesures vont dans un tableau préalloué, écrit en CSV par le thread principal à la fin.
- **Anti-emballement de l'intégrale** : l'intégrale n'est pas mise à jour quand la commande sature.
- **Sécurité** : la PWM est coupée à la sortie du programme (`q`, Ctrl-C ou fin de durée).

---

## Matériel et câblage

| Élément | Broche BBB | Remarque |
|---|---|---|
| PWM vers le pont en H | **P9_14** (EHRPWM1A, `pwmchip0/pwm0`) | Overlay `BB-EHRPWM1-P9_14-P9_16.dtbo` |
| Encodeur, voie A | **P9_11** (GPIO0_30, IRQ 64) | Lue par le module `pwm_duty` (overlay `SpeedMmeas.dtbo`) |
| Encodeur, voie B | P9_13 | Non utilisée |
| Potentiomètre (consigne) | **AIN3 = P9_38** | ADC 12 bits, **1,8 V maximum**, plage relevée de 5 à 4094 |
| LED témoin du module | P8_10 (GPIO2_4) | |
| Sens du pont en H | — | Câblé sur la carte d'interface : la PWM seule suffit |

La carte d'interface (plaque marron) est enfichée sur P9_1 à P9_16 et adapte les niveaux de l'encodeur en 3,3 V. Le détail et les vérifications sont dans `docs/PROCEDURE_MAQUETTE.md`.

---

## Architecture du dépôt

```
beaglebone-rt-motor-control/
├── README.md
├── Makefile                   compile tous les programmes utilisateur (compilation croisée)
├── .gitignore
├── docs/                      documentation transverse
│   ├── PROCEDURE_MAQUETTE.md  préparation, câblage relevé, tests de la maquette
│   ├── images/                photos de la maquette, schéma PID
│   ├── schema_pid/            schéma LaTeX boucle ouverte / boucle fermée
│   └── video/                 vidéo de démonstration
│
├── benchmark_rt/              benchmark cyclictest : noyau standard vs PREEMPT_RT
│   ├── board/                 scripts lancés sur la carte
│   ├── pc/                    analyse (statistiques, figures gnuplot)
│   ├── results/               histogrammes bruts des essais
│   ├── plots/                 figures
│   ├── rapport/               rapport 2 pages (LaTeX + PDF)
│   └── PROCEDURE.md
│
├── pthread_TIM_ADC_PWM_FF/    application temps réel : thread périodique → GPIO → ADC → PWM
├── ker_mod_pwm_duty/          module noyau : période + rapport cyclique sur P9_11 (v2.3)
├── ker_mod_speedMM/           overlay device tree (P9_11, P8_10) + module de référence
├── duty_sweep/                test du module : balayage de 10 à 100 %, mesures et figures
├── rt_latency/                premier testeur de latence (avant cyclictest)
├── regul_pid/                 régulation PI de la maquette moteur
│   ├── regul_pid.c            version finale
│   ├── data/                  mesures (CSV) + README qui décrit chaque essai
│   ├── plots/                 5 figures (régénérées par figures.sh)
│   └── rapport/               rapport 2 pages (LaTeX + PDF)
│
├── libgpiod-arm/              libgpiod v2 compilée pour ARM (la carte n'a que la v1)
├── sysroot_bbb/               système de la carte, pour la compilation croisée (~170 Mo)
└── debs/                      paquets installés hors ligne sur la carte (en-têtes noyau RT, rt-tests)
```

Chaque dossier contient **la dernière version qui fonctionne**. Les mesures « avant / après » de chaque amélioration sont conservées dans les dossiers de résultats (`duty_sweep/`, `regul_pid/data/`, `benchmark_rt/results/`).

---

## Composants

| Composant | Rôle | Compilation | Exécution |
|---|---|---|---|
| `pthread_TIM_ADC_PWM_FF` | Thread périodique `SCHED_FIFO` (`clock_nanosleep` en temps absolu) qui enchaîne GPIO → ADC → PWM. Le mode `sim` simule le potentiomètre | PC : `make` (PWM 1 kHz, LED P9_12) ou `make maquette` (PWM 10 ms, LED P8_7) | `sudo ./pthread_TIM_ADC_PWM_FF [periode_ms] [sim]` |
| `ker_mod_pwm_duty` | Platform driver : IRQ sur les deux fronts de P9_11, horodatée en interruption matérielle (`IRQF_NO_THREAD`). La veille profonde du CPU est bloquée (`cpu_latency_qos`, 10 µs). Le résultat est lisible dans `/proc/pwm_duty` | **Sur la carte** : `make` (en-têtes du noyau RT) | `sudo insmod pwm_duty.ko` (overlay `SpeedMmeas.dtbo` requis) |
| `duty_sweep` | Fait varier la PWM (P9_14, reliée à P9_11 pour le test) de 10 à 100 % et mesure l'erreur du module | PC : `make` | `sudo ./duty_sweep` (module chargé) |
| `regul_pid` | Régulation de vitesse : anticipation + PI, boucle de 100 ms (voir ci-dessus) | PC : `make` | `sudo ./regul_pid [options]` (module chargé) |
| `benchmark_rt` | 8 essais cyclictest : 2 noyaux × 2 politiques × (repos / charge) | — | voir `benchmark_rt/PROCEDURE.md` |

---

## Démarrage rapide sur la maquette

```bash
# 1. Vérifier le noyau temps réel
uname -r; uname -v | grep -o PREEMPT_RT          # 6.12.111-bone-rt-r73 / PREEMPT_RT

# 2. Charger le module de mesure (à refaire après chaque redémarrage)
lsmod | grep -q pwm_duty || sudo insmod ~/ker_mod_pwm_duty/pwm_duty.ko
cat /proc/pwm_duty                                 # period_ns=... high_ns=... duty=...% n=...

# 3. Lancer la régulation (q ou Ctrl-C pour arrêter)
cd ~ && sudo ./regul_pid -p 0 -i 0 -T 20           # boucle ouverte, consigne au potentiomètre
cd ~ && sudo ./regul_pid -T 20                     # régulateur PI, consigne au potentiomètre
cd ~ && sudo ./regul_pid -c 25 -T 20 -o frein_pi.csv   # PI, consigne fixe 25 Hz
```

Pendant l'exécution, le terminal affiche en continu `ADC`, la consigne, la mesure, le rapport cyclique et le retard maximal de la boucle.

### Options de `regul_pid`

| Option | Effet | Défaut |
|---|---|---|
| `-p KP` | Gain proportionnel (ns de largeur d'impulsion par Hz d'erreur) | 20 000 |
| `-i KI` | Gain intégral (ns par Hz·s) | 300 000 |
| `-d KD` | Gain dérivé (ns par Hz/s), appliqué sur la mesure | 0 |
| `-F` | Sans anticipation (PID seul) | anticipation active |
| `-c HZ` | Consigne fixe en Hz | potentiomètre |
| `-e HZ:S` | Échelon : consigne HZ à partir de S secondes (avec `-c`) | — |
| `-t MS` | Période de la boucle en ms | 100 |
| `-T S` | Durée en secondes | 0 = jusqu'à `q` |
| `-D NOM=V` | Met la broche NOM en sortie à la valeur V pendant tout le programme (répétable) | — |
| `-o FICH` | Fichier CSV des mesures | `regul.csv` |
| `-N` | Boucle **non** temps réel (`SCHED_OTHER`), pour comparer | `SCHED_FIFO 80` |
| `-P NS:T1:T2` | Perturbation simulée : ajoute NS ns à la PWM entre T1 et T2 s | — |

Boucle ouverte = `-p 0 -i 0`. Les figures se régénèrent avec `regul_pid/figures.sh` (gnuplot).

---

## Résultats principaux

| Mesure | Avant | Après |
|---|---|---|
| Benchmark : pire latence sous charge, `SCHED_FIFO` | 1 519 µs (noyau standard) | **102 µs** (PREEMPT_RT) |
| Application : écart max de période (amélioration 1) | 8 194 µs (timer `SIGEV_THREAD`) | **68 µs** (thread `clock_nanosleep`) |
| Module : erreur de période médiane (amélioration 2) | 80,8 µs (veille CPU autorisée) | **0,7 µs** (QoS 10 µs) |
| Module : pire erreur sur le temps haut, sans `chrt` (amélioration 3) | 70,6 µs (handler en thread) | **22,7 µs** (`IRQF_NO_THREAD`) |
| Maquette : erreur de vitesse en régime établi | −1,26 Hz (boucle ouverte) | **+0,05 Hz** (PI) |
| Maquette : dépassement au démarrage / redémarrage | +30 % / +55 % (PI v1) | **+2 % / +1 %** (PI final) |
| Maquette : perturbation de −1 ms de PWM | −10 Hz tant qu'elle dure (boucle ouverte) | **retour à la consigne en 1,1 s** (PI) |
| Maquette : freinage manuel de la poulie | vitesse à 12–18 Hz, PWM figée à 26,5 % (boucle ouverte) | **PWM portée à 39 %, retour à 25 Hz** (PI) |
| Maquette : retard max de la boucle sous charge | 459 ms (`SCHED_OTHER`) | **97 µs** (`SCHED_FIFO`) |

---

## Limites et points d'interprétation

- **Un seul essai par configuration** : les chiffres ci-dessus ne sont pas des moyennes sur plusieurs essais.
- **Chutes à 0 Hz sous charge en `SCHED_OTHER` (figure 5)** : ce ne sont pas des arrêts du moteur. Après un réveil très en retard, la boucle rattrape ses échéances en rafale. Plusieurs itérations s'exécutent alors sans nouveau front de l'encodeur, et la mesure est mise à 0 (`STOP_LOOPS`) alors que le moteur tourne encore à environ 39 Hz.
- **Pic à 28 Hz à l'arrêt (figures 1 et 2)** : le dernier front reçu quand la PWM est coupée (probablement un rebond de l'encodeur) reste affiché pendant 3 boucles. Le moteur ralentit en réalité.
- **Dépassement au relâchement du freinage (figure 4, PI)** : l'intégrale se charge pendant le freinage, car la commande n'est pas saturée et l'anti-emballement n'agit donc pas. Le PI dépasse un moment la consigne puis la rejoint.
- **Benchmark au repos** : en `SCHED_OTHER`, le noyau RT est moins bon que le noyau standard (7,1 ms contre 1,2 ms). La cause probable est discutée dans le rapport, mais elle n'est pas vérifiée.

---

## Installation et compilation

### Prérequis (PC)

- Linux x86_64 (testé sous Ubuntu) avec `make`, `ssh`/`scp` ;
- la chaîne ARM **Arm GNU Toolchain 15.2** (`arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-linux-gnueabihf`), téléchargeable sur le site d'Arm. Elle **n'est pas incluse** dans le dépôt ;
- optionnel : `gnuplot` et `python3` (figures, statistiques), `pdflatex` (rapports).

Le sysroot de la carte (`sysroot_bbb/`) et libgpiod v2 (`libgpiod-arm/`) sont fournis et trouvés automatiquement par chemin relatif : aucun chemin propre à un utilisateur n'est à modifier.

### Compiler les programmes (sur le PC)

```bash
git clone <url-du-depot> beaglebone-rt-motor-control
cd beaglebone-rt-motor-control

# Option 1 : chaîne ARM dans le PATH
export PATH=/chemin/vers/arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-linux-gnueabihf/bin:$PATH
make                     # compile tout -> <dossier>/build/

# Option 2 : préfixe explicite
make CROSS=/chemin/vers/bin/arm-none-linux-gnueabihf-

make clean               # supprime les binaires
```

Chaque programme peut aussi se compiler seul : `make -C regul_pid`, `make -C pthread_TIM_ADC_PWM_FF maquette`, etc.

### Déployer sur la carte

```bash
ssh debian@192.168.7.2 'mkdir -p ~/lib'
scp libgpiod-arm/lib/libgpiod.so.3* debian@192.168.7.2:~/lib/      # libgpiod v2 (rpath = /home/debian/lib)
scp regul_pid/build/regul_pid debian@192.168.7.2:~/
scp -r ker_mod_pwm_duty ker_mod_speedMM debian@192.168.7.2:~/
```

Pour un autre utilisateur que `debian` sur la carte : `make RPATH=/home/<utilisateur>/lib`.

### Compiler les modules noyau (sur la carte)

Ils se compilent **sur la carte**, après installation des en-têtes (`debs/linux-headers-6.12.111-bone-rt-r73_1bookworm_armhf.deb`), avec le même GCC 12.2 que le noyau :
```bash
sudo dpkg -i linux-headers-6.12.111-bone-rt-r73_1bookworm_armhf.deb   # une seule fois
cd ~/ker_mod_pwm_duty && make
```

---

## Rappels pratiques

- Sur la carte, libgpiod v2 doit être dans `~/lib` (`libgpiod-arm/lib/libgpiod.so.3`). Les programmes la trouvent grâce à leur rpath.
- **Un seul module de mesure à la fois** : `pwm_duty` et `speed_measure` utilisent le même overlay (P9_11).
- **Après chaque redémarrage de la carte**, il faut recharger le module : `sudo insmod ~/ker_mod_pwm_duty/pwm_duty.ko`.
- `gpiofind P9_11` échoue, car la ligne s'appelle `"P9_11 [uart4_rxd]"`. Pour vérifier un nom : `gpioinfo | grep P9_xx`.
- La carte n'a **ni Internet ni pile d'horloge**. Les paquets sont copiés depuis le PC, et la date est fausse après chaque démarrage. Cela n'a aucun effet sur les mesures, qui utilisent `CLOCK_MONOTONIC`.
