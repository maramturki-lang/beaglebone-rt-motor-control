#!/bin/bash
# run_all.sh - les 4 essais cyclictest sur le noyau qui tourne actuellement
#
#   other/idle, fifo/idle, other/stress, fifo/stress
#
# Usage (sur la carte, dans ~/benchmark_rt) :
#   sudo ./run_all.sh [nb_mesures]       (300000 par defaut -> ~22 min en tout)

set -u
DIR=$(cd "$(dirname "$0")" && pwd)
LOOPS=${1:-300000}

[ "$(id -u)" -eq 0 ] || { echo "Erreur : lancer avec sudo"; exit 1; }

for LOAD in idle stress; do
	for POLICY in other fifo; do
		"$DIR/run_cyclictest.sh" "$POLICY" "$LOAD" "$LOOPS" || {
			echo "Arret : l'essai $POLICY/$LOAD a echoue."
			exit 1
		}
		echo "Pause 10 s (le systeme se calme avant l'essai suivant)..."
		sleep 10
	done
done
echo "Les 4 essais sont termines. Fichiers dans $DIR/results/"
