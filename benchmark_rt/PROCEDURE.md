# Benchmark temps réel : noyau standard vs PREEMPT_RT (cyclictest)

BeagleBone Black — Debian 12 — noyaux `6.12.111-bone73` (standard) et `6.12.111-bone-rt-r73` (PREEMPT_RT).

Ce travail est **indépendant du module noyau** `pwm_duty`. Il mesure la capacité temps réel du **système** avec l'outil de référence `cyclictest`.

---

## 0. Principe

`cyclictest` crée un thread qui se réveille toutes les 1 ms, à une heure absolue. À chaque réveil, il mesure le **retard** entre l'heure prévue et l'heure réelle : c'est la **latence de réveil**. Plus elle est petite et **régulière**, plus le système est temps réel.

On compare **deux facteurs séparément**, sans jamais en changer deux à la fois :

| Facteur | « Sans RT » | « Avec RT » |
|---|---|---|
| Noyau | `6.12.111-bone73` (standard) | `6.12.111-bone-rt-r73` (PREEMPT_RT) |
| Politique du programme | `SCHED_OTHER` (programme normal) | `SCHED_FIFO` priorité 80 |

Chaque combinaison est testée **au repos** puis **sous charge**, ce qui donne **8 essais de 5 minutes** :

| Noyau | Politique | Repos | Charge |
|---|---|---|---|
| standard | other | `std_other_idle` | `std_other_stress` |
| standard | fifo  | `std_fifo_idle`  | `std_fifo_stress` |
| RT | other | `rt_other_idle` | `rt_other_stress` |
| RT | fifo  | `rt_fifo_idle`  | `rt_fifo_stress` |

**La charge** (`stress`) combine deux sources, lancées automatiquement par le script :
- `hackbench -g 4` en boucle : 160 processus qui s'échangent des messages, ce qui charge le processeur et l'ordonnanceur ;
- `dd` en boucle : des écritures synchrones de 16 Mo sur l'eMMC, ce qui génère des interruptions disque.

**Paramètres communs à tous les essais :**
```
cyclictest -m -q -p <80|0> --policy=<fifo|other> -i 1000 -l 300000 -h 20000 --histfile=<fichier>
```
| Option | Rôle |
|---|---|
| `-m` | verrouille la mémoire en RAM (pas de défaut de page pendant la mesure) |
| `-q` | n'affiche rien pendant l'essai, seulement le résumé à la fin |
| `-p 80 --policy=fifo` / `-p 0 --policy=other` | politique et priorité du thread de mesure |
| `-i 1000` | un réveil toutes les 1000 µs |
| `-l 300000` | 300 000 mesures, soit 5 minutes |
| `-h 20000` | histogramme de 0 à 20 000 µs, avec une case par µs |
| `--histfile=` | enregistre l'histogramme dans un fichier |

> ⚠️ **À noter dans le rapport.** Par défaut, cyclictest empêche le processeur de passer en veille profonde pendant la mesure (il écrit 0 dans `/dev/cpu_dma_latency`). Sur la BeagleBone, c'est la veille `mpu_gate` (130 µs de réveil), celle qu'on a identifiée avec le module `pwm_duty`. Les essais principaux suivent ce comportement standard. L'**étape 6 (optionnelle)** refait un essai avec `--laptop`, qui laisse la veille active, pour montrer son effet.

---

## 1. Les fichiers du kit

```
~/beaglebone-rt-motor-control/benchmark_rt/
├── PROCEDURE.md              ← ce document
├── board/                    ← scripts à copier sur la carte
│   ├── check_env.sh          état de la carte (lecture seule)
│   ├── run_cyclictest.sh     un essai (politique + charge)
│   ├── run_all.sh            les 4 essais du noyau qui tourne
│   └── switch_kernel.sh      choisit le noyau du prochain démarrage (avec vérifications)
├── pc/                       ← analyse sur le PC
│   ├── hist_stats.py         tableau min/moy/P99…/max + apport du RT + stats.csv
│   └── plot_cyclictest.gp    histogrammes superposés (gnuplot, échelles log)
└── results/                  ← les .hist et .txt rapatriés de la carte
```

Le type de noyau est **détecté automatiquement** grâce à `uname -v` (présence de `PREEMPT_RT`). Le nom de chaque fichier commence donc tout seul par `rt_` ou `std_`. Un essai refuse d'**écraser** un résultat existant.

Avant chaque commande, vérifie l'invite pour savoir où tu es :
- `utilisateur@pc` = le **PC** (ton nom d'utilisateur et le nom de ton PC) ;
- `debian@BeagleBone` = la **carte**.

---

## 2. Étape 1 : copier le kit et vérifier la carte (rien n'est modifié)

**Sur le PC**, crée le dossier sur la carte, puis copie les scripts :
```bash
ssh debian@192.168.7.2 'mkdir -p ~/benchmark_rt'
```
```bash
scp ~/beaglebone-rt-motor-control/benchmark_rt/board/*.sh debian@192.168.7.2:~/benchmark_rt/
```

**Sur la carte**, rends les scripts exécutables et lance la vérification :
```bash
cd ~/benchmark_rt && chmod +x *.sh && ./check_env.sh
```

Puis regarde le type de préemption du noyau standard (pour le rapport) :
```bash
grep -E 'CONFIG_PREEMPT(_RT|_VOLUNTARY|_NONE|_DYNAMIC)?=' /boot/config-6.12.111-bone73 /boot/config-6.12.111-bone-rt-r73
```

**Ce qu'il faut vérifier :**

| Point | Attendu | Si ce n'est pas le cas |
|---|---|---|
| Noyau qui tourne | `PREEMPT_RT`, donc le kit écrira `rt_…` | On peut commencer par l'autre noyau, l'ordre n'a pas d'importance |
| Ligne `uname_r=` | `uname_r=6.12.111-bone-rt-r73` (non commentée) | **Pas de ligne `uname_r` → ne pas faire l'étape 4**, il faut trouver une autre méthode |
| Dossiers `dtbs` | `6.12.111-bone73/` **et** `6.12.111-bone-rt-r73/` | S'il manque celui de `bone73`, on ne peut pas démarrer sur ce noyau |
| cyclictest / hackbench | probablement `ABSENT` | Étape 2 |
| Gouverneur CPU | noter la valeur | Étape 3 |
| Charge (`load average`) | proche de 0 | Attendre, ou fermer ce qui tourne |

---

## 3. Étape 2 : installer `rt-tests` (cyclictest + hackbench)

La carte n'a **pas Internet**. On procède comme pour les en-têtes noyau : la carte donne les adresses des paquets, le PC les télécharge, puis on les copie sur la carte.

**2.1. Sur la carte**, liste les adresses exactes de `rt-tests` et des dépendances qui manquent. Ça utilise les listes de paquets déjà présentes sur la carte, sans rien télécharger :
```bash
apt-get install --print-uris -qq rt-tests | cut -d"'" -f2 | tee ~/rt-tests-urls.txt
```
On attend une ou plusieurs lignes `http://…/rt-tests_…_armhf.deb`, éventuellement suivies de dépendances (par exemple `libnuma1`).
- **Si la sortie est vide**, `rt-tests` est peut-être déjà installé : vérifie avec `which cyclictest`.

**2.2. Sur le PC**, récupère la liste d'adresses depuis la carte, puis télécharge les paquets :
```bash
mkdir -p ~/beaglebone-rt-motor-control/debs/rt-tests && scp debian@192.168.7.2:~/rt-tests-urls.txt ~/beaglebone-rt-motor-control/debs/rt-tests/
```
```bash
cd ~/beaglebone-rt-motor-control/debs/rt-tests && wget -i rt-tests-urls.txt && ls -lh *.deb
```
- **Si `wget` répond `404 Not Found`**, les listes de la carte sont trop anciennes. Cherche alors la version actuelle sur https://packages.debian.org/bookworm/armhf/rt-tests/download, puis télécharge-la à la main.

**2.3. Sur le PC**, copie les paquets sur la carte :
```bash
ssh debian@192.168.7.2 'mkdir -p ~/debs/rt-tests' && scp ~/beaglebone-rt-motor-control/debs/rt-tests/*.deb debian@192.168.7.2:~/debs/rt-tests/
```

**2.4. Sur la carte**, installe-les. C'est la seule modification de l'étape, et le `./` force l'utilisation des fichiers locaux :
```bash
cd ~/debs/rt-tests && sudo apt install -y ./*.deb && which cyclictest hackbench && cyclictest --help | head -3
```

**Attendu :**
- les lignes `Setting up rt-tests …` ;
- les deux chemins `/usr/bin/cyclictest` et `/usr/bin/hackbench` ;
- le début de l'aide de cyclictest.

Une ligne de la forme `E: …` signale un échec. Dans ce cas, garde la sortie complète.

---

## 4. Étape 3 : fixer les conditions (identiques pour les deux noyaux)

La fréquence du processeur influence la latence, et elle doit être **la même** pour tous les essais.

**Sur la carte**, regarde les gouverneurs disponibles :
```bash
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_available_governors
```

Si `performance` est dans la liste, active-le. C'est temporaire, et ça s'annule au redémarrage :
```bash
echo performance | sudo tee /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
```

**Il faut refaire cette commande après chaque redémarrage**, donc aussi après le changement de noyau. Le script enregistre le gouverneur et la fréquence dans chaque fichier `.txt`, ce qui permet de vérifier après coup que les conditions étaient bien les mêmes.

**Pendant les essais :**
- garde **une seule** session SSH ouverte ;
- ne tape **rien** pendant la mesure ;
- ne fais pas de copies `scp` en parallèle ;
- laisse le fil P9_14 → P9_11 tel quel : sans module chargé ni PWM active, il ne fait rien.

---

## 5. Étape 4 : les 4 essais sur le noyau RT (environ 22 min)

**4.1. Sur la carte**, fais d'abord un **essai court de contrôle** de 10 s, pour vérifier que tout fonctionne :
```bash
cd ~/benchmark_rt && sudo CT_TAG=controle ./run_cyclictest.sh fifo idle 10000
```
**Attendu :** `Termine : …/results/rt_fifo_idle_controle.hist`, suivi des lignes `Min/Avg/Max Latencies` et `Histogram Overflows`. Avec le noyau RT en FIFO, Max devrait être de l'ordre de quelques dizaines de µs.

**4.2. Sur la carte**, lance les 4 essais complets, dans l'ordre other/idle, fifo/idle, other/stress, fifo/stress :
```bash
cd ~/benchmark_rt && sudo ./run_all.sh
```

Le script affiche l'heure de fin prévue de chaque essai. Si la session SSH risque de se couper, lance-le en arrière-plan. `sudo -v` demande le mot de passe **avant**, sinon la demande bloquerait le lancement en arrière-plan :
```bash
cd ~/benchmark_rt && sudo -v && sudo nohup ./run_all.sh > run_all.log 2>&1 &
```
Pour suivre l'avancement : `tail -f ~/benchmark_rt/run_all.log` (Ctrl-C arrête seulement l'affichage, pas les essais).

**4.3. Sur la carte**, vérifie les résultats :
```bash
ls ~/benchmark_rt/results/ && grep -H 'Max Latencies' ~/benchmark_rt/results/*.hist
```
**Attendu :** `rt_other_idle`, `rt_fifo_idle`, `rt_other_stress` et `rt_fifo_stress`, en `.hist` et en `.txt`.

**4.4. Sur le PC**, rapatrie les fichiers dès maintenant, par sécurité :
```bash
mkdir -p ~/beaglebone-rt-motor-control/benchmark_rt/results && scp 'debian@192.168.7.2:~/benchmark_rt/results/*' ~/beaglebone-rt-motor-control/benchmark_rt/results/
```

---

## 6. Étape 5 : passer sur le noyau standard (⚠️ modifie le démarrage)

**5.1. Sur la carte**, change le noyau du prochain démarrage. Le script **vérifie** d'abord que le noyau, l'initrd, les modules et le device tree de `bone73` existent. S'il en manque un, il s'arrête sans rien modifier. Sinon, il sauvegarde `uEnv.txt`, puis le modifie :
```bash
cd ~/benchmark_rt && sudo ./switch_kernel.sh 6.12.111-bone73
```

**Attendu :**
- des `OK` pour tous les fichiers ;
- la ligne `uname_r=6.12.111-bone73` ;
- le nom de la sauvegarde, `uEnv.txt.bak_…`. **Note ce nom.**

Le script affiche aussi un `ABSENT SpeedMmeas.dtbo` : c'est **normal et sans danger pour ce benchmark**. Cet overlay ne sert qu'au module `pwm_duty`, qui n'est pas utilisé ici. Si un `MANQUE` apparaît, **ne redémarre pas**.

**5.2. Sur la carte**, redémarre :
```bash
sudo reboot
```

**5.3. Environ une minute plus tard, sur le PC**, reconnecte-toi à la carte :
```bash
ssh debian@192.168.7.2
```
Puis, **sur la carte**, vérifie le noyau qui tourne :
```bash
uname -r; uname -v
```
**Attendu :** `6.12.111-bone73`, et **pas** de `PREEMPT_RT` dans `uname -v`.

**Si la carte ne redémarre pas**, ou si `uname -r` affiche encore l'ancien noyau : voir la section 10 (dépannage).

---

## 7. Étape 6 : les 4 essais sur le noyau standard

**Sur la carte**, remets le même gouverneur qu'à l'étape 3, puis vérifie l'environnement :
```bash
echo performance | sudo tee /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor; cd ~/benchmark_rt && ./check_env.sh | head -8
```

Puis lance les 4 essais (environ 22 min). Les fichiers s'appelleront automatiquement `std_…` :
```bash
cd ~/benchmark_rt && sudo ./run_all.sh
```

Avec le noyau standard, des **overflows** (latences supérieures à 20 ms) sont possibles dans les essais `other`. Ce n'est pas une erreur : le max reste exact, et l'analyse en tient compte.

**Sur le PC**, rapatrie les résultats :
```bash
scp 'debian@192.168.7.2:~/benchmark_rt/results/*' ~/beaglebone-rt-motor-control/benchmark_rt/results/
```

**(Optionnel) Effet de la veille profonde** : un essai par noyau avec `--laptop`, sur le noyau qui tourne. Sur la carte :
```bash
cd ~/benchmark_rt && sudo CT_EXTRA=--laptop CT_TAG=laptop ./run_cyclictest.sh fifo idle
```
Pour avoir la comparaison complète, fais-le aussi sur le noyau RT après l'étape 7.

---

## 8. Étape 7 : revenir sur le noyau RT (obligatoire)

Le module `pwm_duty` et le reste du projet tournent sur le noyau RT. **Sur la carte**, rétablis-le :
```bash
cd ~/benchmark_rt && sudo ./switch_kernel.sh 6.12.111-bone-rt-r73 && sudo reboot
```

Puis, après reconnexion, vérifie **sur la carte** :
```bash
uname -r; uname -v | grep -o PREEMPT_RT
```
**Attendu :** `6.12.111-bone-rt-r73`, puis `PREEMPT_RT`.

---

## 9. Étape 8 : analyse sur le PC

**8.1. Tableau des résultats** :
```bash
cd ~/beaglebone-rt-motor-control/benchmark_rt && python3 pc/hist_stats.py results/rt_*_idle.hist results/rt_*_stress.hist results/std_*_idle.hist results/std_*_stress.hist
```

Cette commande n'inclut pas les essais `_controle`. Elle affiche :
- **un tableau** avec, pour chaque essai : nombre de mesures, min, moyenne, P50, P99, P99,9, P99,99, max et overflows, en µs ;
- **un second tableau, l'apport du RT** : pour chaque configuration (politique + charge), le max sur le noyau standard, le max sur le noyau RT, et leur **rapport**.

Le tout est aussi écrit dans `results/stats.csv`.

Comment lire les percentiles : **P99,99 = 120** veut dire que 99,99 % des réveils ont eu moins de 120 µs de retard. Si une valeur est notée `>19999`, elle se trouve au-delà de l'histogramme : c'est une borne inférieure.

**8.2. Figures** (histogrammes superposés, échelles logarithmiques). Chaque commande produit une figure dans `plots/`.

**Figure A, apport du noyau, programme temps réel sous charge.** C'est **la figure principale** :
```bash
cd ~/beaglebone-rt-motor-control/benchmark_rt && gnuplot -e "files='results/std_fifo_stress.hist results/rt_fifo_stress.hist'; out='plots/A_noyau_fifo_stress.png'; ttl='SCHED_FIFO 80 sous charge : noyau standard vs PREEMPT_RT'" pc/plot_cyclictest.gp
```

**Figure B, apport de SCHED_FIFO, sur le noyau RT sous charge :**
```bash
cd ~/beaglebone-rt-motor-control/benchmark_rt && gnuplot -e "files='results/rt_other_stress.hist results/rt_fifo_stress.hist'; out='plots/B_politique_rt_stress.png'; ttl='Noyau PREEMPT_RT sous charge : SCHED_OTHER vs SCHED_FIFO 80'" pc/plot_cyclictest.gp
```

**Figure C, effet de la charge, sur le noyau RT en FIFO :**
```bash
cd ~/beaglebone-rt-motor-control/benchmark_rt && gnuplot -e "files='results/rt_fifo_idle.hist results/rt_fifo_stress.hist'; out='plots/C_charge_rt_fifo.png'; ttl='Noyau PREEMPT_RT, SCHED_FIFO 80 : repos vs charge'" pc/plot_cyclictest.gp
```

**Figure D, vue d'ensemble des 4 configurations sous charge :**
```bash
cd ~/beaglebone-rt-motor-control/benchmark_rt && gnuplot -e "files='results/std_other_stress.hist results/std_fifo_stress.hist results/rt_other_stress.hist results/rt_fifo_stress.hist'; out='plots/D_4_configs_stress.png'; ttl='Latence sous charge : 4 configurations'" pc/plot_cyclictest.gp
```

**Figure de synthèse d'un noyau** (une seule image : densité des latences à gauche, médiane / P99,99 / max à droite). Lance d'abord `hist_stats.py` sur les 4 essais **de ce noyau seulement**, car il écrit les fichiers `.logbin` et `stats_plot.dat` que la figure lit :
```bash
cd ~/beaglebone-rt-motor-control/benchmark_rt && python3 pc/hist_stats.py results/rt_fifo_idle.hist results/rt_fifo_stress.hist results/rt_other_idle.hist results/rt_other_stress.hist && gnuplot -e "k='rt'" pc/plot_synthese.gp
```
→ `plots/synthese_rt.png`. Pour le noyau standard, remplace `rt_` par `std_` dans les 4 noms et `k='rt'` par `k='std'`.

**Figure de comparaison standard / PREEMPT_RT** (densités sous charge, plus la latence max de chaque configuration avec son rapport). Lance d'abord `hist_stats.py` sur **les 8 essais**, car il écrit `results/comparaison.dat` :
```bash
cd ~/beaglebone-rt-motor-control/benchmark_rt && python3 pc/hist_stats.py results/rt_fifo_idle.hist results/rt_fifo_stress.hist results/rt_other_idle.hist results/rt_other_stress.hist results/std_fifo_idle.hist results/std_fifo_stress.hist results/std_other_idle.hist results/std_other_stress.hist && gnuplot pc/plot_comparaison.gp
```
→ `plots/comparaison_std_rt.png`.

**Comment lire une figure :**
- L'axe horizontal donne la latence en µs, en échelle logarithmique. L'axe vertical donne le nombre de mesures, lui aussi en échelle logarithmique.
- Un pic **étroit et à gauche** correspond à un système temps réel : la latence est petite et prévisible.
- Une **longue traîne vers la droite**, faite de points isolés, montre des cas rares mais très longs. C'est ce qui casse une échéance temps réel.
- **Ce qui compte en temps réel, c'est la fin de la traîne (le max et le P99,99), pas la moyenne.**

---

## 10. Interprétation attendue (à confirmer par TES mesures)

Ce qu'on s'attend à observer, qualitativement :

| Comparaison | Attendu | Pourquoi |
|---|---|---|
| Noyau standard, `other` sous charge | Traîne longue, max de l'ordre de la **ms** ou plus | Le programme partage le processeur avec la charge, et le noyau n'est pas préemptible partout |
| Noyau standard, `fifo` | Nettement mieux, mais **des pics persistent** | La priorité aide, mais certaines sections du noyau standard ne peuvent pas être interrompues, et les interruptions passent avant |
| Noyau RT, `other` | Proche du standard `other` | PREEMPT_RT ne donne rien à un programme **qui n'est pas** prioritaire |
| **Noyau RT, `fifo`** | **Pic étroit, max borné (dizaines de µs)**, peu sensible à la charge | Le noyau est préemptible presque partout et les interruptions tournent dans des threads de priorité plus basse |

**Conclusion type** : le temps réel demande **les deux** à la fois, un noyau PREEMPT_RT **et** un programme en SCHED_FIFO (avec `mlockall`). L'un sans l'autre ne suffit pas.

**Pour comparer avec nos mesures précédentes** (`rt_latency`, noyau RT, 30 s) :

| | SCHED_OTHER | SCHED_FIFO 80 |
|---|---|---|
| Moyenne | 127 µs | 25 µs |
| Max | 4,7 ms | 85 µs |

cyclictest, sur 5 min et sous une charge plus forte, devrait donner des ordres de grandeur comparables. Un max un peu plus élevé est normal : un essai plus long a plus de chances de rencontrer un cas rare.

**Limites à citer dans le rapport :**
- 5 min par essai, ce n'est pas une certification. Les tests industriels durent des heures, voire des jours.
- La charge (hackbench + dd) est un choix arbitraire.
- La veille profonde est bloquée par cyclictest pendant les essais principaux (voir l'essai `--laptop`).
- Une seule carte a été testée.

---

## 11. Dépannage

| Problème | Cause probable | Solution |
|---|---|---|
| `Erreur : lancer avec sudo` | script lancé sans `sudo` | relancer avec `sudo` |
| `… existe deja` | résultat déjà présent | renommer l'ancien fichier, ou ajouter `CT_TAG=essai2` devant la commande |
| `cyclictest: command not found` | rt-tests pas installé | Étape 2 |
| L'essai s'arrête tout de suite, code ≠ 0 | message dans le `.txt` correspondant | lire `results/<essai>.txt` |
| Après le reboot, encore l'ancien noyau | `uname_r` ignoré par cette version de U-Boot | restaurer la sauvegarde, ne pas insister |
| La carte ne démarre plus après `switch_kernel` | noyau `bone73` incomplet | brancher un câble série (J1) ou démarrer sur carte SD, puis restaurer `/boot/uEnv.txt.bak_…`. Le script vérifie les fichiers avant de modifier quoi que ce soit, donc ce cas devrait être très rare |
| Annuler le changement **avant** de redémarrer | — | `sudo cp /boot/uEnv.txt.bak_<date> /boot/uEnv.txt` |

---

## 12. Récapitulatif (aide-mémoire)

| # | Où | Commande | Durée |
|---|---|---|---|
| 1 | PC → carte | copier `board/*.sh`, puis `./check_env.sh` | 2 min |
| 2 | carte / PC | `--print-uris` → `wget` → `scp` → `apt install ./*.deb` | 10 min |
| 3 | carte | `performance` dans `scaling_governor` | 1 min |
| 4 | carte (RT) | essai de contrôle, puis `sudo ./run_all.sh` | 22 min |
| 5 | carte | `sudo ./switch_kernel.sh 6.12.111-bone73`, puis `sudo reboot` | 3 min |
| 6 | carte (std) | gouverneur, puis `sudo ./run_all.sh` | 22 min |
| 7 | carte | `sudo ./switch_kernel.sh 6.12.111-bone-rt-r73`, puis `sudo reboot` | 3 min |
| 8 | PC | `scp` des résultats, `hist_stats.py`, figures gnuplot | 5 min |

**Total : environ 1 h 10.**

---

## Ce qui a été vérifié sur le PC avant de te donner ce kit

- `bash -n` et `shellcheck` sur les 4 scripts de la carte : aucune erreur, aucun warning.
- `run_cyclictest.sh` testé avec des faux `cyclictest`, `hackbench`, `uname` et `id` :
  - bons arguments passés à cyclictest pour `fifo` et `other` ;
  - nommage `rt_` / `std_` correct ;
  - refus d'écraser un résultat existant ;
  - message d'usage en cas de mauvais argument ;
  - charge démarrée puis **bien arrêtée** (aucun processus restant, fichier d'E/S supprimé).
- `switch_kernel.sh` testé sur une copie simulée de `/boot` :
  - le changement de `uname_r` fonctionne et une sauvegarde est créée ;
  - si la cible est déjà active, rien n'est fait ;
  - avec un noyau inexistant, il s'arrête **sans modifier `uEnv.txt`** ;
  - l'overlay manquant est signalé.
- `hist_stats.py` testé sur des histogrammes simulés au format exact de cyclictest. Les percentiles ont été vérifiés par un calcul indépendant et sont identiques, overflows compris.
- `plot_cyclictest.gp` testé : la figure est relue, et les latences rares isolées sont bien visibles.

**Non vérifié :** l'exécution réelle sur la carte, qui n'est pas accessible depuis le PC. C'est le rôle de l'essai de contrôle de l'étape 4.1.
