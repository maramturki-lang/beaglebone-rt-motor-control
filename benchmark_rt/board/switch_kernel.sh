#!/bin/bash
# switch_kernel.sh - choisit le noyau du PROCHAIN demarrage (ligne uname_r de /boot/uEnv.txt)
#
# Usage (sur la carte, dans ~/benchmark_rt) :
#   sudo ./switch_kernel.sh 6.12.111-bone73        -> noyau standard
#   sudo ./switch_kernel.sh 6.12.111-bone-rt-r73   -> noyau PREEMPT_RT
#
# Le script VERIFIE d'abord que tous les fichiers du noyau cible existent.
# S'il en manque un, il s'arrete SANS rien modifier.
# Il sauvegarde uEnv.txt avant de le changer et NE redemarre PAS la carte :
# c'est toi qui lances "sudo reboot" apres avoir lu le resultat.

set -u
UENV=/boot/uEnv.txt
T=${1:-}

[ -n "$T" ] || { echo "usage : sudo $0 <uname_r cible>"; exit 1; }
[ "$(id -u)" -eq 0 ] || { echo "Erreur : lancer avec sudo"; exit 1; }

CUR=$(sed -n 's/^uname_r=//p' "$UENV")
[ -n "$CUR" ] || { echo "Erreur : pas de ligne active 'uname_r=' dans $UENV. Rien modifie."; exit 1; }
if [ "$CUR" = "$T" ]; then
	echo "uEnv.txt demarre deja sur $T. Rien modifie."
	exit 0
fi

echo "Noyau actuel dans uEnv.txt : $CUR"
echo "Noyau cible                : $T"
echo "-- verification des fichiers du noyau cible :"

ERR=0
for f in "/boot/vmlinuz-$T" "/boot/initrd.img-$T"; do
	if [ -f "$f" ]; then echo "  OK      $f"; else echo "  MANQUE  $f"; ERR=1; fi
done
if [ -d "/lib/modules/$T/kernel" ]; then
	echo "  OK      /lib/modules/$T/"
else
	echo "  MANQUE  /lib/modules/$T/"
	ERR=1
fi
if ls "/boot/dtbs/$T"/am335x-boneblack*.dtb >/dev/null 2>&1; then
	echo "  OK      /boot/dtbs/$T/am335x-boneblack*.dtb"
else
	echo "  MANQUE  /boot/dtbs/$T/am335x-boneblack*.dtb"
	ERR=1
fi

if [ "$ERR" -ne 0 ]; then
	echo "Arret : un fichier du noyau $T manque. uEnv.txt N'A PAS ete modifie."
	exit 1
fi

# overlays demandes dans uEnv.txt : un overlay absent n'empeche pas le
# demarrage (U-Boot l'ignore) mais le peripherique correspondant manquera
echo "-- overlays demandes dans uEnv.txt :"
for o in $(sed -n 's/^uboot_overlay_[a-z0-9]*=//p' "$UENV"); do
	if [ -f "/boot/dtbs/$T/overlays/$o" ]; then
		echo "  OK      $o"
	else
		echo "  ABSENT  $o  (pour le copier : sudo cp /boot/dtbs/$CUR/overlays/$o /boot/dtbs/$T/overlays/)"
	fi
done

BAK="$UENV.bak_$(date +%Y%m%d_%H%M%S)"
cp "$UENV" "$BAK"
sed -i "s/^uname_r=.*/uname_r=$T/" "$UENV"
sync

echo "-- uEnv.txt modifie (sauvegarde : $BAK) :"
grep -n '^uname_r=' "$UENV"
echo
echo "Pour demarrer sur $T : sudo reboot"
echo "Pour annuler avant de redemarrer : sudo cp $BAK $UENV"
