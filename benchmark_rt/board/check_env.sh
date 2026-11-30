#!/bin/bash
# check_env.sh - etat de la carte avant un benchmark temps reel
#
# LECTURE SEULE : ne modifie rien.
# Usage (sur la carte, dans ~/benchmark_rt) :  ./check_env.sh

echo "== Noyau qui tourne"
uname -r
uname -v
if uname -v | grep -q PREEMPT_RT; then
	echo "-> noyau PREEMPT_RT  (les fichiers de resultats commenceront par rt_)"
else
	echo "-> noyau standard     (les fichiers de resultats commenceront par std_)"
fi

echo
echo "== Noyau choisi au prochain demarrage (/boot/uEnv.txt)"
grep -nE '^#?uname_r' /boot/uEnv.txt || echo "AUCUNE ligne uname_r dans /boot/uEnv.txt"

echo
echo "== Noyaux installes"
ls -1 /boot/vmlinuz-* 2>/dev/null
echo "-- dossiers dtbs :"
ls -1d /boot/dtbs/*/ 2>/dev/null
echo "-- dossiers modules :"
ls -1d /lib/modules/*/ 2>/dev/null

echo
echo "== Outils de benchmark"
for t in cyclictest hackbench; do
	printf '%-11s : ' "$t"
	command -v "$t" || echo "ABSENT"
done

echo
echo "== Frequence CPU"
d=/sys/devices/system/cpu/cpu0/cpufreq
if [ -d "$d" ]; then
	echo "gouverneur : $(cat $d/scaling_governor)"
	echo "disponibles: $(cat $d/scaling_available_governors 2>/dev/null)"
	echo "frequence  : $(cat $d/scaling_cur_freq) kHz (min $(cat $d/scaling_min_freq), max $(cat $d/scaling_max_freq))"
else
	echo "pas de cpufreq (frequence fixe)"
fi

echo
echo "== Etats de veille du CPU (cpuidle)"
for s in /sys/devices/system/cpu/cpu0/cpuidle/state*; do
	[ -d "$s" ] || { echo "pas de cpuidle"; break; }
	echo "$(basename "$s") $(cat "$s/name") latence=$(cat "$s/latency")us desactive=$(cat "$s/disable")"
done

echo
echo "== Memoire et disque"
free -m | head -2
df -h "$HOME" | tail -1

echo
echo "== Charge actuelle (doit etre proche de 0 avant un essai 'idle')"
uptime
