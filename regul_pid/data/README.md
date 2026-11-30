# Mesures de la régulation (maquette moteur, 30/11/2026)

Toutes les mesures ont été faites avec `regul_pid` sur la BeagleBone (noyau PREEMPT_RT), avec le module `pwm_duty` v2.3 chargé.
Boucle de 100 ms, PWM de 10 ms sur P9_14, encodeur sur P9_11, potentiomètre sur AIN3.
La vitesse est en **impulsions de l'encodeur par seconde (Hz)**.

Colonnes de chaque CSV : `t_s, adc, f_cons_hz, f_mes_hz, period_ns, n, u0_ns, p_ns, i_ns, d_ns, duty_ns, retard_us`
(temps, potentiomètre, consigne, mesure, période brute, nombre de fronts, anticipation, termes P / I / D, PWM appliquée, retard de réveil de la boucle).

| Fichier | Essai | Commande |
|---|---|---|
| `regul.csv` | Boucle ouverte, consigne fixe 25 Hz (premier essai moteur) | `-p 0 -i 0 -c 25 -T 10` |
| `bo_echelon.csv` | Boucle ouverte, échelon 25 → 50 Hz à 5 s (réponse du moteur) | `-p 0 -i 0 -c 25 -e 50:5 -T 12` |
| `pot_bo.csv` | Boucle ouverte, consigne au potentiomètre (21 s, arrêté avec `q`) | `-p 0 -i 0 -T 30` |
| `pot_pi.csv` | PI **v1**, potentiomètre (dépassement au démarrage) | `-p 20000 -i 300000 -T 30` |
| `pot_pi_v2.csv` | PI **v2** (pas de P/I sans mesure valide) | idem |
| `pot_pi_v3.csv` | PI **v3** (+ première période après un arrêt ignorée) | idem |
| `pert_bo3.csv` | Boucle ouverte, perturbation simulée −1 ms de PWM entre 8 et 14 s | `-p 0 -i 0 -c 40 -T 20 -P -1000000:8:14` |
| `pert_pi3.csv` | PI, même perturbation | `-c 40 -T 20 -P -1000000:8:14` |
| `charge_rt.csv` | PI sous charge `hackbench`, boucle SCHED_FIFO 80 | `-c 40 -T 20` |
| `charge_nonrt.csv` | PI sous charge `hackbench`, boucle SCHED_OTHER | `-c 40 -T 20 -N` |
| `frein_bo.csv` | Boucle ouverte, freinage manuel de la poulie | `-p 0 -i 0 -c 25 -T 20` |
| `frein_pi.csv` | PI, freinage manuel de la poulie | `-c 25 -T 20` |

Dans les commandes, `-p 20000 -i 300000` correspond aux gains par défaut de la version finale.

## `non_valides/` (gardés pour la traçabilité, ne pas utiliser comme résultats)

| Fichier | Pourquoi il n'est pas valide |
|---|---|
| `pert_bo.csv`, `pert_bo2.csv` | Freinage au doigt sur la grande roue : aucun effet mesurable sur la vitesse |
| `pert_pi.csv` | Même freinage sans effet, essai interrompu à 12 s |
| `pert_pi2.csv` | Lancé avec l'ancien binaire (gains à 0 par défaut) : c'est en fait une boucle **ouverte** |
