#!/bin/bash
# run_cyclictest.sh - UN essai cyclictest (benchmark temps reel BeagleBone)
#
# Usage (sur la carte, dans ~/benchmark_rt) :
#   sudo ./run_cyclictest.sh <fifo|other> <idle|stress> [nb_mesures]
#
#   fifo   : thread de mesure en SCHED_FIFO priorite 80 (programme temps reel)
#   other  : thread de mesure en SCHED_OTHER            (programme normal)
#   idle   : systeme au repos
#   stress : charge CPU (hackbench) + ecritures sur l'eMMC (dd) pendant l'essai
#   nb_mesures : 300000 par defaut (1 mesure par ms -> 5 minutes)
#
# Variables optionnelles :
#   CT_EXTRA="--laptop"  options cyclictest supplementaires
#                        (--laptop : cyclictest ne bloque PAS la veille profonde)
#   CT_TAG=laptop        suffixe ajoute au nom des fichiers de resultats
#
# Resultats (le type de noyau est detecte tout seul : rt ou std) :
#   results/<rt|std>_<fifo|other>_<idle|stress>[_tag].hist  histogramme (1 ligne / us)
#   results/<rt|std>_<fifo|other>_<idle|stress>[_tag].txt   conditions de l'essai

set -u

INTERVAL_US=1000          # periode de reveil du thread de mesure
HIST_MAX_US=20000         # histogramme de 0 a 20 ms (au-dela : "overflow")
PRIO_FIFO=80
IOFILE=/var/tmp/ct_io_load
LOAD_ON=0

usage() {
	echo "usage : sudo $0 <fifo|other> <idle|stress> [nb_mesures]"
	exit 1
}

POLICY=${1:-}
LOAD=${2:-}
LOOPS=${3:-300000}

case "$POLICY" in
fifo)  PRIO=$PRIO_FIFO ;;
other) PRIO=0 ;;
*)     usage ;;
esac
case "$LOAD" in
idle | stress) ;;
*) usage ;;
esac
case "$LOOPS" in
'' | *[!0-9]*) usage ;;
esac

[ "$(id -u)" -eq 0 ] || { echo "Erreur : lancer avec sudo"; exit 1; }
command -v cyclictest >/dev/null || { echo "Erreur : cyclictest absent (paquet rt-tests)"; exit 1; }
if [ "$LOAD" = stress ]; then
	command -v hackbench >/dev/null || { echo "Erreur : hackbench absent (paquet rt-tests)"; exit 1; }
fi

if uname -v | grep -q PREEMPT_RT; then K=rt; else K=std; fi

DIR=$(cd "$(dirname "$0")" && pwd)
OUT="$DIR/results"
mkdir -p "$OUT"
NAME="${K}_${POLICY}_${LOAD}${CT_TAG:+_$CT_TAG}"
HIST="$OUT/$NAME.hist"
TXT="$OUT/$NAME.txt"

if [ -e "$HIST" ]; then
	echo "Erreur : $HIST existe deja. Renomme-le ou utilise CT_TAG=... pour ne rien ecraser."
	exit 1
fi

read -r -a EXTRA <<<"${CT_EXTRA:-}"
CMD=(cyclictest -m -q -p "$PRIO" --policy="$POLICY" -i "$INTERVAL_US"
	-l "$LOOPS" -h "$HIST_MAX_US" --histfile="$HIST" "${EXTRA[@]}")

# ------------------------- charge -------------------------
start_load() {
	# charge CPU : hackbench en boucle (4 groupes = 160 processus)
	(while :; do hackbench -g 4 -l 2000 >/dev/null 2>&1; done) &
	P_CPU=$!
	# charge E/S : ecritures synchrones de 16 Mo sur l'eMMC, en boucle
	(while :; do
		dd if=/dev/zero of="$IOFILE" bs=1M count=16 conv=fsync status=none
		rm -f "$IOFILE"
	done) &
	P_IO=$!
	LOAD_ON=1
	sleep 5 # laisse la charge s'installer avant de mesurer
}

stop_load() {
	[ "$LOAD_ON" -eq 1 ] || return 0
	kill "$P_CPU" "$P_IO" 2>/dev/null
	wait "$P_CPU" "$P_IO" 2>/dev/null
	pkill -x hackbench 2>/dev/null
	rm -f "$IOFILE"
	LOAD_ON=0
}
trap stop_load EXIT

# ------------------- conditions de l'essai -------------------
{
	echo "# essai      : $NAME"
	echo "# date       : $(date '+%Y-%m-%d %H:%M:%S')"
	echo "# noyau      : $(uname -r) | $(uname -v)"
	echo "# politique  : $POLICY (priorite $PRIO)"
	echo "# charge     : $LOAD"
	echo "# commande   : ${CMD[*]}"
	f=/sys/devices/system/cpu/cpu0/cpufreq
	if [ -d "$f" ]; then
		echo "# gouverneur : $(cat $f/scaling_governor)  frequence : $(cat $f/scaling_cur_freq) kHz"
	fi
	for s in /sys/devices/system/cpu/cpu0/cpuidle/state*; do
		[ -d "$s" ] && echo "# cpuidle    : $(basename "$s") $(cat "$s/name") desactive=$(cat "$s/disable")"
	done
	echo "# uptime     : $(uptime)"
} >"$TXT"

DUREE=$((LOOPS * INTERVAL_US / 1000000))
echo "Essai $NAME : $LOOPS mesures, environ $DUREE s (fin vers $(date -d "+$((DUREE + 10)) sec" '+%H:%M:%S'))"

if [ "$LOAD" = stress ]; then
	start_load
	echo "Charge demarree (hackbench + dd)."
fi

"${CMD[@]}" 2>&1 | tee -a "$TXT"
RC=${PIPESTATUS[0]}

stop_load
echo "# code retour cyclictest : $RC" >>"$TXT"

# fichiers lisibles par l'utilisateur normal (le script tourne sous sudo)
[ -n "${SUDO_USER:-}" ] && chown -R "$SUDO_USER": "$OUT"

if [ "$RC" -ne 0 ] || [ ! -s "$HIST" ]; then
	echo "ATTENTION : cyclictest a echoue (code $RC) ou $HIST est vide. Voir $TXT"
	exit 1
fi
echo "Termine : $HIST"
grep -E '^# (Min|Avg|Max) Latencies|^# Histogram Overflows' "$HIST"
