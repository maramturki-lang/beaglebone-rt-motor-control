# plot_regul.gp - boucle ouverte vs PI, consigne au potentiometre
#
# Usage (sur le PC, dans ~/beaglebone-rt-motor-control/regul_pid) :
#   ./figures.sh  (toutes les figures), ou :
#   gnuplot plot_regul.gp
#   gnuplot -e "fBO='pot_bo.csv'; fPI='pot_pi.csv'; tPI='PI (KP=20000, KI=300000)'" plot_regul.gp
#
# Colonnes du CSV de regul_pid :
#   1 t_s  2 adc  3 f_cons_hz  4 f_mes_hz  5 period_ns  6 n  7 u0_ns  8 p_ns
#   9 i_ns  10 d_ns  11 duty_ns  12 retard_us

if (!exists("fBO")) fBO = 'data/pot_bo.csv'
if (!exists("fPI")) fPI = 'data/pot_pi_v3.csv'
if (!exists("tBO")) tBO = 'boucle ouverte (anticipation seule)'
if (!exists("tPI")) tPI = 'PI (KP = 20 000, KI = 300 000)'
if (!exists("out")) out = 'plots/regulation_bo_vs_pi.png'
if (!exists("titre")) titre = 'Régulation de vitesse au potentiomètre : boucle ouverte puis PI (boucle 100 ms, SCHED\_FIFO)'
if (!exists("lBO")) lBO = 'boucle ouverte'
if (!exists("lPI")) lPI = 'PI'
if (!exists("xmax")) xmax = 31

set encoding utf8
set datafile separator ','
system('mkdir -p plots')
set terminal pngcairo size 1200,950 enhanced font 'Sans,11' background '#ffffff'
set output out
set grid lc rgb '#e3e2dd'
set border 3 lc rgb '#52514e'
set tics nomirror
set key top left box opaque noenhanced

C_CONS = '#52514e'
C_BO   = '#eb6834'
C_PI   = '#2a78d6'

set multiplot layout 3,1 title titre font 'Sans,14'

set ylabel "Vitesse (impulsions/s)"
set xlabel ''
set yrange [0:*]
set xrange [0:xmax]

set title tBO noenhanced
plot fBO using 1:3 with steps lw 2 dt (6,4) lc rgb C_CONS title 'consigne', \
     fBO using 1:4 with lines lw 2 lc rgb C_BO title 'mesure'

set title tPI noenhanced
plot fPI using 1:3 with steps lw 2 dt (6,4) lc rgb C_CONS title 'consigne', \
     fPI using 1:4 with lines lw 2 lc rgb C_PI title 'mesure'

set title 'Erreur mesure - consigne (moteur en marche)'
set ylabel 'Erreur (Hz)'
set xlabel 'Temps (s)'
set autoscale y
ok(c, f) = (c > 0 && f > 0 ? f - c : 1/0)
plot 0 notitle with lines lc rgb '#000000', \
     fBO using 1:(ok($3,$4)) with lines lw 1.5 lc rgb C_BO title lBO, \
     fPI using 1:(ok($3,$4)) with lines lw 1.5 lc rgb C_PI title lPI

unset multiplot
set output
print 'Image ecrite : ', out
