#!/bin/bash
# figures.sh - regenere toutes les figures de la regulation a partir de data/
# Usage (sur le PC, dans ~/beaglebone-rt-motor-control/regul_pid) :  ./figures.sh
set -e
cd "$(dirname "$0")"

gnuplot -e "fBO='data/pot_bo.csv'; fPI='data/pot_pi_v3.csv'; \
  tBO='boucle ouverte (anticipation seule)'; tPI='PI final (KP = 20 000, KI = 300 000)'; \
  titre='1. Régulation au potentiomètre : boucle ouverte puis PI'; \
  out='plots/1_potentiometre_bo_vs_pi.png'" plot_regul.gp

gnuplot -e "fBO='data/pot_pi.csv'; fPI='data/pot_pi_v3.csv'; \
  tBO='PI v1 : dépassement au démarrage (+30 %) et au redémarrage (+55 %)'; \
  tPI='PI v3 : démarrage +2 %, redémarrage +1 %'; lBO='PI v1'; lPI='PI v3'; \
  titre='2. Démarrage sans à-coup : PI v1 puis v3'; \
  out='plots/2_demarrage_pi_v1_vs_v3.png'" plot_regul.gp

gnuplot -e "fBO='data/pert_bo3.csv'; fPI='data/pert_pi3.csv'; \
  tBO='boucle ouverte : PWM -1 ms entre 8 et 14 s'; tPI='PI : même perturbation'; \
  titre='3. Rejet de perturbation simulée, consigne 40 Hz'; xmax=21; \
  out='plots/3_perturbation_simulee.png'" plot_regul.gp

gnuplot -e "fBO='data/frein_bo.csv'; fPI='data/frein_pi.csv'; \
  tBO='boucle ouverte : freinage à la main'; tPI='PI : freinage à la main'; \
  titre='4. Freinage manuel de la poulie, consigne 25 Hz'; xmax=21; \
  out='plots/4_freinage_manuel.png'" plot_regul.gp

gnuplot -e "fRT='data/charge_rt.csv'; fNR='data/charge_nonrt.csv'; \
  out='plots/5_charge_temps_reel_vs_normal.png'" plot_charge.gp
